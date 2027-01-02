/* Immediate UI feedback for weapons-off orders. Requires game_api.h and patch.h. */
#ifndef WGMOD_WEAPON_ICONS_H
#define WGMOD_WEAPON_ICONS_H

/* Instant weapon icons for the weapons-off order                                                    */
/*
 * Both ways of switching weapons off end in 0xCFFA10 SendWeaponsActive(pairs*, off, unit_id*) (cdecl), which
 * queues a TNetworkActionDeactivateWeapon. The lockstep turn delays it about a second either way.
 *
 *  - Weapon button (TToggableWeaponButton B, in a TUIWargame2InGameHUDSelectedCompanyInfoPanelWeaponInfoComponent
 *    W): the click flips B+0xF8 at once (0x118B229), then the listener 0x11DCF00 (W+0xB0) bumps W+0x108 and
 *    sends with off = !B+0xF8. The panel refresh 0x11DEA30 copies the sim state into B+0xF8 only while
 *    W+0x108 == W+0x10C; one mismatch skips one refresh, so the icon holds until the sim catches up.
 *  - Weapons-off order (TUIWargame2InGameHUDRightCubeAction 0x11CE930): one call per selected unit with all its
 *    weapons (call site 0x11CEB15). Nothing on the panel changes until the sim reports back.
 *
 * We point that call site at a wrapper that sends as before, then does what a click would have done to each
 * weapon button of the same unit in the selected-unit panel P (TUIWargame2InGameHUDSelectedCompanyInfoPanel;
 * W list at P+0x124, count P+0x128). P comes from its update 0x11E0040 and is cleared by its destructor
 * (vtable slot 0). Per W: +0xFE and +0x104 set (the listener's own checks), +0xE8 clear (that kind of button
 * sends a different action), +0x100 = unit id, and its weapon pairs (+0xF4 data, +0xF8 count) overlap the
 * sent ones. UI only: the sent action is untouched.
 */

#include "lib/unit_panel.h"

#define PANEL_WLIST    0x124
#define PANEL_WCOUNT   0x128
#define W_BUTTON       0x0D0
#define W_PAIRS        0x0F4
#define W_NPAIRS       0x0F8
#define W_READY        0x0FE
#define W_UNIT         0x100
#define W_TOGGLEABLE   0x104
#define W_OTHER_ACTION 0x0E8
#define W_PENDING      0x108
#define B_ON           0x0F8

typedef struct { u32 cap, unused; u32 *data; u32 count; } pair_vec;   /* (turret, weapon) pairs */
typedef void(__attribute__((cdecl)) *fn_send_weapons)(pair_vec *, int off, u32 *unit_id);
#define SendWeaponsActive ((fn_send_weapons)0x00CFFA10)

static u8 *g_panel; /* the prediction's target; cleared before native panel cleanup */
static void weapon_icons_forget(void *panel) { if (panel == g_panel) g_panel = 0; }

static fn_void orig_panel_update;
static void THISCALL hk_panel_update(void *panel)
{
    g_panel = panel;
    orig_panel_update(panel);
}

static int pairs_overlap(const u32 *a, u32 na, const pair_vec *v)
{
    for (u32 i = 0; i < na; i++)
        for (u32 j = 0; j < v->count; j++)
            if (a[2 * i] == v->data[2 * j] && a[2 * i + 1] == v->data[2 * j + 1]) return 1;
    return 0;
}

static void predict_weapon_icons(const pair_vec *v, int off, u32 unit)
{
    u8 *p = g_panel;
    if (!mapped_ptr(p, PANEL_WCOUNT + 4) || *(u32 *)p != PANEL_VTABLE) return;
    if (!v || v->count > 256 || !mapped_ptr(v->data, v->count * 8)) return;
    u8 **list = *(u8 ***)(p + PANEL_WLIST);
    u32 n = *(u32 *)(p + PANEL_WCOUNT);
    if (n > 64 || !mapped_ptr(list, n * 4)) return;

    for (u32 i = 0; i < n; i++) {
        u8 *w = list[i];
        if (!mapped_ptr(w, W_PENDING + 4) || !w[W_READY] || !w[W_TOGGLEABLE] || w[W_OTHER_ACTION]) continue;
        if (*(u32 *)(w + W_UNIT) != unit) continue;
        u32 *pairs = *(u32 **)(w + W_PAIRS);
        u32 np = *(u32 *)(w + W_NPAIRS);
        if (!np || np > 64 || !mapped_ptr(pairs, np * 8) || !pairs_overlap(pairs, np, v)) continue;
        u8 *b = *(u8 **)(w + W_BUTTON);
        if (!mapped_ptr(b, B_ON + 1)) continue;
        int on = !off;
        if (b[B_ON] == on) continue;            /* already showing it: a click couldn't happen here either */
        ButtonSetOn(b, on);
        (*(u32 *)(w + W_PENDING))++;
    }
}

