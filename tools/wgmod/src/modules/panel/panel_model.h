/* ------------------------------------------------------------------------------------------------ */
#ifndef WGMOD_PANEL_MODEL_H
#define WGMOD_PANEL_MODEL_H

/* Selected-unit panel redesign: the data model, read from the game                                  */
/*
 * pm_collect() fills a pm_model (panel_layout.h) for the selected stack: the TObjectId list at P+0xE8, count
 * P+0xEC (1..4 units of one type). The UI modules are read on the UI thread during the panel's Draw, right after
 * its own Update; the sim's values come from snapshots taken on the sim thread (panel_sim.h).
 *
 * UI-side modules: ProxyModule(proxy, key), key from the table at [0x2026170] (the getters 0xB12880 etc.):
 *   +0x03C damage (TModernWarfareUnitLogicDamageModuleData): +0x18 max HP, +0x1C damage taken (floats),
 *          +0x20 morale state 0..3; exact suppression comes from panel_damage.h's copied sim data.
 *   +0x060 experience (TModernWarfareUnitLogicExperienceModuleData, 0x24 bytes, published by 0xA969E0):
 *          +0x18 level, +0x1C level offset, +0x20 progress to the next level 0..1 (1 at the top level).
 *          The shown rank is clamp(+0x18 - +0x1C, [T+0x20], [T+0x1C]), T = [0x2026C0C] (0xC9BE20).
 *   +0x164 fuel (TModernWarfareUnitLogicFuelModuleData, published by 0xC73970): +0x18 max, +0x1C current,
 *          +0x20 burn per 0.2 s tick while moving (FuelCapacity / FuelMoveDuration * 0.2, set by TFuelModule init
 *          0xC73E50), +0x24 idle burn per second (only TCriticalEffect_LoseFuel's leak, setter 0xC75180),
 *          +0x28 consumption multiplier (only TCriticalEffect_IncreaseFuelConsumption, setter 0xC75120; 1 otherwise).
 *          All copied from TFuelModule +0x18..+0x28 by 0xC73970. The sim burns rate * multiplier + idle * 0.2 per
 *          tick while moving (0xC7182C). Displayed autonomy uses the base rate for both current and max:
 *          crits drain the current value faster without changing its scale or the full-tank maximum.
 *          The game's panel (Update 0x11E099F..0x11E0A64, then 0x11DDD40 with the stack's sums at P+0xD8 / P+0xD4)
 *          shows one fuel text for the stack: coloured only for an identified unit (current / max <= 0.4 Text[3],
 *          0 Text[6], else Text[0]); "current / max" (T_SLASH2) only for identified own or allied units, the max
 *          alone (T_SLAMMO) otherwise. No bar.
 *   +0x1A0 transport (getter 0xB1C6D0): +0x18 the passenger's unit id, +0x1C non-zero when it isn't to be shown.
 *          Update (0x11E0B44) shows it only for the player's own units (P+0xDF, set at 0x11E02AF when the unit's
 *          team matches the player's), on the TransportableButton [[P+0x110] + 4 * (3 - i)] of unit i.
 *   +0x188 supply (supply vehicles): +0x1C max, +0x20 current. The game's panel shows it, with the fuel's rules and
 *          widget, only for a unit with no fuel module or fuel descriptor (FOBs; 0x11E09D8..0x11E0A2A).
 *   +0x0F4 weapons (see tools/re/panel-notes.md): turret +0x4 active weapon, +0x8 aim and +0xC shot reload (0..100),
 *          +0x10 hit chance, +0x14 bit 7 engaged; weapon +0x4 name (string handle), +0x1C interface group
 *          (< 0 hidden, otherwise sorted/compacted into three columns), +0x20 ammo-deduplication index, +0x28 enabled.
 * Descriptor modules: [proxy+4] is the unit's descriptor map, 0xAFC450(map, &key) the lookup:
 *   +0x0E4 entry +0x28 / +0x2C: the unit name's localisation token (Update 0x11E0D50 builds the text with
 *          0x731110(text, dictionary [0x2013400], token)).
 *   +0x080 [[entry]+0x18]+0xC: the HP shown at full health (Update 0x11E0CD9: shown = that * (max - damage) / max).
 * Text: 0x73D470(text, &handle) resolves a text to an interned wide string handle (node +0x0 refcount, +0xC an
 * MSVC std::wstring: 8-wchar inline buffer or pointer, +0x1C length, +0x20 capacity), released by 0x504300;
 * 0x732230 destroys the text.
 *
 * Real ammo comes from the sim (see tools/re/panel-notes.md for the stock S fields): the sim weapon manager M behind the
 * UI weapon data publishes into its bridge in 0xDAF8F0, hooked to snapshot M on the sim thread (panel_sim.h); the
 * panel reads only those snapshots, never a sim object. A weapon W
 * (M+0x20 turrets, turret +0x20 weapons of 0x70 bytes) has its stock at W+0x6C and its ammunition descriptor
 * at [[W+0x14]+0xC], whose +0xD0 is the time between salvos and +0x58 the aim time (the descriptor loader registers
 * the NDF properties by name with their offsets, 0xC2FB3A: TempsDeVisee 0x58, TempsEntreDeuxTirs 0x5C,
 * TempsEntreDeuxSalves 0xD0).
 *
 * Aim and reload come from the sim's own start / end times, so every modifier (veterancy, morale, the random part
 * of a first aim) is in them, and the bars and the countdowns can't disagree:
 *   Aim: the sim turret T = [M+0x20][t] (the UI turret t is T+0x1B4, copied by 0xA6A4A0) has its state at T+0x84
 *     (0xD8FD20, the UI publish: 0/1 not aiming, 2 aiming, 3..6 aimed), and while aiming the times T+0x2C (start)
 *     and T+0x28 (end), set in 0xD8DD55 when aiming starts (end = 0xD89CF0: now + TempsDeVisee * the unit's aim
 *     modifier 0xCE0F20, other formulas for other states). The UI's aim = (now - T+0x2C) / (T+0x28 - T+0x2C).
 *   Reload: the UI's reload progress (0xCE5A00, stock states 1/2) = (now - W+0x30) / (S+0x20 - W+0x30): W+0x30 is
 *     the weapon's last shot, S+0x20 the time the next shot is allowed. The stock's shot handler (0xD9AE90)
 *     schedules both clocks here: with rounds still loaded it adds TempsEntreDeuxTirs; after the last shot it
 *     schedules the salvo reload. Remaining loaded rounds distinguish the two for the display. The unmodified
 *     base (A+0x5C for shots, A+0xD0 for salvos) is used only when the last shot isn't known.
 * The sim clock moves in 0.2 s steps; sim_now() runs on between steps from the wall clock (at most one step).
 *
 * Only what the game's own panel shows. Update (0x11E0040) sets, per selection:
 *   P+0xDE identified by the player's team (0x131B3B0(visibility module, ...) == 2, 0x11E0339). When not, the
 *          names become the localised "HUD_UNKN" (token string 0x1A0086C, dictionary [0x2013568], 0x11E0369) and
 *          the weapons module is skipped (0x11E0A69), so there are no weapons and no supply mode (0x11E11DB).
 *   P+0xDF the player's own (0x11E02AF): the passenger is shown (0x11E0B35), the weapon toggles take clicks.
 *   P+0xE0 own or allied (0x131C0F0, 0x11E02ED), copied into each WeaponInfoComponent's +0x105: its ammo text
 *          (0x11DDF10) is "current / max" (T_SLASH2) for allied units, the max alone (T_SLAMMO) otherwise.
 * The fire panels' aim and reload bars (0x11DED15..0x11DF069) don't depend on either: they show the UI turret's
 * +0x8 / +0xC (0..100) for any identified unit while it's engaged. So for an enemy (not own or allied) the model
 * keeps the full load, the hit chance and those two UI bars, and drops the rounds left, the salvo, the sim times
 * and countdowns, the exact suppression (morale state only), the fuel level (normal / low / empty only) and the
 * autonomy left (the max is kept, without crits), the current supply and the veterancy progress. For an unidentified unit it also drops the name, the weapons, the
 * supply and the fuel.
 */

