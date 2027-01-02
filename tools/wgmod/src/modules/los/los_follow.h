/* UI input publishes only click intent. The query worker resolves the fresh
 * under-mouse list and selection; no engine pointer crosses threads. */
#ifndef WGMOD_LOS_FOLLOW_H
#define WGMOD_LOS_FOLLOW_H

/* Unused high control bits are session-local, so closing LoS atomically drops
 * both a mouse override and any unprocessed click. LOS_FOLLOW_ALT marks a click
 * made with left Alt physically down: only such a click on open ground switches
 * to the cursor observer. A latched session's plain click can still return to the
 * unit (a click on units) but never detaches. */
enum { LOS_FOLLOW_CLICK = 1u << 16, LOS_FOLLOW_ALT = 1u << 17 };
static u32 g_los_follow_selected_id = 0xFFFFFFFFu, g_los_follow_selected_count = 0xFFFFFFFFu;

/* An order picked from the order panel or by hotkey waits for its target in the
 * TCubeOrderLocalPlayerState singleton (pointer stored at A7C3F9): +10 is the waiting
 * TCubeOrderAction, set at A81E9B when the order needs a target. The battlefield press
 * that gives the target queues TSynchronisationItemSendLaunchOrder (13017B0), which
 * runs the order and clears +10 later (A7F210). Only the pointer value is read. */
static u8 *const *g_los_order_state = (u8 *const *)0x020266D4;
static int g_los_order_seen;

static int los_order_armed(void)
{
    const u8 *state = *g_los_order_state;
    return mapped_ptr(state,0x14) && *(const u32 *)(state+0x10) != 0;
}

/* A press the HUD consumed (rail buttons, the selected-unit panel, native
 * widgets) is not a battlefield click: it leaves the tracking mode as it is.
 * Neither is a press that places an armed order. Every root input event comes
 * through here, so an order seen armed at the event before still counts, in case
 * its launch ran before this press was read. */
static void los_follow_click(int left, int over_ui)
{
    int order = g_los_order_seen;
    g_los_order_seen = los_order_armed();
    order |= g_los_order_seen;
    if (left != 1 || over_ui || order || !g_los_overlay || !los_input_active()) return;
    u32 alt = los_alt_held() ? LOS_CONTROL_FOLLOW_MOUSE | LOS_FOLLOW_ALT : 0;
    u32 before, after;
    do {
        before = los_controls_raw();
        if (!(before & LOS_CONTROL_HELD)) return;
        after = (before & ~LOS_FOLLOW_ALT) | LOS_FOLLOW_CLICK | alt;
    } while (!__sync_bool_compare_and_swap(&g_los_controls,before,after));
}

static int los_follow_detached(const u8 *cursor, const u8 *selected)
{
    u32 count = *(const u32 *)(selected+0x30), id = 0xFFFFFFFFu;
    const u32 *data = (const u32 *)*(const u32 *)(selected+0x2C);
    if (count == 1 && mapped_ptr(data,4)) {
        const u8 *unit = (const u8 *)*data;
        if (mapped_ptr(unit,0x24)) id = *(const u32 *)(unit+0x20);
    }
    int changed = count != g_los_follow_selected_count || id != g_los_follow_selected_id;
    g_los_follow_selected_count = count; g_los_follow_selected_id = id;
    u32 before, after;
    do {
        before = los_controls_raw();
        after = before & ~(LOS_FOLLOW_CLICK | LOS_FOLLOW_ALT);
        if (changed) after &= ~LOS_CONTROL_FOLLOW_MOUSE;
        /* Only battlefield presses get here, after native input refreshed the hover list. */
        if (before & LOS_FOLLOW_CLICK) {
            const u8 *under_mouse = (const u8 *)*(const u32 *)(cursor+0x78);
            if (mapped_ptr(under_mouse,0x34) && *(const u32 *)(under_mouse+0x30))
                after &= ~LOS_CONTROL_FOLLOW_MOUSE;
            else if (before & LOS_FOLLOW_ALT) after |= LOS_CONTROL_FOLLOW_MOUSE;
        }
    } while (!__sync_bool_compare_and_swap(&g_los_controls,before,after));
    /* No selection or a stack: the cursor observer. */
    return count != 1 || (after & LOS_CONTROL_FOLLOW_MOUSE) != 0;
}

#endif
