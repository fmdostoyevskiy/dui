/* Shared panel teardown for prediction and click bindings. Requires game_api.h, patch.h and panel.h. */
#ifndef WGMOD_PANEL_LIFECYCLE_H
#define WGMOD_PANEL_LIFECYCLE_H

static u8 *g_panel; /* current weapon-prediction target; cleared before native panel cleanup */

/* All three deleting-destructor vtables (primary, +68 and +B8) call this
 * non-deleting destructor body. Hook the body so every path forgets the weapon
 * prediction target and click bindings BEFORE native cleanup frees children.
 * Keep the deleting wrappers intact: they own flags, pointer adjustment and free. */
static int g_panel_dtor_ok;
static fn_void orig_panel_destroy;
static void THISCALL hk_panel_destroy(void *panel)
{
    if (panel == g_panel) g_panel = 0;
    if (panel == g_wb_panel) wb_controls_clear();
    orig_panel_destroy(panel);
}

static void install_panel_dtor(void)
{
    static const u8 c_dtor[8] = {0x56, 0x8B, 0xF1, 0xE8, 0x48, 0xF4, 0xFF, 0xFF}; /* calls body */
    static const u8 c_body[10] = {0x55, 0x8B, 0xEC, 0x6A, 0xFF, 0x68, 0x30, 0x3C, 0x81, 0x01};
    static const u8 c_vt0[4] = {0x50, 0x6C, 0x1D, 0x01};            /* panel vtable[0] = 0x11D6C50 */
    if (!g_panel_redraw && !g_weapon_icons) return;
    g_panel_dtor_ok = 0;
    if (!bytes_match(0x11D6C50, c_dtor, sizeof c_dtor) ||
        !bytes_match(0x11D60A0, c_body, sizeof c_body) || !bytes_match(PANEL_VTABLE, c_vt0, 4)) {
        log_s("dui: panel destructor hook disabled (expected WarGame3.exe build 131544)\n");
        return;
    }
    hook(0x11D60A0,c_body,5,(void *)hk_panel_destroy,&orig_panel_destroy);
    g_panel_dtor_ok = orig_panel_destroy != 0;
}

#endif