#ifndef PANEL_MODEL_TIMING_ONLY
#include "panel_damage.h"

#define PM_SEL_IDS       0xE8
#define PM_SEL_COUNT     0xEC
#define PM_IDENTIFIED    0xDE     /* panel: the player's team has identified the selection */
#define PM_OWN           0xDF     /* panel: the selection is the player's own */
#define PM_ALLIED        0xE0     /* panel: the selection is the player's own or an ally's */
#define PM_UNKN_DICT     0x02013568
#define PM_UNKN_TOKEN    0x01A0086C   /* "HUD_UNKN" */
#define PM_XP_TABLE      0x02026C0C

#define VT_SIM_WEAPONS 0x019BF3A8
#define VT_IATO3D_WPN  0x019BF87C

/* ---- text ---- */

#include "lib/text_ascii.h"

static unit_name_text_cache g_pm_names[5] = {{{~0u, ~0u}, ""}, {{~0u, ~0u}, ""}, {{~0u, ~0u}, ""}, {{~0u, ~0u}, ""},
                                      {{~0u, ~0u}, ""}};

/* The game's text for "unknown unit", as its panel shows for an unidentified selection. */
static void pm_unknown_name(char *out, u32 cap)
{
    static unit_name_text_cache nc = {{~0u, ~0u}, ""};
    u32 tok[2] = {0, 0};
    TokenFromString(tok, (const char *)PM_UNKN_TOKEN);
    loc_text(PM_UNKN_DICT, tok[0], tok[1], out, cap, &nc);
    if (!out[0]) { u32 i = 0; for (const char *q = "Unknown"; *q && i + 1 < cap; q++) out[i++] = *q; out[i] = 0; }
}

