/* Service: the damage module's tick on the sim thread: suppression recovery and unstun (module, tick), once per unit and
 * sim step, after the game's own. The panel copies the suppression (panel_damage.h), so also that of a unit that has
 * never been suppressed, and the labels follow the sim clock's rate for the stun stripes. Requires patch.h. */
#ifndef WGMOD_DAMAGE_TICK_H
#define WGMOD_DAMAGE_TICK_H

#include "lib/handlers.h"

#define DAMAGE_TICK 0x00CA0620u   /* thiscall (module, tick), ret 4 */
typedef void (*damage_tick_fn)(void *mod, void *tick);
static int g_damage_tick_ok;
static fn_void_ptr orig_damage_tick;

static void THISCALL hk_damage_tick(void *mod, void *tick)
{
    orig_damage_tick(mod, tick);
    HANDLERS_CALL(WH_DAMAGE_TICK, damage_tick_fn, (mod, tick));
}

static void install_damage_tick(void)
{
    static const u8 b_tick[6] = {0x83, 0xEC, 0x08, 0x56, 0x8B, 0xF1};   /* sub esp,8; push esi; mov esi,ecx */
    g_damage_tick_ok = hook(DAMAGE_TICK, b_tick, 6, (void *)hk_damage_tick, &orig_damage_tick);
}

#endif
