/* Selected-unit panel input.
 *
 * Weapon/supply cells use root input (rail.h), after native modal handling. Bind directly to ready components
 * in P+0x124, not to the undrawn widget tree. Native child visibility, layout, clickable state and input routing
 * are unnecessary for these controls. A press/release on the same live cell flips B+0xF8 through 0x118C960 and
 * calls 0x11DCF00 on W+0xB0 with !checked, exactly as 0x11F5110 does. The native listener owns pending updates,
 * ownership checks and submission of weapon/supply orders; no simulation fields are written here.
 *
 * Components are matched by their (turret, weapon) pairs at W+0xF4/count +0xF8 to pm_model.wcol. Native Update
 * groups by salvo stock (+0x1C); our columns use +0x20, so component order need not match column order.
 *
 * Unit info and passenger buttons still use native input. Walk their intrusive child lists (sentinel W+0x54,
 * first [W+0x5C], next [node+8], child=node-8). Their rectangles are restored immediately before dispatch,
 * after dirty native layout, which would otherwise move them back to vanilla coordinates. P's input suppresses
 * other undrawn children and consumes the panel frame, leaving weapon/supply cells to the root handler.
 *
 * Widget rect: +0x14; native button hit rect: +0x98. Flags +0x26: bit0 draw, bit1 input, bit3 layout valid;
 * +0x27 bit0 excludes the widget. WeaponInfoComponent::Draw normally refreshes enable/enemy-lock state
 * (0x11E43D2..0x11E4456); keep that native state current even though our input no longer depends on it.
 * Bounded control-binding diagnostics are always logged.
 */
#ifndef WGMOD_PANEL_BUTTONS_H
#define WGMOD_PANEL_BUTTONS_H

#define WB_VT_KIDS      0x010C4DC0
#define WB_VT_INFO      0x01A00EE8
#define WB_VT_WEAPON    0x01A011B4
#define WB_VT_TOGGLE    0x01A01998
#define WB_VT_TRANSPORT 0x01A0107C
#define WB_RECT         0x14
#define WB_HIT          0x98
#define WB_MAX          256
#define WB_DEPTH        10
#define WB_SPOTS        12
typedef void(THISCALL *fn_wb_input)(void *w, void *in, u8 *event);
#ifndef WB_TEST
#define WbLayout        ((fn_void)0x010C4250) /* Layout(w): parent first if dirty, own rect, children; sets +0x26 bit 3 */
#define WbAfterInput    ((fn_void)0x010C4300) /* after a child's input: visibility change bookkeeping */
#define WbFlushDeferred ((fn_void)0x010C0B00) /* end of a container's input: deferred child list changes */
static fn_wb_input WbChildrenInput = (fn_wb_input)0x010C5290;
#define WbEnable        ((fn_void_int)0x01169360)
#define WbEnemyLock     ((fn_void_int)0x011F6F40)
#define WbSetChecked    ButtonSetOn
#define WbToggleAction  ((fn_wb_action)0x011DCF00)
#endif
typedef void(THISCALL *fn_wb_action)(void *listener, void *button, int active);

static int hook_slot_replace(u32 at, u32 native, void *to, void *next);

/* The buttons placed on the last drawn frame, for the input hook. */
typedef struct { u8 *w; u32 vt; float r[4]; } wb_spot;
static wb_spot g_wb_spot[WB_SPOTS];
static u32 g_wb_nspot, g_wb_tick;
static u8 *g_wb_panel;

/* Weapon/supply controls use the same press/release path as the rail. Their native component is the action
 * owner; finding it must not depend on an undrawn child's visibility or successful widget-tree traversal. */
typedef struct { u8 *component, *button; u32 unit; float r[4]; } wb_control;
static wb_control g_wb_control[PM_COLS];
static u32 g_wb_ncontrol;
static wb_control g_wb_pressed;
static u32 g_wb_press_ids[4], g_wb_press_n;
static int g_wb_input_logged, g_wb_action_logged;
static int g_wb_actions_enabled;

/* Mouse events the HUD's root has received (rail.h counts them). */
static u32 g_ui_events, g_wb_events;
/* Whether what was drawn at tick, when the count was events, may still take the mouse. By the clock a hidden HUD lets
 * go after a quarter of a second; by the count one that merely had a slow frame keeps the click queued behind it. */
static int ui_fresh(u32 tick, u32 events)
{ return GetTickCount() - tick <= 250 || g_ui_events - events <= 16; }

