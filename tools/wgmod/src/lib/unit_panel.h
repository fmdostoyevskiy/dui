/* Service: the end of the game's selected-unit panel, for whoever keeps a pointer to it or to its parts (UI thread).
 * Without it nothing may be kept: the panel's memory is used again. Requires game_api.h and patch.h. */
#ifndef WGMOD_UNIT_PANEL_H
#define WGMOD_UNIT_PANEL_H

#include "lib/handlers.h"

typedef void (*panel_gone_fn)(void *panel);

/* All three deleting-destructor vtables (primary, +68 and +B8) call this
 * non-deleting destructor body. Hook the body so every path forgets the panel
 * BEFORE native cleanup frees children.
 * Keep the deleting wrappers intact: they own flags, pointer adjustment and free. */
static int g_panel_dtor_ok;
static fn_void orig_panel_destroy;
static void THISCALL hk_panel_destroy(void *panel)
{
    HANDLERS_CALL(WH_PANEL_GONE,panel_gone_fn,(panel));
    orig_panel_destroy(panel);
}

static const wg_fingerprint g_unit_panel_guards[] = {
    {0x11D6C50,0x8,0xF9334E19u}, /* the deleting destructor calls the body */
    {0x11D60A0,0xA,0xB14F365Au}, /* the body */
    {0x1A01210,0x4,0xC9C8ED77u}, /* vtable[0] = 0x11D6C50 */
};

static void install_unit_panel(void)
{
    static const u8 b_body[5] = {0x55, 0x8B, 0xEC, 0x6A, 0xFF};    /* push ebp; mov ebp,esp; push -1 */
    g_panel_dtor_ok = hook(0x11D60A0,b_body,5,(void *)hk_panel_destroy,&orig_panel_destroy);
}

#endif
