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
static int readable(const void *p, u32 n) { return obj_ptr(p) && probe_readable(p, n); }

#include "panel_damage.h"

#define PM_KEYS          0x02026170
#define PM_SEL_IDS       0xE8
#define PM_SEL_COUNT     0xEC
#define PM_KEY_DAMAGE    0x03C
#define PM_KEY_XP        0x060
#define PM_KEY_HPDESC    0x080
#define PM_KEY_NAME      0x0E4
#define PM_KEY_WEAPONS   0x0F4
#define PM_KEY_FUEL      0x164
#define PM_KEY_SUPPLY    0x188
#define PM_KEY_TRANSPORT 0x1A0
#define PM_IDENTIFIED    0xDE     /* panel: the player's team has identified the selection */
#define PM_OWN           0xDF     /* panel: the selection is the player's own */
#define PM_ALLIED        0xE0     /* panel: the selection is the player's own or an ally's */
#define PM_UNKN_DICT     0x02013568
#define PM_UNKN_TOKEN    0x01A0086C   /* "HUD_UNKN" */
#define PM_XP_TABLE      0x02026C0C
#define PM_LOC_DICT      0x02013400

typedef void *(THISCALL *fn_desc_find)(void *map, const u32 *key);
typedef void(THISCALL *fn_text_loc)(void *text, u32 dict_lo, u32 dict_hi, u32 tok_lo, u32 tok_hi);
typedef void *(THISCALL *fn_text_resolve)(void *text, u32 *handle);
typedef void *(THISCALL *fn_token)(void *token, const char *s);
#define DescFind        ((fn_desc_find)0x00AFC450)
#define TextLocalised   ((fn_text_loc)0x00731110)
#define TextResolve     ((fn_text_resolve)0x0073D470)
#define TokenFromString ((fn_token)0x004F7420)          /* 8-byte localisation token from its ASCII name */
#define TextDtor2       ((fn_void)0x00732230)
#define StrRelease      ((fn_void)0x00504300)

#define VT_SIM_WEAPONS 0x019BF3A8
#define VT_IATO3D_WPN  0x019BF87C

/* Sim time in seconds: 0xBB04D0 = ticks [[0x201D318]+0xD0] * 0.2 (0xAAEDF0). -1 outside a match.
 * Between ticks it runs on with the wall clock, by at most one tick (so a paused game stops within 0.2 s), which
 * keeps the bars and countdowns smooth instead of stepping 5 times a second. */
#define SIM_CLOCK 0x0201D318
static int sim_ticks(void)
{
    const u8 *c = *(const u8 *const *)SIM_CLOCK;
    return readable(c, 0xD4) ? *(const int *)(c + 0xD0) : -1;
}
static float sim_now(void)
{
    static int last_tick = -1;
    static u32 last_ms;
    int tick = sim_ticks();
    if (tick < 0) return -1;
    u32 ms = GetTickCount();
    if (tick != last_tick) { last_tick = tick; last_ms = ms; }
    u32 dt = ms - last_ms;
    if (dt > 200) dt = 200;
    return (float)tick * 0.2f + (float)dt * 0.001f;
}

/* ---- text ---- */

#include "lib/text_ascii.h"

static void pm_wstr(u32 handle, char *out, u32 cap)
{
    const u8 *node = (const u8 *)(__SIZE_TYPE__)handle;
    u32 n = 0;
    if (readable(node, 0x24)) {
        u32 len = *(const u32 *)(node + 0x1C), wcap = *(const u32 *)(node + 0x20);
        const unsigned short *s = wcap >= 8 ? *(const unsigned short *const *)(node + 0xC)
                                            : (const unsigned short *)(node + 0xC);
        if (len > 200) len = 200;
        if (readable(s, 2 * len)) n = wg_text(s, len, out, cap);
    }
    out[n] = 0;
}

/* A unit name's token -> text, cached per use (resolving goes through the game's localisation dictionary):
 * cache 0 is the selection's type, 1..4 the passengers of the selected units. */