static void wb_controls_clear(void)
{
    g_wb_panel = 0; g_wb_ncontrol = g_wb_nspot = 0; g_wb_pressed.button = 0;
    memset(&g_pl_click, 0, sizeof g_pl_click);
}

static int wb_orders_blocked(void)
{
    const u8 *game = *(const u8 *const *)0x0201AC70;
    return !readable(game, 0x5C) || *(const u32 *)(game + 0x58) != 0;
}

static void wb_control_add(u8 *component, u8 *button, const float *r)
{
    if (g_wb_ncontrol >= PM_COLS) return;
    wb_control *c = &g_wb_control[g_wb_ncontrol++];
    c->component = component; c->button = button; memcpy(c->r, r, 16);
    c->unit = *(u32 *)(component + 0x100);
}

static int wb_control_hit(float x, float y)
{
    for (u32 i = 0; i < g_wb_ncontrol; i++)
        if (pl_in(g_wb_control[i].r, x, y)) return (int)i + 1;
    return 0;
}

/* Called after native root input, giving modal windows first refusal and consuming the weapon cell before
 * returning to battlefield input. ButtonSetOn + the component listener are exactly the native toggle action:
 * the listener increments its pending counter and submits the stock weapon/supply network order. */
static void wb_controls_input(void *root, void *in, u8 *event)
{
    (void)root; (void)in;
    if (!g_wb_actions_enabled || !g_wb_panel || !g_pl_hits.shown || !ui_fresh(g_wb_tick, g_wb_events) ||
        !readable(g_wb_panel, P_SHOWN + 1) || !g_wb_panel[P_SHOWN] || !readable(event, 0x40)) {
        g_wb_pressed.button = 0;
        return;
    }
    if (!g_wb_input_logged) { log_s("dui: panel weapon controls receive root input\n"); g_wb_input_logged = 1; }
    u32 owner = *(u32 *)(event + 0x34);
    int input_blocked = event[0x2C] || ((event[0x33] || owner) && owner != 2);
    int blocked = input_blocked || wb_orders_blocked();
    int hit = wb_control_hit(*(float *)(event + 0x20), *(float *)(event + 0x24));
    int phase = *(int *)(event + 0x38);
    wb_control *c = hit ? &g_wb_control[hit - 1] : 0;
    int enabled = c && readable(c->component, 0x108) && *(u32 *)c->component == WB_VT_WEAPON &&
        c->component[0xFE] && c->component[0x104] && *(u32 *)(c->component + 0x100) == c->unit &&
        readable(c->button, 0xF9) &&
        *(u32 *)c->button == WB_VT_TOGGLE;
    if (blocked || !enabled) g_wb_pressed.button = 0;
    else if (phase == 1) {
        g_wb_pressed = *c;
        g_wb_press_n = g_pm.n;
        memcpy(g_wb_press_ids, g_pm.id, sizeof g_wb_press_ids);
    } else if (phase == 2) {
        if (g_wb_pressed.button == c->button && g_wb_pressed.component == c->component &&
            g_wb_pressed.unit == c->unit &&
            g_wb_press_n == g_pm.n && !memcmp(g_wb_press_ids, g_pm.id, sizeof g_wb_press_ids) &&
            !memcmp(g_wb_pressed.r, c->r, sizeof c->r)) {
            int checked = !c->button[0xF8];
            WbSetChecked(c->button, checked);
            /* 0x11F5134..0x11F5144 passes !B+0xF8 to the listener (active/supplying, not checked). */
            WbToggleAction(c->component + 0xB0, c->button, !checked);
            if (!g_wb_action_logged) { log_s("dui: panel weapon/supply click dispatched to native action\n"); g_wb_action_logged = 1; }
        }
        g_wb_pressed.button = 0;
    }
    if (!input_blocked && hit) { event[0x33] = 1; *(u32 *)(event + 0x34) = 0; }
}

typedef struct { u8 *w; u8 *parent; u32 vt, depth; int shown; } wb_node;
static wb_node g_wb[WB_MAX];
static u32 g_wb_n;

/* The state-setting part of the skipped component Draw. Leave its revision flag alone: other native readers
 * still own it. Return whether this toggle can act, for hover highlights. */
static int wb_refresh_toggle(u8 *W, u8 *b, int blocked)
{
    if (!readable(W, 0x108) || !W[0xFE] || !readable(b, WB_HIT + 0x10) ||
        *(const u32 *)b != WB_VT_TOGGLE) return 0;
    int enabled = W[0x104] && !blocked;
    WbEnable(b, enabled);
    WbEnemyLock(b, !W[0x105]);
    return enabled;
}