/* The passenger of unit slot, own units only (as the game's panel). */
static void pm_passenger(pm_unit *u, u32 slot, void *unit, void *umap, const u8 *keys, int own)
{
    u->passenger[0] = 0;
    if (!own) return;
    const u8 *tm = ui_module(unit, keys, UNIT_KEY_TRANSPORT, 0x20);
    if (!tm || tm[0x1C]) return;
    void *pu = UnitMapFind(umap, *(const u32 *)(tm + 0x18));
    if (!readable(pu, 8)) return;
    void *dmap = *(void **)((u8 *)pu + 4);
    if (!readable(dmap, 0x34)) return;
    unit_name_text(dmap, keys, u->passenger, sizeof u->passenger, &g_pm_names[1 + slot]);
    strip_tags(u->passenger);
    if (!u->passenger[0]) { u->passenger[0] = '?'; u->passenger[1] = 0; }
}

/* ---- per unit ---- */
#endif

#include "panel_sim.h"

/* Real ammo of one weapon column of one unit from its sim stock (snapshot W, may be 0). last: the column's latest
 * shot (sim time, < 0 unknown), the start of the reload. */
static void pm_real(pm_wpn *o, const pm_sim_wpn *W, float last, float now)
{
    o->reload = -1;   /* also for a weapon with nothing to load, which showed a full reload bar */
    if (!W || !W->stock) return;
    int res = W->res, cur = W->loaded, per = W->per, shots = W->shots, cap = W->cap;
    if (per <= 0 || shots <= 0 || res < 0 || cur < 0) return;
    float ready = W->ready;
    o->rounds = (res + cur) / per;
    o->cap = cap / per;
    o->salvo_n = shots;
    o->salvo_left = cur / per;
    o->reload_s = 0;
    o->shot_reload = 0;
    o->wait = W->guid_wait ? PM_WAIT_GUID : PM_WAIT_NONE;
    if (o->wait) return;      /* reload has not started; never synthesize a loaded salvo from an old clock */
    if (o->rounds > 0) {
        if (now >= 0 && ready > now) {
            o->shot_reload = o->salvo_left > 0;
            /* the reload's real length (veterancy, morale...) is next shot - last shot, as the game's own bar */
            float dur = last >= 0 && last < ready ? ready - last : 0;
            if (!(dur > 0 && dur < 600)) dur = o->shot_reload ? W->base_shot : W->base_salvo;
            if (dur < ready - now) dur = ready - now;
            o->reload = 1 - (ready - now) / dur;
            o->reload_s = ready - now;
        } else if (o->salvo_left == 0) {
            /* reloaded: the next salvo is moved out of the reserve on the next shot */
            o->salvo_left = o->rounds < shots ? o->rounds : shots;
        }
    }
}

