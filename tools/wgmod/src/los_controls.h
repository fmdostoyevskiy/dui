/* Rail button callbacks (SLT / OPT / WPN / FA / MESH). No game orders here.
 * Stealth = selected unit's exposure; optics = selected unit's spotting.
 * The three ring sets (stealth, optics, weapons) are mutually exclusive: turning
 * one on turns the other two off. One atomic word makes that visible to every thread.
 * LOS_CONTROL_HELD marks an Alt session: los_controls_sync() (los.h) starts one
 * when left Alt goes down and hides every toggle on release, unless LOS_CONTROL_LATCHED
 * (a double tap of left Alt) keeps the session open without the key. The released session's
 * toggles are kept in the SAVED bits of the same word (mesh before the first
 * session), so the next press restores them without a separate, racy variable. */
#ifndef WGMOD_LOS_CONTROLS_H
#define WGMOD_LOS_CONTROLS_H

enum {
    LOS_CONTROL_STEALTH = 1, LOS_CONTROL_OPTICS = 2,
    LOS_CONTROL_WEAPONS = 4, LOS_CONTROL_ARMOR = 8,
    LOS_CONTROL_MESH = 32, LOS_CONTROL_TOGGLES = 47,
    LOS_CONTROL_RINGS = LOS_CONTROL_STEALTH | LOS_CONTROL_OPTICS | LOS_CONTROL_WEAPONS, LOS_CONTROL_HELD = 16, LOS_CONTROL_LATCHED = 64,
    /* Tracking is session-local; it is neither a rail toggle nor a saved choice. */
    LOS_CONTROL_FOLLOW_MOUSE = 128,
    LOS_CONTROL_SAVED_SHIFT = 8, LOS_CONTROL_SAVED = LOS_CONTROL_TOGGLES << LOS_CONTROL_SAVED_SHIFT
};
static volatile u32 g_los_controls = LOS_CONTROL_MESH << LOS_CONTROL_SAVED_SHIFT;

static u32 los_controls_raw(void)
{ return __sync_fetch_and_or(&g_los_controls,0); }

/* The live session only (HELD and the toggles in effect), never the saved bits. */
static u32 los_controls_state(void)
{ return los_controls_raw() & (LOS_CONTROL_HELD | LOS_CONTROL_TOGGLES); }

/* The word once the session in it is over: its toggles saved, HELD and LATCHED gone. */
static u32 los_controls_ended(u32 before)
{
    return before & LOS_CONTROL_HELD ? (before & LOS_CONTROL_TOGGLES) << LOS_CONTROL_SAVED_SHIFT :
        before & LOS_CONTROL_SAVED;
}
/* Ends the session whatever the key says, as when a match ends. */
static void los_controls_end(void)
{
    u32 before;
    do before = los_controls_raw();
    while (!__sync_bool_compare_and_swap(&g_los_controls,before,los_controls_ended(before)));
}

static void los_control_toggle(u32 control)
{
    if (control != LOS_CONTROL_STEALTH && control != LOS_CONTROL_OPTICS &&
        control != LOS_CONTROL_WEAPONS && control != LOS_CONTROL_ARMOR && control != LOS_CONTROL_MESH) return;
    u32 before, after;
    do {
        before = los_controls_raw();
        after = before ^ control;
        if ((after & control) && (control & LOS_CONTROL_RINGS)) after &= ~(LOS_CONTROL_RINGS & ~control);
    } while (!__sync_bool_compare_and_swap(&g_los_controls,before,after));
}

static inline void los_toggle_stealth(void) { los_control_toggle(LOS_CONTROL_STEALTH); }
static inline void los_toggle_optics(void) { los_control_toggle(LOS_CONTROL_OPTICS); }
static inline void los_toggle_weapons(void) { los_control_toggle(LOS_CONTROL_WEAPONS); }
static inline void los_toggle_front_armor(void) { los_control_toggle(LOS_CONTROL_ARMOR); }

static inline void los_toggle_mesh(void) { los_control_toggle(LOS_CONTROL_MESH); }

#endif