static int wb_container(const u8 *w)
{
    const u32 *vt = *(const u32 *const *)w;
    return vt_ptr(vt) && readable(vt + 10, 4) && vt[10] == WB_VT_KIDS;
}

static void wb_walk(u8 *w, u8 *parent, u32 depth, int shown)
{
    if (g_wb_n >= WB_MAX || !readable(w, 0x60)) return;
    u32 vt = *(const u32 *)w;
    if (!vt_ptr((const void *)(__SIZE_TYPE__)vt)) return;
    wb_node *n = &g_wb[g_wb_n++];
    n->w = w; n->parent = parent; n->vt = vt; n->depth = depth; n->shown = shown;
    if (depth >= WB_DEPTH || !wb_container(w)) return;
    u8 *end = w + 0x54, *node = *(u8 **)(w + 0x5C);
    for (u32 k = 0; node != end && k < 64 && readable(node, 0xC); k++) {
        u8 *c = node - 8;
        int vis = readable(c, 0x28) && widget_shown(c);
        wb_walk(c, w, depth + 1, shown && vis);
        node = *(u8 **)(node + 8);
    }
}

static void wb_put(u8 *w, const float *r)
{
    if (!readable(w, WB_HIT + 0x10)) return;
    memcpy(w + WB_RECT, r, 16);
    memcpy(w + WB_HIT, r, 16);
}

static int wb_shown(const u8 *w)
{
    for (u32 i = 0; i < g_wb_n; i++) if (g_wb[i].w == w) return g_wb[i].shown;
    return 0;
}

static void wb_log_controls(void)
{
    static u32 last = ~0u, budget;
    u32 sig = g_wb_ncontrol;
    for (u32 i = 0; i < g_wb_ncontrol; i++) {
        const wb_control *c = &g_wb_control[i];
        sig = sig * 31 + c->component[0x104] + 2 * (u32)wb_shown(c->button);
    }
    if (sig == last || budget >= 16) return;
    last = sig; budget++;
    sbuf b = SBUF(160);
    sb_s(&b, "dui: panel controls bound "); sb_i(&b, (int)g_wb_ncontrol);
    for (u32 i = 0; i < g_wb_ncontrol; i++) {
        const wb_control *c = &g_wb_control[i];
        sb_s(&b, " [own="); sb_i(&b, c->component[0x104]);
        sb_s(&b, " legacy-visible="); sb_i(&b, wb_shown(c->button)); sb_s(&b, "]");
    }
    sb_log(&b);
}

static void wb_place(u8 *w, const float *r)
{
    if (!readable(w, WB_HIT + 0x10)) return;
    wb_put(w, r);
    if (g_wb_nspot >= WB_SPOTS) return;
    wb_spot *s = &g_wb_spot[g_wb_nspot++];
    s->w = w; s->vt = *(const u32 *)w;
    memcpy(s->r, r, 16);
}

/* The redraw was switched off: the moved buttons lay themselves out again, in the game's own places. */
static void wb_release(void)
{
    u32 n = g_wb_nspot;
    wb_controls_clear();
    g_pl_hits.shown = 0;
    for (u32 i = 0; i < n && i < WB_SPOTS; i++) {
        u8 *w = g_wb_spot[i].w;
        if (readable(w, WB_HIT + 0x10) && *(const u32 *)w == g_wb_spot[i].vt) w[0x26] &= (u8)~8;
    }
}