/* Aim progress and time left from sim turret T (see the header); keeps the UI's value when T is unknown. */
static void pm_aim(pm_wpn *o, const pm_sim_tur *T, float now)
{
    o->aim_s = 0;
    if (!T || now < 0) return;
    int st = T->state;
    if (st < 0 || st > 6) return;
    if (st < 2) { o->aim = 0; return; }
    if (st > 2) { o->aim = 1; return; }
    float end = T->end, start = T->start;
    if (!(end > start && end - start < 600)) { o->aim = 1; return; }
    float p = (now - start) / (end - start);
    o->aim = p < 0 ? 0 : p > 1 ? 1 : p;
    o->aim_s = end > now ? end - now : 0;
}

/* Pure snapshot classification: no aiming / movement / firing routines are invoked by the UI. Alignment was
 * classified on the sim thread (pm_snap_weapon). */
static void pm_fire_status(pm_wpn *o, const pm_sim_wpn *W, int moving, int unit_block)
{
    o->blocked = PM_BLOCK_NONE;
    if (!W) return;
    if (unit_block > 0) o->blocked = unit_block;
    else if (W->disabled) o->blocked = PM_BLOCK_DISABLED;
    else if (moving > 0 && (W->move_crit || W->unstabilised)) o->blocked = PM_BLOCK_MOVING;

    if (W->guiding) o->wait = PM_WAIT_GUID;
    if (unit_block < 0 || o->blocked || o->wait || !o->on || o->rounds == 0 || !o->engaged) return;
    if (W->align) o->wait = PM_WAIT_ALGN;
}

/* Native snapshot capture and selected-unit readers. */
#ifndef PANEL_MODEL_TIMING_ONLY
#include "panel_status.h"

static fn_void orig_wpn_publish;
static void pm_wpn_capture(const void *mod)
{
    const u8 *m = mod;
    if (!readable(m, 0xD0) || *(const u32 *)m != VT_SIM_WEAPONS) return;
    const u8 *b = *(const u8 *const *)(m + 0xC);
    if (!readable(b, 0x24) || *(const u32 *)b != VT_IATO3D_WPN) return;
    pm_sim_unit snap;            /* on this thread's stack: about 0.9 KB */
    const void *buf[3];
    bridge_buffers(b, buf);
    pm_sim_capture(m, &snap);
    record_store(&g_psim, b, buf, &snap);
}
static void THISCALL hk_wpn_publish(void *mod)   /* sim thread: every weapon manager Update, and unit init */
{
    orig_wpn_publish(mod);
    WG_GUARD(WF_PANEL) { pm_wpn_capture(mod); }
}

/* UI thread: the selection slot's copy of its unit's snapshot. A store in progress on every retry keeps the last
 * copy for the same data for up to half a second rather than blanking the ammo for a frame. */
static struct { const u8 *data; u32 ms; pm_sim_unit u; } g_psim_view[4];
static const pm_sim_unit *pm_sim_view(u32 slot, const u8 *data)
{
    u32 now = GetTickCount();
    pm_sim_unit fresh;           /* a failed find leaves a torn copy: never in the kept one */
    if (record_find(&g_psim, data, &fresh)) {
        g_psim_view[slot].u = fresh;
        g_psim_view[slot].data = data;
        g_psim_view[slot].ms = now;
        return &g_psim_view[slot].u;
    }
    if (g_psim_view[slot].data == data && now - g_psim_view[slot].ms < 500) return &g_psim_view[slot].u;
    g_psim_view[slot].data = 0;
    return 0;
}

#include "panel_weapons.h"

