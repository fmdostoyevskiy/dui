/* Read-only sim module access for the selected weapon status labels, on the sim thread (pm_sim_capture). */
#ifndef WGMOD_PANEL_STATUS_H
#define WGMOD_PANEL_STATUS_H

#include "lib/sim_modules.h"

/* The unit's module (0xA73DE0 movement; 0xD89206 damage), by its owner id: a stale current one gives way to the
 * pending one. */
static const u8 *pm_sim_module(const u8 *unit, u32 key_offset)
{
    module_span spans[2];
    if (!readable(unit, 0x24) || !module_spans(module_collection(0, key_offset), spans)) return 0;
    u32 id = *(const u32 *)(unit + 0x20);
    for (u32 i = 0; i < 2; i++) {
        const u8 *m = module_slot(&spans[i], id);
        if (readable(m, 0xC) && *(const u32 *)(m + 8) == id) return m;
    }
    return 0;
}

/* Same movement restriction predicate as the weapon manager, copied from its read-only getters.
 * -1 means unavailable; a missing/unknown module must not invent a MOVING label. */
static int pm_moving(const u8 *unit)
{
    const u8 *m = pm_sim_module(unit, 0xA8);
    if (!readable(m, 4)) return -1;
    const u32 *vt = *(const u32 *const *)m;
    if (!readable(vt, 0x70)) return -1;
    u32 get = vt[0x6C / 4];
    if (get == 0x005124C0) return 0;
    if (get == 0x00B17240 && readable(m, 0x125)) return (m[0x124] & 4) != 0;
    if (get == 0x00B17250 && readable(m, 0x174)) return *(const u32 *)(m + 0x170) == 7;
    if ((get == 0x00CE1E60 || get == 0x00CE1E40) && readable(m, 0x168)) {
        u32 st = *(const u32 *)(m + (get == 0x00CE1E60 ? 0x160 : 0x164));
        return get == 0x00CE1E60 ? st != 2 && st != 3 && st != 10 && st != 17 : st != 11 && st != 9;
    }
    return -1;
}

static int pm_unit_block(const u8 *unit)
{
    const u8 *m = pm_sim_module(unit, 0x38);
    if (!readable(m, 0x1D2) || *(const u32 *)m != 0x019B5B08) return -1;
    /* 0xC9FD4D compares stun damage to StunDamagesToGetStunned (+0x44), then 0xC9EFF0 sets +0x1C7. */
    if (m[0x1C7]) return PM_BLOCK_STUNNED;
    if (m[0x1C6] || m[0x1D1]) return PM_BLOCK_DISABLED;
    return PM_BLOCK_NONE;
}

/* Sim thread: snapshot weapon manager m (pm_sim_unit, panel_sim.h). */
static void pm_sim_capture(const u8 *m, pm_sim_unit *s)
{
    memset(s, 0, sizeof *s);
    s->moving = s->block = -1;
    const u8 *const *tur = *(const u8 *const *const *)(m + 0x20);
    u32 nt = *(const u32 *)(m + 0x24), used = 0;
    if (nt > 16 || !readable(tur, 4 * nt)) nt = 0;
    if (nt > PM_SIM_T) nt = PM_SIM_T;
    const u8 *unit = 0;
    for (u32 t = 0; t < nt; t++) {
        const u8 *T = tur[t];
        pm_snap_turret(&s->t[t], T);
        if (!s->t[t].ok) continue;
        if (!unit && readable(T, 0xBC)) unit = *(const u8 *const *)(T + 0xB8);
        const u8 *wp = *(const u8 *const *)(T + 0x20);
        u32 nw = *(const u32 *)(T + 0x24);
        if (nw > 16 || !readable(wp, nw * 0x70)) nw = 0;
        if (nw > PM_SIM_W - used) nw = PM_SIM_W - used;
        s->first[t] = (u8)used;
        s->nw[t] = (u8)nw;
        for (u32 w = 0; w < nw; w++) pm_snap_weapon(&s->w[used++], wp + w * 0x70, T);
    }
    s->nt = (u8)nt;
    if (unit) { s->moving = (signed char)pm_moving(unit); s->block = (signed char)pm_unit_block(unit); }
}

#endif