/* Bind the drawn cells for root input/hover, and relocate the native info/passenger buttons. */
static void wb_relocate(u8 *panel)
{
    memset(&g_pl_click, 0, sizeof g_pl_click);
    g_wb_nspot = 0;
    g_wb_ncontrol = 0;
    if (!g_wb_actions_enabled) { g_wb_panel = 0; return; }
    g_wb_panel = panel;
    if (g_wb_pressed.button && (g_wb_press_n != g_pm.n ||
        memcmp(g_wb_press_ids, g_pm.id, sizeof g_wb_press_ids))) g_wb_pressed.button = 0;
    u8 **wc = *(u8 ***)(panel + PM_WCOMPS);
    u32 nw = *(const u32 *)(panel + PM_NWCOMPS);
    if (nw > 64 || !readable(wc, 4 * nw)) nw = 0;
    /* 0xE69DC0, used by native Draw, returns game+0x58 != 0 (orders blocked). */
    int blocked = wb_orders_blocked();
    for (u32 k = 0; k < nw; k++) {
        u8 *W = wc[k];
        if (readable(W, 0x108) && *(const u32 *)W == WB_VT_WEAPON)
            wb_refresh_toggle(W, *(u8 **)(W + 0xD0), blocked);
    }
    g_wb_n = 0;
    wb_walk(panel, 0, 0, 1);
    if (!g_pl_hits.shown) return;
    g_wb_tick = GetTickCount();
    g_wb_events = g_ui_events;

    /* Lay out whatever is dirty first, parents before children, as the skipped DrawChildren would have: a button
     * still dirty when the mouse arrives lays itself out again from its vanilla parent (0x1169D00 -> 0x10C4250),
     * which would undo the move below. */
    for (u32 i = 0; i < g_wb_n; i++)
        if (g_wb[i].shown && !(g_wb[i].w[0x26] & 8)) WbLayout(g_wb[i].w);

    for (u32 i = 0; i < g_wb_n; i++)
        if (g_wb[i].vt == WB_VT_INFO && g_wb[i].shown) { wb_place(g_wb[i].w, g_pl_hits.name); g_pl_click.name = 1; break; }

    if (g_pl_hits.sup_shown) {
        for (u32 k = 0; k < 3 && k < nw; k++) {
            u8 *b = readable(wc[k], 0xD4) ? *(u8 **)(wc[k] + 0xD0) : 0;
            if (!readable(wc[k], 0x108) || !wc[k][0xFE] || !readable(b, 0xF9) ||
                *(const u32 *)b != WB_VT_TOGGLE) continue;
            wb_control_add(wc[k], b, g_pl_hits.sup[k]);
            g_pl_click.sup[k] = wc[k][0x104] && !blocked;
        }
        wb_log_controls();
        return;
    }

    /* weapon toggles: each component to the column of its weapons */
    int placed[PM_COLS] = {0};
    for (u32 k = 0; k < nw; k++) {
        u8 *W = wc[k];
        if (!readable(W, 0x108) || *(const u32 *)W != WB_VT_WEAPON || !W[0xFE] || W[0xE8]) continue;
        const u32 *pr = *(const u32 *const *)(W + 0xF4);
        u32 np = *(const u32 *)(W + 0xF8);
        if (!np || np > 64 || !readable(pr, 8 * np)) continue;
        int col = -1;
        for (u32 i = 0; i < np && col < 0; i++)
            if (pr[2 * i] < 16 && pr[2 * i + 1] < 16 && g_pm.wcol[pr[2 * i]][pr[2 * i + 1]])
                col = g_pm.wcol[pr[2 * i]][pr[2 * i + 1]] - 1;
        if (col < 0 || placed[col] || !g_pl_hits.col_shown[col]) continue;
        u8 *b = *(u8 **)(W + 0xD0);
        if (!readable(b, 0xF9) || *(const u32 *)b != WB_VT_TOGGLE) continue;
        wb_control_add(W, b, g_pl_hits.col[col]);
        placed[col] = 1;
        g_pl_click.col[col] = W[0xFE] && W[0x104] && !blocked;
    }

    /* transport buttons, one per selected unit */
    wb_log_controls();
    u8 **tb = *(u8 ***)(panel + 0x110);
    if (readable(tb, 16))
        for (u32 i = 0; i < 4; i++) {
            u8 *b = tb[3 - i];
            if (readable(b, 0x108) && *(const u32 *)b == WB_VT_TRANSPORT && b[0x104] && g_pl_hits.cargo_shown[i] &&
                wb_shown(b)) {
                wb_place(b, g_pl_hits.cargo[i]);
                g_pl_click.cargo[i] = 1;
            }
        }
}

/* Hands the event to one placed button the way 0x10C5290 hands it to a child, after putting it back on its cell. */
static void wb_input(const wb_spot *s, void *in, u8 *event)
{
    u8 *w = s->w;
    if (!readable(w, WB_HIT + 0x10) || *(const u32 *)w != s->vt) return;
    if (!(w[0x26] & 2) || (w[0x27] & 1)) return;
    w[0x26] = (u8)((w[0x26] & 0x7F) | (event[0x2C] ? 0 : 0x80));
    if (!(w[0x26] & 8)) WbLayout(w);
    wb_put(w, s->r);
    w[0x26] |= 0x40;
    ((fn_wb_input)(*(void ***)w)[3])(w, in, event);
    w[0x26] &= (u8)~0x40;
    WbAfterInput(w);
}

/* On the panel as drawn: its body, or a fire-detail block standing on it. The space beside a block is the map's. */
static int wb_panel_hit(float x, float y)
{
    if (pl_in(g_pl_hits.frame, x, y)) return 1;
    for (u32 k = 0; k < PM_COLS; k++)
        if (g_pl_hits.detail_shown[k] && pl_in(g_pl_hits.detail[k], x, y)) return 1;
    return 0;
}

