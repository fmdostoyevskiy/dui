/* Service: what the simulation tells a unit label about its units' turrets, each tick and label. The engaged turret is
 * kept per label (g_ul_wpn, for the UI thread); handlers see every unit of the label (WH_LABEL_UNIT), then the label
 * (WH_LABEL_TICK), on the simulation's thread. */
#ifndef WGMOD_UNIT_LABELS_H
#define WGMOD_UNIT_LABELS_H

#include "lib/game_clock.h"
#include "lib/handlers.h"
#include "lib/record_table.h"
#include "lib/unit_tiles.h"     /* UT_NO_TARGET */

/* rec: the same for the units of a label and then the label; not to be read, only compared. */
typedef void (*label_unit_fn)(const u32 *units, const void *id, const void *rec);
typedef void (*label_tick_fn)(const void *label, const void *rec);
static int g_unit_labels_ok;

#define UL_LABEL_VT     0x01987B48u   /* TGfxInstanceCompanyInfoLabel */
#define UL_LABEL_AMMO        0x0F8         /* missile / shell / bullet fractions, -1 = no such weapon */
#define UL_WPN_UNIT      0x00BFDF20u   /* one unit's weapons into the label's ammo / aim record (cdecl) */
#define UL_WPN_LABEL     0x00C017C0u   /* that record into L's pending fields (label module, rec), ret 4 */
#define TURRET_UI          0x1B4         /* T's UI copy: +0x4 active weapon index (-1 none), +0x14 flags (bit 7 engaged) */
#define TURRET_STATE       0x084         /* turret state: 0/1 idle, 2 aiming, 3..6 aimed */
#define TURRET_AIM_T1      0x028         /* aim end (sim time) */
#define TURRET_AIM_T0      0x02C         /* aim start */
#define TURRET_TARGET      0x120         /* target entity handle, -1 none */
#define TURRET_WEAPONS     0x020         /* weapons, inline, TURRET_WEAPON_SIZE each; count at +4 */
#define TURRET_WEAPON_SIZE        0x070

/* The symbols the player has on the labels, as the redesigned ones saw them: 1 RTS, 2 NATO; 0 not seen. */
static u32 g_ul_icon_style;

/* The module of unit *id in a label's unit collection, or 0: the lookup at 0xBFE084 (damage) and 0xBFDF24 (weapons),
 * by the id's low half in the collection's two spans. Sim thread only. */
static u8 *ul_unit_module(const u32 *units, const void *id)
{
    if (!units || !units[0] || !id) return 0;
    u32 i = *(const unsigned short *)id;
    u8 *m = i < units[2] ? ((u8 **)units[1])[i] : 0;
    if (!m && i < units[4]) m = ((u8 **)units[3])[i];
    return heap_ptr(m) ? m : 0;
}

/* What the tile needs from the turret the game's label shows, per label L, written every sim tick. */
typedef struct {
    u32 target, turret;       /* target handle T+0x120 (UT_NO_TARGET: nothing engaged), the turret T */
    int tstate, rounds;       /* T+0x84; rounds in its weapons' stocks (reserve + loaded), -1 unknown */
    float aim_start, aim_end; /* T+0x2C / T+0x28 */
} ul_wpn_data;
typedef struct { ul_wpn_data d; float written; } ul_wpn_rec;
RECORD_TABLE(g_ul_wpn, ul_wpn_rec, 4096);

static float ul_sim_clock(void)   /* sim thread: the sim time, as 0xBB04D0 */
{
    int ticks = sim_ticks();
    return ticks >= 0 ? (float)ticks * 0.2f : -1;
}