static void pm_unit_read(pm_model *pm, u32 slot, void *unit, const u8 *keys, float now, int identified)
{
    pm_unit *u = &pm->u[slot];
    memset(u, 0, sizeof *u);
    u->rank = -1;
    u->supp = -1;
    u->autonomy_s = u->autonomy_max_s = -1;

    const u8 *dm = ui_module(unit, keys, UNIT_KEY_DAMAGE, 0x24);
    if (dm) {
        u->has_morale = 1;
        float max = float_at(dm, 0x18), dmg = float_at(dm, 0x1C);
        int shown = 0;
        void *map = *(void **)((u8 *)unit + 4);
        if (readable(map, 0x34)) {
            u32 key = *(const u32 *)(keys + UNIT_KEY_HPDESC);
            const u8 *e = DescFind(map, &key);
            const u8 *d = readable(e, 0x1C) ? *(const u8 *const *)(e + 0x18) : 0;
            if (readable(d, 0x10)) shown = *(const int *)(d + 0xC);
        }
        if (max > 0) {
            float f = (max - dmg) / max;
            if (f < 0) f = 0;
            if (f > 1) f = 1;
            if (shown <= 0 || shown > 100) shown = (int)(max + 0.5f);
            u->hp_max = (float)shown;
            u->hp = f * shown;
            u->has_hp = 1;
        }
        u32 p = *(const u32 *)(dm + 0x20);
        if (p <= 3) u->morale = (int)p;
        pm_damage_data damage;
        if (!pm->enemy && record_find(&g_pm_damage, dm, &damage)) {
            u->supp = damage.supp;
            u->supp_max = damage.max;
        } else if (!pm->enemy && u->morale == 0) {   /* no copy yet: calm is all there is to say */
            u->supp = 0;
            u->supp_max = 1;
        }
    }

    const u8 *xm = ui_module(unit, keys, UNIT_KEY_XP, 0x24);
    const u8 *xt = *(const u8 *const *)PM_XP_TABLE;
    if (xm) {
        int lo = 0, hi = 4;
        if (readable(xt, 0x24)) { hi = *(const int *)(xt + 0x1C); lo = *(const int *)(xt + 0x20); }
        if (hi < lo || hi > 9) { lo = 0; hi = 4; }
        int r = *(const int *)(xm + 0x18) - *(const int *)(xm + 0x1C);
        u->rank = r < lo ? lo : r > hi ? hi : r;
        u->rank_top = u->rank >= hi;
        u->xp = float_at(xm, 0x20);
        if (!(u->xp >= 0)) u->xp = 0;
        if (u->xp > 1) u->xp = 1;
        if (pm->enemy) u->xp = -1;     /* the game shows the rank icon alone (0x11E0C64..0x11E0CB2), never progress */
    }

    /* Fuel (0x11DDD40): the game colours it low / empty only for an identified unit, and gives the level only for own
     * or allied ones. So an enemy keeps normal / low / empty, an unidentified unit nothing. */
    const u8 *fm = identified ? ui_module(unit, keys, UNIT_KEY_FUEL, 0x2C) : 0;
    if (fm && float_at(fm, 0x18) > 0) {
        u->has_fuel = 1;
        u->fuel_max = float_at(fm, 0x18);
        u->fuel = float_at(fm, 0x1C);
        if (pm->enemy) {
            /* the game gives an enemy's max (T_SLAMMO): as autonomy, at the plain burn rate, so a fuel crit doesn't show */
            u->autonomy_max_s = pm_autonomy(u->fuel_max, float_at(fm, 0x20), 0, 1);
            pm_fuel_coarse(&u->fuel, &u->fuel_max);
        } else {
            float rate = float_at(fm, 0x20), idle = float_at(fm, 0x24), mult = float_at(fm, 0x28);
            u->autonomy_s = pm_autonomy(u->fuel, rate, 0, 1);
            u->autonomy_max_s = pm_autonomy(u->fuel_max, rate, 0, 1);
            u->fuel_crit = idle > 0 || (mult >= 0 && mult != 1);
        }
    }
    if (!identified) return;     /* the game's panel shows no weapons and no supply for these */
    const u8 *sm = ui_module(unit, keys, UNIT_KEY_SUPPLY, 0x24);
    if (sm && float_at(sm, 0x1C) > 0) {
        u->has_supply = 1;
        u->supply_max = float_at(sm, 0x1C);
        u->supply = pm->enemy ? -1 : float_at(sm, 0x20);     /* an enemy's: the max alone (T_SLAMMO, 0x11DDE8C) */
    }

    const u8 *wd = ui_module(unit, keys, UNIT_KEY_WEAPONS, 0x28);
    if (wd) pm_unit_weapons(pm, slot, wd, now, pm->enemy);
}