static void __attribute__((cdecl)) hk_send_all_weapons(pair_vec *v, int off, u32 *unit_id)
{
    SendWeaponsActive(v, off, unit_id);
    if (unit_id) { u32 unit = *unit_id; WG_GUARD(WF_WEAPON_ICONS) { predict_weapon_icons(v, off, unit); } }
}

static void install_weapon_icons(void)
{
    if (!g_weapon_icons) { if (!WG_FEATURE_OFF(WF_WEAPON_ICONS)) log_s("dui: instant weapon icons off in dui.ini\n"); return; }

    static const u8 b_update[5] = {0x55, 0x8B, 0xEC, 0x6A, 0xFF};   /* panel update: push ebp; mov ebp,esp; push -1 */
    static const u8 c_site[13] = {0x50, 0x8D, 0x45, 0xAC, 0x50, 0xE8, 0xF6, 0x0E, 0xB3, 0xFF, 0x83, 0xC4, 0x0C};
    /* The click path we copy (listener this = W+0xB0): checks +0xFE, +0x104, +0xE8, bumps +0x108. */
    static const u8 c_click[30] = {0x56, 0x8B, 0xF1, 0x80, 0x7E, 0x54, 0x00, 0x74, 0x57, 0x80, 0x7E, 0x4E, 0x00,
                                   0x74, 0x51, 0xE8, 0x3C, 0x52, 0x33, 0xFF, 0x8B, 0x56, 0x50, 0x8D, 0x4E, 0x50,
                                   0x3B, 0x10, 0x74, 0x42};
    static const u8 c_click2[7] = {0xFF, 0x46, 0x58, 0x80, 0x7E, 0x38, 0x00};
    static const u8 c_send[7] = {0x8D, 0x46, 0x3C, 0x50, 0xE8, 0xB3, 0x2A};        /* pairs vector W+0xEC */
    /* Refresh: pairs W+0xF4, button W+0xD0, its B+0xF8, pending W+0x108. */
    static const u8 c_ref1[6] = {0x8B, 0xB7, 0xF4, 0x00, 0x00, 0x00};
    static const u8 c_ref2[6] = {0x8B, 0xB7, 0xD0, 0x00, 0x00, 0x00};
    static const u8 c_ref3[13] = {0x80, 0xBE, 0xF8, 0x00, 0x00, 0x00, 0x00, 0x8B, 0x87, 0x08, 0x01, 0x00, 0x00};
    static const u8 c_list[12] = {0x8B, 0x86, 0x24, 0x01, 0x00, 0x00, 0x8B, 0x8E, 0x28, 0x01, 0x00, 0x00};
    static const u8 c_set[13] = {0x8A, 0x44, 0x24, 0x04, 0x88, 0x81, 0xF8, 0x00, 0x00, 0x00, 0xC2, 0x04, 0x00};
    static const u8 c_flip[7] = {0x80, 0xB9, 0x88, 0x00, 0x00, 0x00, 0x00};        /* click flips B+0x70+0x88 */
    static const u8 c_notify[8] = {0x38, 0x86, 0x88, 0x00, 0x00, 0x00, 0x0F, 0x94}; /* listener gets !B+0xF8 */

    if (!g_panel_dtor_ok) { log_s("dui: instant weapon icons disabled (no panel destructor hook)\n"); return; }
    if (!bytes_match(0x11E0040, b_update, 5) || !bytes_match(0x11CEB10, c_site, 13) ||
        !bytes_match(0x11DCF00, c_click, 30) || !bytes_match(0x11DCF1E, c_click2, 7) ||
        !bytes_match(0x11DCF54, c_send, 7) || !bytes_match(0x11DEB19, c_ref1, 6) ||
        !bytes_match(0x11DEB3A, c_ref2, 6) || !bytes_match(0x11DEB44, c_ref3, 13) ||
        !bytes_match(0x11E01AF, c_list, 12) || !bytes_match(0x118C960, c_set, 13) ||
        !bytes_match(0x118B229, c_flip, 7) || !bytes_match(0x11F5136, c_notify, 8)) {
        log_s("dui: instant weapon icons disabled (expected WarGame3.exe build 131544)\n");
        return;
    }
    hook(0x11E0040, b_update, 5, (void *)hk_panel_update, &orig_panel_update);
    if (!orig_panel_update) return;
    handler_add(WH_PANEL_GONE,WF_WEAPON_ICONS,0,(void *)weapon_icons_forget);
    patch_call(0x11CEB15, (void *)hk_send_all_weapons);
    log_s("dui: instant weapon icons enabled\n");
}

#endif