/* 0xC02C20 resets a flag, calls 0xBFDF20(units, &id, rec, &flag) for each unit of the label, then 0xC017C0(label
 * module, rec). 0xBFDF20 fills rec's aim fields from the first turret that is engaged ([T+0x1B4+0x14] bit 7, which
 * 0xD9014F copies from T+0x88, the target / weapon eligibility; no stock gate, so a reloading turret stays engaged)
 * with an active weapon ([T+0x1B4+4] != -1), and sets the flag. From that turret: its target T+0x120 (an entity
 * handle, -1 none, 0xD891F1), its state and aim clock (T+0x84, T+0x2C start, T+0x28 end, set at 0xD8DD5D), and its
 * weapons (T+0x20, 0x70 bytes each, count T+0x24; [T+0x80] is the active one). Weapon W: W+0x30 its last shot
 * (0xCD75DA, max(last, now)), stock S = [W+0x6C] (panel_model.h): S+0x00 reserve, S+0x08 rounds left in the
 * salvo. Sim thread only. */
static struct { void *rec; float now; ul_wpn_data d; } g_ul_wacc;
typedef void(__attribute__((cdecl)) *ul_fn_wunit)(void *, void *, void *, void *);
static ul_fn_wunit orig_wpn_unit;
static void ul_wpn_turret(u8 *T, ul_wpn_data *d)
{
    d->target = *(u32 *)(T + TURRET_TARGET);
    d->turret = (u32)T;
    d->tstate = *(int *)(T + TURRET_STATE);
    d->aim_start = *(float *)(T + TURRET_AIM_T0);
    d->aim_end = *(float *)(T + TURRET_AIM_T1);
    d->rounds = -1;
    u8 *ws = *(u8 **)(T + TURRET_WEAPONS);
    u32 nw = *(u32 *)(T + TURRET_WEAPONS + 4);
    if (nw > 16 || !mapped_ptr(ws, nw * TURRET_WEAPON_SIZE)) return;
    int rounds = 0;
    for (u32 i = 0; i < nw; i++) {
        u8 *S = *(u8 **)(ws + i * TURRET_WEAPON_SIZE + 0x6C);
        if (mapped_ptr(S, 12)) rounds += *(int *)S + *(int *)(S + 8);
    }
    d->rounds = rounds;
}
/* The engaged turret of unit *id that fires next, or 0: the one 0xBFDF20 takes the label's aim from. Sim thread only. */
static u8 *ul_engaged_turret(const u32 *units, const void *id)
{
    u8 *m = ul_unit_module(units, id);
    if (!mapped_ptr(m, 0x28)) return 0;
    u8 **tur = *(u8 ***)(m + 0x20);
    u32 nt = *(u32 *)(m + 0x24);
    if (nt > 16 || !mapped_ptr(tur, nt * 4)) return 0;
    for (u32 t = 0; t < nt; t++) {
        u8 *T = tur[t];
        if (!mapped_ptr(T, TURRET_UI + 0x18)) continue;
        u8 *ui = T + TURRET_UI;
        if (*(int *)(ui + 4) != -1 && (signed char)ui[0x14] < 0) return T;
    }
    return 0;
}
static void ul_wpn_unit_note(void *units, void *id, void *rec, void *flag, u8 before)
{
    if (before || !flag || !*(u8 *)flag) return;   /* this unit gave the label its turret */
    u8 *T = ul_engaged_turret(units, id);
    if (!T) return;
    ul_wpn_turret(T, &g_ul_wacc.d);
    g_ul_wacc.rec = rec; g_ul_wacc.now = ul_sim_clock();
}
static void __attribute__((cdecl)) ul_wpn_unit(void *units, void *id, void *rec, void *flag)
{
    u8 before = flag ? *(u8 *)flag : 1;
    orig_wpn_unit(units, id, rec, flag);
    WG_GUARD(WF_UNIT_LABELS) { ul_wpn_unit_note(units, id, rec, flag, before); }
    HANDLERS_CALL(WH_LABEL_UNIT, label_unit_fn, (units, id, rec));
}
static fn_void_ptr orig_wpn_label;
static void ul_wpn_label_note(void *mod, void *rec)
{
    u8 *l = *(u8 **)((u8 *)mod + 0x10);
    float now = ul_sim_clock();
    if (!heap_ptr(l) || now < 0) { g_ul_wacc.rec = 0; return; }
    ul_wpn_rec w = {{UT_NO_TARGET, 0, 0, -1, 0, 0}, now};   /* nothing engaged */
    if (g_ul_wacc.rec == rec && g_ul_wacc.now == now) w.d = g_ul_wacc.d;
    record_store(&g_ul_wpn, l, 0, &w);
    g_ul_wacc.rec = 0;   /* rec is the writer's stack local, the same for every label */
}
static void THISCALL ul_wpn_label(void *mod, void *rec)
{
    orig_wpn_label(mod, rec);
    WG_GUARD(WF_UNIT_LABELS) { ul_wpn_label_note(mod, rec); }
    HANDLERS_CALL(WH_LABEL_TICK, label_tick_fn, (*(void **)((u8 *)mod + 0x10), rec));
}

