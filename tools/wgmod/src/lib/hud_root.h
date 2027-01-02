/* Service: the in-game HUD's root widget (TUIWargame2InGameMainContainer), alive for the length of a match. Its draw
 * comes before everything the HUD draws, its input after the game's widgets and before the battlefield: a handler takes
 * an event by setting event[0x33] = 1 and event[0x34] = 0. UI thread. */
#ifndef WGMOD_HUD_ROOT_H
#define WGMOD_HUD_ROOT_H

#include "lib/pointers.h"
#include "lib/handlers.h"
#include "lib/ui_input.h"

#define HUD_ROOT_VT 0x01A024D8u
typedef void (THISCALL *ui_draw_fn)(void *widget, void *ctx);
typedef void (THISCALL *ui_input_fn)(void *widget, void *input, u8 *event);
typedef void (*hud_draw_fn)(void *root, void *ctx);
typedef void (*hud_input_fn)(void *root, void *input, u8 *event);
typedef void (*hud_gone_fn)(void);
typedef void *(THISCALL *hud_destroy_fn)(void *root, int flags);
static ui_draw_fn orig_hud_draw = (ui_draw_fn)0x011FA310;
static ui_input_fn orig_hud_input = (ui_input_fn)0x010D4F00;
static hud_destroy_fn orig_hud_destroy = (hud_destroy_fn)0x011EBA30;
static int g_hud_root_ok;
static void *g_hud_root;   /* the last one drawn */
/* Where input handlers stand: what lies on top of the HUD, then the rest, then who only watches what none of them took. */
enum { HUD_INPUT_PANEL = 0, HUD_INPUT_RAIL = 10, HUD_INPUT_LAST = 100 };

static void hud_gone(void *next)
{
    g_hud_root = next;
    HANDLERS_CALL(WH_HUD_GONE,hud_gone_fn,());
}

static void *THISCALL hk_hud_destroy(void *root, int flags)
{
    if (root == g_hud_root) hud_gone(0);
    return orig_hud_destroy(root,flags);
}

static void THISCALL hk_hud_draw(void *root, void *ctx)
{
    if (root != g_hud_root) hud_gone(root);
    HANDLERS_CALL(WH_HUD_DRAW,hud_draw_fn,(root,ctx));
    orig_hud_draw(root,ctx);
}

/* For hover highlights; a modal window blocks them. */
static void hud_mouse(const u8 *event)
{
    if (!readable(event,0x40)) return;
    g_ui_mouse[0] = *(const float *)(event+0x20); g_ui_mouse[1] = *(const float *)(event+0x24);
    g_ui_mouse_ok = !event[0x2C];
}

static void THISCALL hk_hud_input(void *root, void *input, u8 *event)
{
    /* Native modal windows and the message editor have first refusal. */
    g_ui_events++;
    orig_hud_input(root,input,event);
    WG_GUARD(WF_HUD) { hud_mouse(event); }
    HANDLERS_CALL(WH_HUD_INPUT,hud_input_fn,(root,input,event));
}

static const wg_fingerprint g_hud_root_guards[] = {
    {0x1A024D8,0x3C,0xBF54A69Eu}, {0x11FA310,0x1D,0x3F32F24Bu}, {0x10D4F00,0x60,0x4A2E6DA0u}, {0x11EBA30,0x20,0xBD7E4EA6u}
};

static void install_hud_root(void)
{
    g_hud_root_ok = 1;
    hook_slot(HUD_ROOT_VT,0x11EBA30,(void *)hk_hud_destroy,&orig_hud_destroy);
    hook_slot(HUD_ROOT_VT+8,0x11FA310,(void *)hk_hud_draw,&orig_hud_draw);
    hook_slot(HUD_ROOT_VT+12,0x10D4F00,(void *)hk_hud_input,&orig_hud_input);
}

#endif
