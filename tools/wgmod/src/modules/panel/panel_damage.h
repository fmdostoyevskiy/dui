/* Selected-unit panel: copied suppression values keyed by the native damage bridge's buffers.
 * The sim hooks run after state recomputation, initial publication and every damage tick (damage_tick.h: a unit
 * that has never been suppressed gets no other call), including for unarmed units.
 * Native snapshots keep their ordinary 0..3 state; the stock panel needs no label hook.
 * Requires game_api.h and patch.h. Installed in the panel's patch transaction only.
 */
#ifndef WGMOD_PANEL_DAMAGE_H
#define WGMOD_PANEL_DAMAGE_H

#include "lib/record_table.h"

#define PM_DAMAGE_SLOTS 4096
#define PM_MaxSuppression ((fn_float)0x00BFEA80)

typedef struct { int supp, max; } pm_damage_data;
RECORD_TABLE(g_pm_damage,pm_damage_data,PM_DAMAGE_SLOTS);

/* Sim thread only. No game pointer is dereferenced by the reader. */
static void pm_damage_capture(const u8 *mod)
{
    const u8 *b = *(const u8 *const *)(mod + 0xC);   /* lint: ok the sim thread owns mod and this component */
    if (!b) return;
    int state = *(const int *)(mod + 0x1B0);
    if (state < 0 || state > 3) return;
    float supp = *(const float *)(mod + 0x190), max = PM_MaxSuppression((void *)mod);
    /* Reject non-finite/out-of-range floats before integer conversion. */
    if (!(supp >= 0)) supp = 0;
    if (supp > 32767) supp = 32767;
    if (!(max >= 1)) max = 1;
    if (max > 8191) max = 8191;
    pm_damage_data d = {(int)supp, (int)(max + 0.5f)};
    if ((float)d.supp < supp) d.supp++; /* only fully recovered units show zero */
    const void *buf[3];
    bridge_buffers(b, buf);
    record_store(&g_pm_damage, b, buf, &d);
}

static fn_void orig_pm_damage_update;
static void THISCALL hk_pm_damage_update(void *mod)
{
    orig_pm_damage_update(mod);
    WG_GUARD(WF_PANEL) { pm_damage_capture(mod); }
}
static fn_void_ptr orig_pm_damage_publish;
static void THISCALL hk_pm_damage_publish(void *mod, void *arg)
{
    orig_pm_damage_publish(mod, arg);
    WG_GUARD(WF_PANEL) { pm_damage_capture(mod); }
}

/* After the damage module's tick (damage_tick.h). */
static void pm_damage_tick(void *mod, void *tick) { (void)tick; pm_damage_capture(mod); }

static const wg_fingerprint g_pm_damage_guards[] = {
    {0xC95E00,0xB6,0xACD068C1u}, /* suppression update and state offsets */
    {0xCA04C0,0x37,0x928E86E3u}, /* initial publish and bridge offset */
    {0xBFEA80,0xE9,0x1208AF4Du}, /* effective max suppression */
    {0xA64240,0x13,0x4EDBDCA6u}, /* bridge buffer layout */
    {0x19B6054,0x28,0xD7FB9AA2u}, /* damage bridge vtable */
};

static int install_panel_damage(void)
{
    static const u8 b_update[5] = {0x51, 0x56, 0x57, 0x8B, 0xF1};
    static const u8 b_publish[5] = {0x56, 0xFF, 0x74, 0x24, 0x08};
    if (!images_match(g_pm_damage_guards,sizeof g_pm_damage_guards/sizeof g_pm_damage_guards[0])) {
        log_s("dui: panel suppression disabled (build/layout fingerprint mismatch)\n");
        return 0;
    }
    hook(0xC95E00, b_update, 5, (void *)hk_pm_damage_update, &orig_pm_damage_update);
    hook(0xCA04C0, b_publish, 5, (void *)hk_pm_damage_publish, &orig_pm_damage_publish);
    return orig_pm_damage_update && orig_pm_damage_publish;
}

#endif