static void install_unit_labels(void)
{
    /* The turret lookup in 0xBFDF20 (M+0x20 turrets, 0x5BA420 = T+0x1B4) and T's UI copy (0xD8FD3E). */
    static const u8 h_wunit[7] = {0x8B, 0x4C, 0x24, 0x04, 0x83, 0x39, 0x00};   /* mov ecx,[esp+4]; cmp dword [ecx],0 */
    static const u8 h_wlbl[6] = {0x55, 0x8B, 0x69, 0x10, 0x85, 0xED};          /* push ebp; mov ebp,[ecx+0x10]; test */
    static const u8 c_wtur[6] = {0x8B, 0x70, 0x20, 0x8B, 0x40, 0x24};          /* 0xBFDF5F */
    static const u8 c_wui[7] = {0x8D, 0x81, 0xB4, 0x01, 0x00, 0x00, 0xC3};     /* 0x5BA420 */
    static const u8 c_tpub[18] = {0x8B, 0xB3, 0x80, 0x00, 0x00, 0x00, 0x8B, 0xBB, 0x84, 0x00, 0x00, 0x00,
                                  0x89, 0xBB, 0xB4, 0x01, 0x00, 0x00};         /* 0xD8FD3E */
    static const u8 c_ttgt[7] = {0x83, 0xBE, 0x20, 0x01, 0x00, 0x00, 0xFF};     /* 0xD891F1 cmp [esi+0x120],-1 */
    static const u8 c_taim[18] = {0xD9, 0x5B, 0x28, 0xE8, 0x6B, 0x27, 0xE2, 0xFF, 0xD9, 0x5B, 0x2C,
                                  0xC7, 0x83, 0x84, 0x00, 0x00, 0x00, 0x02};   /* 0xD8DD5D end, start, state 2 */
    static const u8 c_twpn[16] = {0x8B, 0x53, 0x24, 0x33, 0xC0, 0x85, 0xD2, 0x74, 0x19, 0x8B, 0x4B, 0x20,
                                  0x66, 0x90, 0x3B, 0xCE};                     /* 0xD8FD62 weapons, count */
    static const u8 c_wlast[5] = {0xF3, 0x0F, 0x11, 0x46, 0x30};               /* 0xCD75DA W+0x30 = last shot */
    if (bytes_match(0xBFDF5F, c_wtur, 6) && bytes_match(0x5BA420, c_wui, 7) && bytes_match(0xD8FD3E, c_tpub, 18) &&
        bytes_match(0xD891F1, c_ttgt, 7) && bytes_match(0xD8DD5D, c_taim, 18) && bytes_match(0xD8FD62, c_twpn, 16) &&
        bytes_match(0xD8FD75, (const u8 *)"\x83\xC1\x70", 3) && bytes_match(0xCD75DA, c_wlast, 5)) {
        hook(UL_WPN_UNIT, h_wunit, 7, (void *)ul_wpn_unit, &orig_wpn_unit);
        hook(UL_WPN_LABEL, h_wlbl, 6, (void *)ul_wpn_label, &orig_wpn_label);
        g_unit_labels_ok = 1;
        return;
    }
    log_s("dui: unit labels' turrets not recognised (build/layout mismatch)\n");
    patch_refuse();
}

#endif
