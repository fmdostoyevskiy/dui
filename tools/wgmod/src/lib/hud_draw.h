/* Service: drawing on the HUD with lib/draw.h and lib/widgets.h, for every module that does. It hooks nothing; it checks
 * that the game still draws a rectangle the way the batch repeats it, and turns its textures on. */
#ifndef WGMOD_HUD_DRAW_H
#define WGMOD_HUD_DRAW_H

#include "lib/draw.h"

static const wg_fingerprint g_hud_draw_guards[] = {
    {0x10DF610,0x5,0xD8E0D5EBu}, /* FillRect's thunk */
    {0x10DF6A0,0x3,0x453350ACu}, /* its clip = [ctx+0x34] */
    {0x117CDD0,0x20,0x9F621330u}, /* a style's scale */
};
static const wg_fingerprint g_hud_batch_guards[] = {
    {0x10D7860,0x500,0x6CD3E98Fu}, /* FillRect: layer, manager, format, material, vertices, transform, commit */
    {0x10E2F90,0x40,0xE45AAE27u}, /* the batch manager */
    {0x10E3370,0x40,0x59C96E6Du}, /* its lookup */
    {0x96DDF0,0x20,0x127275CAu}, /* the context's matrix */
};

static void install_hud_draw(void)
{
    if (!images_match(g_hud_batch_guards,sizeof g_hud_batch_guards/sizeof g_hud_batch_guards[0])) {
        log_s("dui: the batch path does not match this exe, using one FillRect per rectangle\n");
        g_panel_batch = 0;
    }
    install_panel_textures();
}

#endif