typedef struct { u32 tok[2]; char s[96]; } pm_name_cache;
static pm_name_cache g_pm_names[5] = {{{~0u, ~0u}, ""}, {{~0u, ~0u}, ""}, {{~0u, ~0u}, ""}, {{~0u, ~0u}, ""},
                                      {{~0u, ~0u}, ""}};

/* Localised text of token lo:hi from the dictionary at dict, cached in nc. */
static void pm_loc(u32 dict, u32 lo, u32 hi, char *out, u32 cap, pm_name_cache *nc)
{
    if (lo != nc->tok[0] || hi != nc->tok[1]) {
        nc->tok[0] = lo; nc->tok[1] = hi;
        nc->s[0] = 0;
        u32 text[4] = {0, 0, 0, 0}, handle = 0;
        TextLocalised(text, *(const u32 *)dict, *(const u32 *)(dict + 4), lo, hi);
        TextResolve(text, &handle);
        pm_wstr(handle, nc->s, sizeof nc->s);
        if (handle) StrRelease(&handle);
        TextDtor2(text);
    }
    u32 i = 0;
    for (; nc->s[i] && i + 1 < cap; i++) out[i] = nc->s[i];
    out[i] = 0;
}

static void pm_name(void *map, const u8 *keys, char *out, u32 cap, pm_name_cache *nc)
{
    u32 key = *(const u32 *)(keys + PM_KEY_NAME);
    const u8 *e = DescFind(map, &key);
    out[0] = 0;
    if (!readable(e, 0x30)) return;
    u32 lo = *(const u32 *)(e + 0x28), hi = *(const u32 *)(e + 0x2C);
    pm_loc(PM_LOC_DICT, lo, hi, out, cap, nc);
}

/* The game's text for "unknown unit", as its panel shows for an unidentified selection. */
static void pm_unknown_name(char *out, u32 cap)
{
    static pm_name_cache nc = {{~0u, ~0u}, ""};
    u32 tok[2] = {0, 0};
    TokenFromString(tok, (const char *)PM_UNKN_TOKEN);
    pm_loc(PM_UNKN_DICT, tok[0], tok[1], out, cap, &nc);
    if (!out[0]) { u32 i = 0; for (const char *q = "Unknown"; *q && i + 1 < cap; q++) out[i++] = *q; out[i] = 0; }
}

/* The passenger of unit slot, own units only (as the game's panel). */
static void pm_passenger(pm_unit *u, u32 slot, void *unit, void *umap, const u8 *keys, int own)
{
    u->passenger[0] = 0;
    if (!own) return;
    const u8 *tm = ProxyModule(unit, *(const u32 *)(keys + PM_KEY_TRANSPORT));
    if (!readable(tm, 0x20) || tm[0x1C]) return;
    void *pu = UnitMapFind(umap, *(const u32 *)(tm + 0x18));
    if (!readable(pu, 8)) return;
    void *dmap = *(void **)((u8 *)pu + 4);
    if (!readable(dmap, 0x34)) return;
    pm_name(dmap, keys, u->passenger, sizeof u->passenger, &g_pm_names[1 + slot]);
    pm_strip_tags(u->passenger);
    if (!u->passenger[0]) { u->passenger[0] = '?'; u->passenger[1] = 0; }
}

/* ---- per unit ---- */
#endif

