/* Host routing regression with mocked engine calls. Native ABI/addresses are checked by check-panel.py. */
#define main panel_render_main
#define wb_relocate panel_no_game_relocate
#define install_panel_input panel_no_game_install_input
#include "panel.c"
#undef main
#undef wb_relocate
#undef install_panel_input
#undef W

#define WB_TEST
#define PM_SEL_COUNT 0xEC
#define PM_WCOMPS 0x124
#define PM_NWCOMPS 0x128
#define PANEL_VTABLE 0x01A01210
#include "patch-stub.h"
static int enabled, locked, pressed, toggles, layouts, after_input, deferred, fallback;
static void WbEnable(void *button, int on)
{
    u8 *b = button;
    enabled = on; b[0xA9] = (u8)on;
    if (on) b[0x26] |= 2;
    else b[0x26] &= (u8)~2;
}
static void WbEnemyLock(void *button, int on) { (void)button; locked = on; }
static void WbLayout(void *widget)
{
    u8 *w = widget;
    float vanilla[4] = {0, 0, 10, 10};
    memcpy(w + 0x14, vanilla, 16); memcpy(w + 0x98, vanilla, 16);
    w[0x26] |= 8; layouts++;
}
static void WbAfterInput(void *w) { (void)w; after_input++; }
static void WbFlushDeferred(void *w) { (void)w; deferred++; }
static void WbChildrenInput(void *w, void *in, u8 *event) { (void)w; (void)in; (void)event; fallback++; }
static int actions, action_active;
static u8 *action_component;
static void WbSetChecked(void *b, int checked) { ((u8 *)b)[0xF8] = (u8)checked; }
static void WbToggleAction(void *listener, void *button, int active)
{
    (void)button;
    action_component = (u8 *)listener - 0xB0;
    (*(u32 *)(action_component + 0x108))++;
    actions++; action_active = active;
}
static int g_hud_root_ok = 1;
enum { WH_HUD_INPUT, WH_PANEL_GONE, HUD_INPUT_PANEL };
static void handler_add(u32 list, u32 feature, int place, void *call) { (void)list; (void)feature; (void)place; (void)call; }
#include "modules/panel/panel_buttons.h"

#define CHECK(x) do { if (!(x)) { printf("FAIL panel input line %d: %s\n", __LINE__, #x); fails++; } } while (0)
static void button_input(void *button, void *in, u8 *event)
{
    (void)in;
    u8 *b = button;
    float *r = (float *)(b + WB_HIT);
    int hit = pl_in(r, *(float *)(event + 0x20), *(float *)(event + 0x24));
    int blocked = !enabled || locked || event[0x2C] || event[0x33];
    int phase = *(int *)(event + 0x38);
    if (phase == 1) pressed = hit && !blocked;
    if (phase == 2) {
        if (pressed && hit && !blocked) { b[0xF8] ^= 1; toggles++; }
        pressed = 0;
    }
    if (hit && !blocked) event[0x33] = 1;
}

static void input(u8 *panel, int phase, float x, float y, int blocked)
{
    u8 event[0x50] = {0};
    *(float *)(event + 0x20) = x; *(float *)(event + 0x24) = y;
    *(int *)(event + 0x38) = phase; event[0x2C] = (u8)blocked;
    hk_panel_input(panel, 0, event);
    if (!blocked && pl_in(g_pl_hits.frame, x, y)) CHECK(event[0x33]);
}

#ifndef PANEL_DISCOVERY_TEST
int main(void)
{
    static u8 component[0x130], button[0x400], panel[0x200];
    static void *vtable[17];
    component[0xFE] = component[0x104] = component[0x105] = 1;
    *(u32 *)button = WB_VT_TOGGLE;
    CHECK(wb_refresh_toggle(component, button, 0)); CHECK(enabled && !locked);
    component[0x104] = component[0x105] = 0;   /* select an enemy */
    CHECK(!wb_refresh_toggle(component, button, 0)); CHECK(!enabled && locked);
    component[0x104] = component[0x105] = 1;   /* select own unit again: Draw is still skipped */
    CHECK(wb_refresh_toggle(component, button, 0)); CHECK(enabled && !locked);
    CHECK(!wb_refresh_toggle(component, button, 1)); CHECK(!enabled);
    CHECK(wb_refresh_toggle(component, button, 0));

    vtable[3] = button_input;
    *(void ***)button = vtable;
    panel[P_SHOWN] = 1; panel[P_FLAGS] = 8;
    g_wb_panel = panel; g_wb_tick = input_tick;
    g_wb_nspot = 1; g_wb_spot[0].w = button; g_wb_spot[0].vt = *(u32 *)button;
    float scaled[4] = {225, 190, 472, 219};
    memcpy(g_wb_spot[0].r, scaled, 16);
    pl_set(g_pl_hits.frame, 225, 190, 975, 300); g_pl_hits.shown = 1;
    input(panel, 1, 300, 200, 0);
    button[0x26] &= (u8)~8;   /* a native list became dirty between press and release */
    input(panel, 2, 300, 200, 0);
    CHECK(toggles == 1 && button[0xF8] == 1 && layouts == 2);
    CHECK(!memcmp(button + WB_RECT, scaled, 16) && !memcmp(button + WB_HIT, scaled, 16));
    input(panel, 1, 300, 200, 0); input(panel, 2, 300, 200, 0);
    CHECK(toggles == 2 && button[0xF8] == 0);  /* both off and on */
    input(panel, 1, 5, 5, 0); input(panel, 2, 5, 5, 0);
    CHECK(toggles == 2);                      /* obsolete vanilla location */
    input(panel, 1, 300, 200, 0); input(panel, 2, 500, 200, 0);
    CHECK(toggles == 2);                      /* release outside the button */
    input(panel, 1, 300, 200, 1); input(panel, 2, 300, 200, 1);
    CHECK(toggles == 2);                      /* a modal owns input */
    CHECK(after_input == 10 && deferred == 10 && fallback == 0);
    g_pl_hits.shown = 0;
    input(panel, 0, 5, 5, 0); CHECK(fallback == 1);
    /* A fire-detail block stands above the frame: it takes the click, the space beside it does not. */
    g_pl_hits.shown = 1; g_wb_nspot = 0;
    g_pl_hits.detail_shown[1] = 1; pl_set(g_pl_hits.detail[1], 475, 105, 722, 190);
    for (int k = 0; k < 3; k++) {
        static const float at[3][2] = {{600, 150}, {300, 150}, {600, 100}};
        u8 event[0x50] = {0};
        *(float *)(event + 0x20) = at[k][0]; *(float *)(event + 0x24) = at[k][1]; *(int *)(event + 0x38) = 1;
        hk_panel_input(panel, 0, event);
        CHECK(event[0x33] == (k == 0));
    }
    puts(fails ? "panel input: FAIL" : "panel input: ownership refresh, scaled routing, off/on, blocked clicks and fire-detail blocks pass");
    return fails ? 1 : 0;
}
#endif