/* Supply vehicles: Update (0x11E11D7..0x11E153E) sets P+0x140 for an identified supply vehicle (P+0xDE; the
 * toggles take clicks only on the player's own, WeaponInfoComponent +0x104 = P+0xDF) and turns the
 * first three WeaponInfoComponents W = [P+0x124][k] into supply toggles: W+0xE4 = kind (0 ammo, 2 fuel, 1 repair),
 * the ToggableWeaponButton [W+0xD0] shows supply module +0x27 / +0x26 / +0x28 (1 = supplying) as B+0xF8 = !flag,
 * and 0x11DE350(W, 1) sets W+0xE8 so its click sends the supply order instead of the weapon order. The button is
 * read rather than the module because a click flips it at once (the module follows a lockstep turn later). */
#define PM_SUP_MODE      0x140
#define PM_WCOMPS        0x124
#define PM_NWCOMPS       0x128
static void pm_supply_toggles(const u8 *panel, pm_model *pm)
{
    static const u32 kind[3] = {0, 2, 1};
    pm->sup_toggles = 0;
    if (!panel[PM_SUP_MODE] || !panel[PM_IDENTIFIED]) return;
    u8 *const *w = *(u8 *const *const *)(panel + PM_WCOMPS);
    u32 n = *(const u32 *)(panel + PM_NWCOMPS);
    if (n < 3 || n > 64 || !readable(w, 12)) return;
    int on[3];
    for (u32 k = 0; k < 3; k++) {
        if (!readable(w[k], 0xEC) || *(const u32 *)(w[k] + 0xE4) != kind[k] || !w[k][0xE8]) return;
        const u8 *b = *(const u8 *const *)(w[k] + 0xD0);
        if (!readable(b, 0xF9) || *(const u32 *)b != 0x01A01998) return;
        on[k] = !b[0xF8];
    }
    for (u32 k = 0; k < 3; k++) pm->sup_on[k] = on[k];
    pm->sup_toggles = 1;
}

/* Fills pm from the panel's selection; returns 0 when there is nothing to show. */
static int pm_collect(const u8 *panel, pm_model *pm)
{
    memset(pm, 0, sizeof *pm);
    const u32 *ids = *(const u32 *const *)(panel + PM_SEL_IDS);
    u32 n = *(const u32 *)(panel + PM_SEL_COUNT);
    if (n > 4) n = 4;
    if (!n || !readable(ids, 4 * n) || !*(void **)SEL_HANDLER) return 0;
    void *map = unit_map();
    const u8 *keys = *(const u8 *const *)UNIT_KEYS;
    if (!map || !readable(keys, 0x1A4)) return 0;
    float now = sim_now();
    /* own and allied units are always identified; the flag is only refreshed while a visibility module exists */
    int allied = panel[PM_ALLIED] != 0, identified = panel[PM_IDENTIFIED] || allied;
    pm->enemy = !allied;
    for (u32 i = 0; i < n; i++) {
        void *unit = UnitMapFind(map, ids[i]);
        if (!readable(unit, 8)) continue;
        if (!pm->n) {
            void *dmap = *(void **)((u8 *)unit + 4);
            if (!identified) pm_unknown_name(pm->name, sizeof pm->name);
            else if (readable(dmap, 0x34)) unit_name_text(dmap, keys, pm->name, sizeof pm->name, &g_pm_names[0]);
            pm->command = identified ? strip_tags(pm->name) : 0;
        }
        pm->id[pm->n] = ids[i];
        pm_unit_read(pm, pm->n, unit, keys, now, identified);
        pm_passenger(&pm->u[pm->n], pm->n, unit, map, keys, panel[PM_OWN] != 0);
        pm->n++;
    }
    pm_supply_toggles(panel, pm);
    return pm->n;
}

