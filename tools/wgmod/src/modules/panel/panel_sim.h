/* ------------------------------------------------------------------------------------------------ */
#ifndef WGMOD_PANEL_SIM_H
#define WGMOD_PANEL_SIM_H

/* Selected-unit panel: sim-thread snapshots of the weapon manager                                   */
/*
 * The panel draws on the UI thread, but real ammo, aim and fire status live in sim objects (the weapon manager M,
 * its turrets T, weapons W, stocks S, and the unit's movement and damage modules) that the sim thread changes and
 * frees. Reading them from the UI thread can race a free, and a pointer check can't close that window.
 *
 * So the sim thread copies the values instead. The weapon publish 0xDAF8F0 runs at the end of every weapon manager
 * Update (0xDB1B10, vtable slot +0x38) and on unit init (0xDB1F40, +0x34), on the thread that owns those objects;
 * its hook (panel_model.h) fills a pm_sim_unit there and stores it here. The UI thread only reads these copies,
 * never a sim pointer. Every unit is captured, not only the selected ones, so a unit selected while the game is
 * paused (no Updates) still has its last state.
 *
 * The snapshots live in a record_table.h, found by the UI weapon data the panel already has (the proxy module +0xF4).
 */

#include "lib/record_table.h"

#define PM_SIM_T     8          /* turrets per unit */
#define PM_SIM_W     16         /* weapons per unit, all turrets */
#define PM_SIM_SLOTS 4096

typedef struct {
    float last;                 /* W+0x30 sim time of the last shot */
    float ready;                /* S+0x20 sim time the next shot is allowed */
    float base_shot, base_salvo;    /* ammunition A+0x5C / A+0xD0, 0 when unknown */
    int res, loaded, per, shots, cap;   /* S+0x00 / +0x08 / +0x10 / +0x14 / +0x18 */
    u8 stock;                   /* S was readable */
    u8 guid_wait;               /* S+0x28 == 3 and S+0x04 > 0: a guided shot is outstanding */
    u8 guiding;                 /* W+0x28 != 0 */
    u8 disabled;                /* W+0x69 (TCriticalEffect weapon disable) */
    u8 move_crit;               /* W+0x68 (can't fire on the move) */
    u8 unstabilised;            /* mount +0x1C == 0 */
    u8 align;                   /* its turret is turning to its assigned target (pm_fire_status) */
} pm_sim_wpn;

typedef struct {
    float end, start;           /* T+0x28 / T+0x2C aiming times */
    signed char state;          /* T+0x84 (0..6), -1 unknown */
    u8 ok;                      /* T was readable */
} pm_sim_tur;

typedef struct {
    signed char moving, block;  /* pm_moving / pm_unit_block, -1 unknown */
    u8 nt;
    u8 nw[PM_SIM_T], first[PM_SIM_T];
    pm_sim_tur t[PM_SIM_T];
    pm_sim_wpn w[PM_SIM_W];
} pm_sim_unit;

RECORD_TABLE(g_psim,pm_sim_unit,PM_SIM_SLOTS);

/* Sim thread: the values of weapon W (on turret T, may be 0). */
static void pm_snap_weapon(pm_sim_wpn *s, const u8 *W, const u8 *T)
{
    memset(s, 0, sizeof *s);
    if (!readable(W, 0x70)) return;
    s->last = float_at(W, 0x30);
    const u8 *S = *(const u8 *const *)(W + 0x6C);
    if (readable(S, 0x30)) {
        s->stock = 1;
        s->res = *(const int *)S;
        s->loaded = *(const int *)(S + 8);
        s->per = *(const int *)(S + 0x10);
        s->shots = *(const int *)(S + 0x14);
        s->cap = *(const int *)(S + 0x18);
        s->ready = float_at(S, 0x20);
        s->guid_wait = *(const int *)(S + 0x28) == 3 && *(const int *)(S + 4) > 0;
    }
    const u8 *mount = *(const u8 *const *)(W + 0x14);
    const u8 *A = readable(mount, 0x10) ? *(const u8 *const *)(mount + 0xC) : 0;
    if (readable(A, 0xD4)) { s->base_shot = float_at(A, 0x5C); s->base_salvo = float_at(A, 0xD0); }
    s->unstabilised = readable(mount, 0x1D) && !mount[0x1C];
    s->guiding = *(const u32 *)(W + 0x28) != 0;
    s->disabled = W[0x69] != 0;
    s->move_crit = W[0x68] != 0;
    /* The two-axis and hull-mounted turret predicates test alignment; other turret kinds have different readiness
     * meanings, so their failed readiness flag is never called alignment. */
    if (readable(T, 0x124)) {
        u32 vt = *(const u32 *)T;
        s->align = (vt == 0x019BEF94 || vt == 0x019BF1E4) && *(const u8 *const *)(T + 0x80) == W && T[0x88] &&
                   !T[0xB5] && *(const u32 *)(T + 0x120) != 0xFFFFFFFFu;
    }
}

/* Sim thread: the aiming state of turret T. */
static void pm_snap_turret(pm_sim_tur *s, const u8 *T)
{
    memset(s, 0, sizeof *s);
    s->state = -1;
    if (!readable(T, 0x88)) return;
    s->ok = 1;
    int st = *(const int *)(T + 0x84);
    s->state = st >= 0 && st <= 6 ? (signed char)st : -1;
    s->end = float_at(T, 0x28);
    s->start = float_at(T, 0x2C);
}

/* Weapon w of turret t in a snapshot, or 0. */
static const pm_sim_wpn *pm_sim_weapon(const pm_sim_unit *u, u32 t, u32 w)
{
    if (!u || t >= u->nt || !u->t[t].ok || w >= u->nw[t]) return 0;
    return &u->w[u->first[t] + w];
}

static const pm_sim_tur *pm_sim_turret(const pm_sim_unit *u, u32 t)
{
    return u && t < u->nt && u->t[t].ok ? &u->t[t] : 0;
}

#endif