static float pm_f(const u8 *p, u32 o) { float f; memcpy(&f, p + o, 4); return f; }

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

    const u8 *dm = ProxyModule(unit, *(const u32 *)(keys + PM_KEY_DAMAGE));
    if (readable(dm, 0x24)) {
        u->has_morale = 1;
        float max = pm_f(dm, 0x18), dmg = pm_f(dm, 0x1C);
        int shown = 0;
        void *map = *(void **)((u8 *)unit + 4);
        if (readable(map, 0x34)) {
            u32 key = *(const u32 *)(keys + PM_KEY_HPDESC);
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

    const u8 *xm = ProxyModule(unit, *(const u32 *)(keys + PM_KEY_XP));
    const u8 *xt = *(const u8 *const *)PM_XP_TABLE;
    if (readable(xm, 0x24)) {
        int lo = 0, hi = 4;
        if (readable(xt, 0x24)) { hi = *(const int *)(xt + 0x1C); lo = *(const int *)(xt + 0x20); }
        if (hi < lo || hi > 9) { lo = 0; hi = 4; }
        int r = *(const int *)(xm + 0x18) - *(const int *)(xm + 0x1C);
        u->rank = r < lo ? lo : r > hi ? hi : r;
        u->rank_top = u->rank >= hi;
        u->xp = pm_f(xm, 0x20);
        if (!(u->xp >= 0)) u->xp = 0;
        if (u->xp > 1) u->xp = 1;
        if (pm->enemy) u->xp = -1;     /* the game shows the rank icon alone (0x11E0C64..0x11E0CB2), never progress */
    }

    /* Fuel (0x11DDD40): the game colours it low / empty only for an identified unit, and gives the level only for own
     * or allied ones. So an enemy keeps normal / low / empty, an unidentified unit nothing. */
    const u8 *fm = identified ? ProxyModule(unit, *(const u32 *)(keys + PM_KEY_FUEL)) : 0;
    if (readable(fm, 0x2C) && pm_f(fm, 0x18) > 0) {
        u->has_fuel = 1;
        u->fuel_max = pm_f(fm, 0x18);
        u->fuel = pm_f(fm, 0x1C);
        if (pm->enemy) {
            /* the game gives an enemy's max (T_SLAMMO): as autonomy, at the plain burn rate, so a fuel crit doesn't show */
            u->autonomy_max_s = pm_autonomy(u->fuel_max, pm_f(fm, 0x20), 0, 1);
            pm_fuel_coarse(&u->fuel, &u->fuel_max);
        } else {
            float rate = pm_f(fm, 0x20), idle = pm_f(fm, 0x24), mult = pm_f(fm, 0x28);
            u->autonomy_s = pm_autonomy(u->fuel, rate, 0, 1);
            u->autonomy_max_s = pm_autonomy(u->fuel_max, rate, 0, 1);
            u->fuel_crit = idle > 0 || (mult >= 0 && mult != 1);
        }
    }
    if (!identified) return;     /* the game's panel shows no weapons and no supply for these */
    const u8 *sm = ProxyModule(unit, *(const u32 *)(keys + PM_KEY_SUPPLY));
    if (readable(sm, 0x24) && pm_f(sm, 0x1C) > 0) {
        u->has_supply = 1;
        u->supply_max = pm_f(sm, 0x1C);
        u->supply = pm->enemy ? -1 : pm_f(sm, 0x20);     /* an enemy's: the max alone (T_SLAMMO, 0x11DDE8C) */
    }

    const u8 *wd = ProxyModule(unit, *(const u32 *)(keys + PM_KEY_WEAPONS));
    if (readable(wd, 0x28)) pm_unit_weapons(pm, slot, wd, now, pm->enemy);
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
    const u8 *keys = *(const u8 *const *)PM_KEYS;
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
            else if (readable(dmap, 0x34)) pm_name(dmap, keys, pm->name, sizeof pm->name, &g_pm_names[0]);
            pm->command = identified ? pm_strip_tags(pm->name) : 0;
        }
        pm->id[pm->n] = ids[i];
        pm_unit_read(pm, pm->n, unit, keys, now, identified);
        pm_passenger(&pm->u[pm->n], pm->n, unit, map, keys, panel[PM_OWN] != 0);
        pm->n++;
    }
    pm_supply_toggles(panel, pm);
    return pm->n;
}