static void wb_panel_input_ours(void *panel, void *in, u8 *event)
{
    u8 *p = panel;
    if (!(p[0x26] & 8)) WbLayout(p);
    p[0x50] |= 1;
    for (u32 i = 0; i < g_wb_nspot; i++) wb_input(&g_wb_spot[i], in, event);
    p[0x50] &= (u8)~1;
    WbFlushDeferred(p);
    float x = *(const float *)(event + 0x20), y = *(const float *)(event + 0x24);
    if (!event[0x2C] && !event[0x33] && !*(const u32 *)(event + 0x34) && wb_panel_hit(x, y) &&
        !wb_control_hit(x, y)) {
        event[0x33] = 1;
        *(u32 *)(event + 0x34) = 0;
    }
}

/* The game's own children take the input unless the replacement panel is up and the click is its (or the guard
 * around it faulted, or it has been switched off). */
static void THISCALL hk_panel_input(void *panel, void *in, u8 *event)
{
    u8 *p = panel;
    if (p == g_wb_panel && g_pl_hits.shown && p[P_SHOWN] && ui_fresh(g_wb_tick, g_wb_events) &&
        readable(event, 0x40)) {
        WG_GUARD(WF_PANEL) { wb_panel_input_ours(panel, in, event); return; }
    }
    WbChildrenInput(panel, in, event);
}

static void install_panel_input(void)
{
    static const u8 c_children[10] = {0x55, 0x8B, 0xEC, 0x6A, 0xFF, 0x68, 0xB0, 0x95, 0x80, 0x01}; /* 0x10C5290 */
    static const u8 c_after[9] = {0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0, 0x81, 0xEC, 0x9C};          /* 0x10C4300 */
    static const u8 c_flush[10] = {0x55, 0x8B, 0xEC, 0x6A, 0xFF, 0x68, 0x18, 0x68, 0x8B, 0x01};    /* 0x10C0B00 */
    static const u8 c_button[9] = {0x53, 0x8B, 0xD9, 0xF6, 0x43, 0x26, 0x08, 0x75, 0x05};          /* 0x1169D00 */
    static const u8 c_blocked[8] = {0x83, 0x79, 0x58, 0x00, 0x0F, 0x95, 0xC0, 0xC3};            /* 0xE69DC0 */
    static const u8 c_lock[10] = {0x8A, 0x44, 0x24, 0x04, 0x88, 0x81, 0xA8, 0x03, 0x00, 0x00}; /* 0x11F6F40 */
    static const u8 c_action[15] = {0x56,0x8B,0xF1,0x80,0x7E,0x54,0x00,0x74,0x57,0x80,0x7E,0x4E,0x00,0x74,0x51};
    static const u8 c_active[18] = {0x33,0xC0,0x38,0x86,0x88,0x00,0x00,0x00,0x0F,0x94,0xC0,0x50,0x8D,0x46,0x90,0x50,0xFF,0x12};
    static const u8 c_checked[10] = {0x8A,0x44,0x24,0x04,0x88,0x81,0xF8,0x00,0x00,0x00};
    if (original_u32(PANEL_VTABLE + 12) != 0x010C5290 || !bytes_match(0x10C5290, c_children, 10) ||
        !bytes_match(0x10C4300, c_after, 9) || !bytes_match(0x10C0B00, c_flush, 10) ||
        !bytes_match(0x1169D00, c_button, 9) || original_u32(WB_VT_TOGGLE + 12) != 0x01169D00 ||
        original_u32(WB_VT_INFO + 12) != 0x01169D00 || original_u32(WB_VT_TRANSPORT + 12) != 0x01169D00 ||
        original_u32(WB_VT_TOGGLE + 0x40) != 0x01169360 || !bytes_match(0xE69DC0, c_blocked, 8) ||
        !bytes_match(0x11F6F40, c_lock, 10) || !bytes_match(0x11DCF00, c_action, 15) ||
        !bytes_match(0x11F5134, c_active, 18) || !bytes_match(0x118C960, c_checked, 10)) {
        log_s("dui: panel clicks disabled (expected WarGame3.exe build 131544)\n");
        return;
    }
    hook_slot_replace(PANEL_VTABLE + 12, 0x010C5290, (void *)hk_panel_input, &WbChildrenInput);
    g_wb_actions_enabled = 1;
    log_s("dui: panel clicks v2: weapon/supply cells use root input and native actions\n");
}

#endif