/* Where the unit panel's own layouts come from. */
static const wg_fingerprint g_panel_model_guards[] = {
    {0xDAF8FA,0x3,0x1ECD9CABu}, /* publish(M): mov ecx,[ebp+0xc], the bridge */
    {0x11E0121,0x6,0xDDF6430Cu}, /* Update: mov eax,[esi+0xe8] */
    {0x11E0090,0x7,0xF590A098u}, /* cmp dword [esi+0xec],0 */
    {0x11E1110,0x7,0x1410C6CDu}, /* interface group */
    {0x11E1120,0x4,0xE6BB7FF2u}, /* skip negatives */
    {0xA96A0C,0x6,0x2B93F067u}, /* experience +0x1C */
    {0xC7182C,0x25,0xC7626039u}, /* fuel burnt while moving and standing */
    {0xC73EA9,0x12,0x9274CF58u}, /* its rate */
    {0xD8DD5D,0x13,0x375E03D8u}, /* turret: aim end, start, state 2 */
    {0xCD75E6,0xB,0x126940B1u}, /* weapon: a shot's base time */
    {0xCD1BD0,0x8,0xBD3E9E3Cu}, /* guided: +0x28 */
    {0xD8E020,0x1B,0xE4211866u}, /* turret aligned: +0x80, +0xB5, +0x88 */
    {0xCEA470,0x7,0xD6A0B053u}, /* weapon +0x69: switched off by a crit */
    {0xCEA480,0x7,0xD5A0AEC0u}, /* weapon +0x68: by moving */
    {0xC9F01D,0x6,0x6460C264u}, /* damage +0x1C7: stunned */
    {0xC9D719,0x9,0x9BF7D005u}, /* the stun property */
    {0xB17250,0xA,0x9C797BA0u}, /* state 7: moving */
    {0xD8FDBB,0xC,0x9C9F4447u}, /* aim times published at +0x28/+0x2C */
    {0xCE5A12,0xA,0x6C1D433Au}, /* reload end +0x20, last shot +0x30 */
    {0x11E0BD8,0x3,0x74D4DFD2u}, /* passenger id */
    {0x11E0BF5,0x4,0xDE8A69E1u}, /* passenger hidden */
    {0x11E02AF,0x6,0xAC25E23Cu}, /* P+0xDF: own */
    {0x11E0C37,0x6,0x799C5727u}, /* buttons [P+0x110] */
    {0x11E05A2,0x7,0x45065D03u}, /* index 0xC */
    {0x11E1086,0x4,0xAF9B8585u}, /* index -= 4 */
    {0x11E11DB,0x6,0x3A2CA40Fu}, /* mov al,[esi+0xde] */
    {0x11E1277,0xD,0xE7FF1C4Fu}, /* supply toggles: P+0x140, list P+0x124 */
    {0x11E1286,0x3,0x34C0DB5Eu}, /* ammunition */
    {0x11E1302,0xA,0xF08B9777u}, /* as kind 0 */
    {0x11E1378,0x3,0xA5BB7D13u}, /* fuel */
    {0x11E13EE,0xA,0x50331955u}, /* as kind 2 */
    {0x11E1464,0x3,0xB3BB931Du}, /* spare parts */
    {0x11E14DA,0xA,0xA05F5866u}, /* as kind 1 */
    {0x11E034C,0x6,0x557F9D35u}, /* mov [esi+0xde],cl */
    {0x11E02F2,0x6,0xD24BD773u}, /* mov [esi+0xe0],al */
    {0x11E0364,0xB,0x0B724D91u}, /* the "unknown" name's token */
    {0x11E036F,0x4,0xA35C3D45u}, /* dict */
    {0x11E0A69,0x7,0x43CA7147u}, /* weapons gate */
    {0x1A0086C,0x9,0x152771A3u}, /* HUD_UNKN */
    {0x11DDF44,0x7,0xFDEE21DEu}, /* allied ammo text */
};

static void install_panel_model(void)
{
    /* publish(M): sub esp,8; push ebp; mov ebp,ecx; mov [esp+8],ebp */
    static const u8 b_pub[10] = {0x83, 0xEC, 0x08, 0x55, 0x8B, 0xE9, 0x89, 0x6C, 0x24, 0x08};
    hook(0xDAF8F0, b_pub, 10, (void *)hk_wpn_publish, &orig_wpn_publish);
}
#endif

#endif