static int install_panel_model(void)
{
    /* 0xDAF8F0 publish(M): sub esp,8; push ebp; mov ebp,ecx; mov [esp+8],ebp; then mov ecx,[ebp+0xc] (bridge) */
    static const u8 b_pub[10] = {0x83, 0xEC, 0x08, 0x55, 0x8B, 0xE9, 0x89, 0x6C, 0x24, 0x08};
    static const u8 c_pub[3] = {0x8B, 0x4D, 0x0C};
    static const u8 c_bwr[7] = {0x56, 0x8B, 0xF1, 0x8B, 0x46, 0x1C, 0xFF};       /* 0xA64240 bridge: data at +0x1C */
    static const u8 c_clk[6] = {0x8B, 0x0D, 0x18, 0xD3, 0x01, 0x02};             /* 0xBB04D0: mov ecx,[0x201D318] */
    static const u8 c_tick[9] = {0x51, 0x66, 0x0F, 0x6E, 0x81, 0xD0, 0x00, 0x00, 0x00}; /* 0xAAEDF0: movd xmm0,[ecx+0xd0] */
    static const u8 c_ids[6] = {0x8B, 0x86, 0xE8, 0x00, 0x00, 0x00};    /* Update: mov eax,[esi+0xe8] */
    static const u8 c_cnt[7] = {0x83, 0xBE, 0xEC, 0x00, 0x00, 0x00, 0x00}; /* cmp dword [esi+0xec],0 */
    /* key getters: mov eax,[0x2026170]; mov ecx,[eax+key] */
    static const u8 c_kdmg[8] = {0xA1, 0x70, 0x61, 0x02, 0x02, 0x8B, 0x48, 0x3C};
    static const u8 c_kxp[8] = {0xA1, 0x70, 0x61, 0x02, 0x02, 0x8B, 0x48, 0x60};
    static const u8 c_khp[11] = {0xA1, 0x70, 0x61, 0x02, 0x02, 0x8B, 0x88, 0x80, 0x00, 0x00, 0x00};
    static const u8 c_kwpn[11] = {0xA1, 0x70, 0x61, 0x02, 0x02, 0x8B, 0x88, 0xF4, 0x00, 0x00, 0x00};
    static const u8 c_wgroup[7] = {0x8B, 0x46, 0x20, 0x8B, 0x44, 0x02, 0x1C};      /* 0x11E1110 interface group */
    static const u8 c_whidden[4] = {0x85, 0xC0, 0x78, 0x6E};                      /* 0x11E1120 skip negatives */
    static const u8 c_kfuel[11] = {0xA1, 0x70, 0x61, 0x02, 0x02, 0x8B, 0x88, 0x64, 0x01, 0x00, 0x00};
    static const u8 c_ksup[11] = {0xA1, 0x70, 0x61, 0x02, 0x02, 0x8B, 0x88, 0x88, 0x01, 0x00, 0x00};
    /* Update: name token [entry+0x28/+0x2C] with key +0xE4, dictionary 0x2013400, 0x731110 */
    static const u8 c_name[6] = {0x8B, 0x89, 0xE4, 0x00, 0x00, 0x00};                 /* 0x11E0D56 */
    static const u8 c_tok[6] = {0x8B, 0x48, 0x28, 0x8B, 0x50, 0x2C};                  /* 0x11E0D73 */
    static const u8 c_dict[5] = {0xA1, 0x00, 0x34, 0x01, 0x02};                       /* 0x11E0D85 */
    static const u8 c_loc[5] = {0xE8, 0x71, 0x03, 0x55, 0xFF};                        /* 0x11E0D9A call 0x731110 */
    static const u8 c_find[6] = {0x8B, 0x41, 0x2C, 0x8B, 0x49, 0x30};                 /* 0xAFC450 */
    static const u8 c_desc[4] = {0x8B, 0x41, 0x04, 0xC3};                             /* 0x586670 */
    static const u8 c_hpd[9] = {0x8B, 0x40, 0x18, 0xF3, 0x0F, 0x10, 0x49, 0x18, 0xF3}; /* 0x11E0CF8 */
    static const u8 c_res[8] = {0x8B, 0x7D, 0x08, 0xC7, 0x07, 0x00, 0x00, 0x00};      /* 0x73D49F out handle */
    static const u8 c_rel[6] = {0x51, 0x56, 0x8B, 0xF1, 0x8B, 0x0E};                  /* 0x504300 */
    static const u8 c_tdtor[6] = {0x56, 0x8B, 0xF1, 0x8B, 0x46, 0x0C};                /* 0x732230 */
    static const u8 c_fuel[6] = {0x8B, 0x4E, 0x18, 0x89, 0x48, 0x18};                 /* 0xC73984 */
    static const u8 c_burn[37] = {0xF3, 0x0F, 0x10, 0x46, 0x20, 0xF3, 0x0F, 0x59, 0x45, 0xD8,         /* 0xC7182C */
                                  0xF3, 0x0F, 0x10, 0x4D, 0xE8, 0xF3, 0x0F, 0x59, 0x46, 0x28, 0xF3, 0x0F, 0x58,
                                  0xC8, 0xEB, 0x05, 0xF3, 0x0F, 0x10, 0x4D, 0xE8, 0xF3, 0x0F, 0x10, 0x46, 0x24, 0x47};
    static const u8 c_frate[18] = {0xF3, 0x0F, 0x10, 0x40, 0x18, 0xF3, 0x0F, 0x5E, 0x40, 0x1C,      /* 0xC73EA9 */
                                   0xF3, 0x0F, 0x59, 0x05, 0x68, 0xD7, 0x95, 0x01};
    static const u8 c_xp[6] = {0x8B, 0x4E, 0x14, 0x89, 0x48, 0x1C};                   /* 0xA96A0C experience +0x1C */
    static const u8 c_dpub[6] = {0x8B, 0x8E, 0xB0, 0x01, 0x00, 0x00};                 /* 0xCA04D8 */
    static const u8 c_ktr[11] = {0xA1, 0x70, 0x61, 0x02, 0x02, 0x8B, 0x88, 0xA0, 0x01, 0x00, 0x00};
    static const u8 c_tpid[3] = {0x8B, 0x40, 0x18};                                   /* 0x11E0BD8 passenger id */
    static const u8 c_thide[4] = {0x80, 0x78, 0x1C, 0x00};                            /* 0x11E0BF5 */
    static const u8 c_own[6] = {0x88, 0x86, 0xDF, 0x00, 0x00, 0x00};                  /* 0x11E02AF */
    static const u8 c_tarr[6] = {0x8B, 0x8E, 0x10, 0x01, 0x00, 0x00};                 /* 0x11E0C37 buttons [P+0x110] */
    static const u8 c_ti0[7] = {0xC7, 0x45, 0xDC, 0x0C, 0x00, 0x00, 0x00};            /* 0x11E05A2 index 0xC */
    static const u8 c_tdec[4] = {0x83, 0x6D, 0xDC, 0x04};                             /* 0x11E1086 index -= 4 */
    /* aim / reload times (pm_aim, pm_real) */
    static const u8 c_aimst[19] = {0xD9, 0x5B, 0x28, 0xE8, 0x6B, 0x27, 0xE2, 0xFF, 0xD9, 0x5B, 0x2C,   /* 0xD8DD5D */
                                   0xC7, 0x83, 0x84, 0x00, 0x00, 0x00, 0x02, 0x00};
    static const u8 c_aimui[12] = {0xF3, 0x0F, 0x10, 0x5B, 0x2C, 0x0C, 0x04, 0xF3, 0x0F, 0x10, 0x53, 0x28}; /* 0xD8FDBB */
    static const u8 c_rld[10] = {0xF3, 0x0F, 0x10, 0x52, 0x20, 0xF3, 0x0F, 0x10, 0x59, 0x30};  /* 0xCE5A12 */
    static const u8 c_shotbase[11] = {0x8B, 0x46, 0x14, 0x8B, 0x40, 0x0C, 0xF3, 0x0F, 0x10, 0x40, 0x5C}; /* 0xCD75E6 */
    static const u8 c_guid[8] = {0x83, 0x79, 0x28, 0x00, 0x0F, 0x95, 0xC0, 0xC3};
    static const u8 c_align[27] = {0x83, 0xB9, 0x80, 0x00, 0x00, 0x00, 0x00, 0x74, 0x25, 0x80, 0xB9, 0xB5, 0x00,
                                  0x00, 0x00, 0x00, 0x74, 0x1C, 0x80, 0xB9, 0x88, 0x00, 0x00, 0x00, 0x00, 0x74, 0x13};
    static const u8 c_disable[7] = {0x8A, 0x44, 0x24, 0x04, 0x88, 0x41, 0x69};
    static const u8 c_movecrit[7] = {0x8A, 0x44, 0x24, 0x04, 0x88, 0x41, 0x68};
    static const u8 c_stun[6] = {0x88, 0x9F, 0xC7, 0x01, 0x00, 0x00};
    static const u8 c_stunprop[9] = {0x6A, 0x44, 0x6A, 0x00, 0x68, 0xCC, 0x5E, 0x9B, 0x01};
    static const u8 c_moving[10] = {0x83, 0xB9, 0x70, 0x01, 0x00, 0x00, 0x07, 0x0F, 0x94, 0xC0};
    static const u8 c_spans[13] = {0x8B, 0x01, 0x8D, 0x55, 0xE8, 0x52, 0x8D, 0x55, 0xE0, 0x52, 0xFF, 0x50, 0x40};
    /* supply toggles (pm_supply_toggles) */
    static const u8 c_sown[6] = {0x8A, 0x86, 0xDE, 0x00, 0x00, 0x00};                 /* 0x11E11DB mov al,[esi+0xde] */
    static const u8 c_smode[13] = {0xC6, 0x86, 0x40, 0x01, 0x00, 0x00, 0x01, 0x8B, 0x86, 0x24, 0x01, 0x00, 0x00};
    static const u8 c_sammo[3] = {0x8A, 0x42, 0x27};                                  /* 0x11E1286 */
    static const u8 c_sk0[10] = {0xC7, 0x87, 0xE4, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}; /* 0x11E1302 */
    static const u8 c_sfuel[3] = {0x8A, 0x40, 0x26};                                  /* 0x11E1378 */
    static const u8 c_sk2[10] = {0xC7, 0x87, 0xE4, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00}; /* 0x11E13EE */
    static const u8 c_sspare[3] = {0x8A, 0x40, 0x28};                                 /* 0x11E1464 */
    static const u8 c_sk1[10] = {0xC7, 0x87, 0xE4, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00}; /* 0x11E14DA */
    /* identification / alliance flags and the "unknown" name */
    static const u8 c_ident[6] = {0x88, 0x8E, 0xDE, 0x00, 0x00, 0x00};                /* 0x11E034C mov [esi+0xde],cl */
    static const u8 c_ally[6] = {0x88, 0x86, 0xE0, 0x00, 0x00, 0x00};                 /* 0x11E02F2 mov [esi+0xe0],al */
    static const u8 c_unkn[11] = {0x68, 0x6C, 0x08, 0xA0, 0x01, 0xE8, 0xB2, 0x70, 0x31, 0xFF, 0xA1}; /* 0x11E0364 */
    static const u8 c_unkd[4] = {0x68, 0x35, 0x01, 0x02};                             /* 0x11E036F dict */
    static const u8 c_wgate[7] = {0x80, 0xBE, 0xDE, 0x00, 0x00, 0x00, 0x00};          /* 0x11E0A69 weapons gate */
    static const u8 c_tokfn[9] = {0x56, 0x68, 0xFF, 0xFF, 0xFF, 0x7F, 0xFF, 0x74, 0x24};  /* 0x4F7420 */
    static const u8 c_ammo[7] = {0x80, 0xBF, 0x05, 0x01, 0x00, 0x00, 0x00};           /* 0x11DDF44 allied ammo text */

    if (orig_wpn_publish) return 1;
    if (!bytes_match(0xDAF8F0, b_pub, 10) || !bytes_match(0xDAF8FA, c_pub, 3) ||
        !bytes_match(0xA64240, c_bwr, 7) || !bytes_match(0xBB04D0, c_clk, 6) || !bytes_match(0xAAEDF0, c_tick, 9) ||
        original_u32(0x019BF3DC) != 0xDB1F40 || original_u32(0x019BF87C + 0x20) != 0xA64240 ||
        !bytes_match(0x11E0121, c_ids, 6) || !bytes_match(0x11E0090, c_cnt, 7) ||
        !bytes_match(0xB12880, c_kdmg, 8) || !bytes_match(0xB15200, c_kxp, 8) || !bytes_match(0xB165D0, c_khp, 11) ||
        !bytes_match(0xB1F740, c_kwpn, 11) || !bytes_match(0xB15CF0, c_kfuel, 11) ||
        !bytes_match(0x11E1110, c_wgroup, 7) || !bytes_match(0x11E1120, c_whidden, 4) ||
        !bytes_match(0xB1BF00, c_ksup, 11) || !bytes_match(0x11E0D56, c_name, 6) ||
        !bytes_match(0x11E0D73, c_tok, 6) || !bytes_match(0x11E0D85, c_dict, 5) ||
        !bytes_match(0x11E0D9A, c_loc, 5) || !bytes_match(0xAFC450, c_find, 6) || !bytes_match(0x586670, c_desc, 4) ||
        !bytes_match(0x11E0CF8, c_hpd, 9) || !bytes_match(0x73D49F, c_res, 8) || !bytes_match(0x504300, c_rel, 6) ||
        !bytes_match(0x732230, c_tdtor, 6) || !bytes_match(0xC73984, c_fuel, 6) || !bytes_match(0xA96A0C, c_xp, 6) ||
        !bytes_match(0xC7182C, c_burn, 37) || !bytes_match(0xC73EA9, c_frate, 18) ||
        !bytes_match(0xCA04D8, c_dpub, 6) || !bytes_match(0xD8DD5D, c_aimst, 19) ||
        !bytes_match(0xCD75E6, c_shotbase, 11) ||
        !bytes_match(0xCD1BD0, c_guid, 8) || !bytes_match(0xD8E020, c_align, 27) ||
        !bytes_match(0xCEA470, c_disable, 7) || !bytes_match(0xCEA480, c_movecrit, 7) ||
        !bytes_match(0xC9F01D, c_stun, 6) || !bytes_match(0xC9D719, c_stunprop, 9) ||
        !bytes_match(0xB17250, c_moving, 10) || !bytes_match(0xA73E38, c_spans, 13) ||
        !bytes_match(0xD8FDBB, c_aimui, 12) || !bytes_match(0xCE5A12, c_rld, 10) || !bytes_match(0xB1C6D0, c_ktr, 11) ||
        !bytes_match(0x11E0BD8, c_tpid, 3) || !bytes_match(0x11E0BF5, c_thide, 4) || !bytes_match(0x11E02AF, c_own, 6) ||
        !bytes_match(0x11E0C37, c_tarr, 6) || !bytes_match(0x11E05A2, c_ti0, 7) || !bytes_match(0x11E1086, c_tdec, 4) ||
        !bytes_match(0x11E11DB, c_sown, 6) || !bytes_match(0x11E1277, c_smode, 13) ||
        !bytes_match(0x11E1286, c_sammo, 3) || !bytes_match(0x11E1302, c_sk0, 10) ||
        !bytes_match(0x11E1378, c_sfuel, 3) || !bytes_match(0x11E13EE, c_sk2, 10) ||
        !bytes_match(0x11E1464, c_sspare, 3) || !bytes_match(0x11E14DA, c_sk1, 10) ||
        !bytes_match(0x11E034C, c_ident, 6) || !bytes_match(0x11E02F2, c_ally, 6) ||
        !bytes_match(0x11E0364, c_unkn, 11) || !bytes_match(0x11E036F, c_unkd, 4) ||
        !bytes_match(0x11E0A69, c_wgate, 7) || !bytes_match(0x4F7420, c_tokfn, 9) ||
        !bytes_match(PM_UNKN_TOKEN, (const u8 *)"HUD_UNKN", 9) || !bytes_match(0x11DDF44, c_ammo, 7)) {
        log_s("dui: panel data disabled (expected WarGame3.exe build 131544)\n");
        return 0;
    }
    hook(0xDAF8F0, b_pub, 10, (void *)hk_wpn_publish, &orig_wpn_publish);
    if (!orig_wpn_publish) { log_s("dui: panel data: sim hook failed\n"); return 0; }
    return 1;
}
#endif

#endif
