/* Discovery through root input, with the game's 32-bit fields (the older mock injected an already-found button). */
#define PANEL_DISCOVERY_TEST
#include "panel-input.c"
#include <sys/mman.h>

static void widget(u8 *w, u32 vt)
{
    *(u32 *)w = vt;
    w[0x26] = 7;
    *(u8 **)(w + 0x58) = *(u8 **)(w + 0x5C) = w + 0x54;
}
static void child(u8 *parent, u8 *w)
{
    u8 *end = parent + 0x54, *last = *(u8 **)(parent + 0x58), *node = w + 8;
    *(u8 **)(node + 4) = last; *(u8 **)(node + 8) = end;
    *(u8 **)(last + 8) = node; *(u8 **)(end + 4) = node;
}
static void root_input(u8 *panel, int phase, float x, float y, int modal, int consumed)
{
    u8 event[0x50] = {0};
    *(float *)(event + 0x20) = x; *(float *)(event + 0x24) = y;
    *(int *)(event + 0x38) = phase; event[0x2C] = (u8)modal; event[0x33] = (u8)consumed;
    hk_panel_input(panel, 0, event);  /* native root traversal; must leave the weapon cell for our root hook */
    if (!modal && !consumed && wb_control_hit(x, y)) CHECK(!event[0x33]);
    wb_controls_input(0, 0, event);
    if (!modal && wb_control_hit(x, y)) CHECK(event[0x33]);
}
static void click(u8 *panel, float x, float y)
{
    root_input(panel, 1, x, y, 0, 0); root_input(panel, 2, x, y, 0, 0);
}
int main(void)
{
    CHECK(sizeof(void *) == 4);
    void *image = mmap((void *)0x01900000, 0x00800000, PROT_READ | PROT_WRITE,
                      MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (image == MAP_FAILED) { perror("map widget vtables"); return 1; }
    const u32 list_vt = 0x019EA3B0;
    *(u32 *)(PANEL_VTABLE + 40) = *(u32 *)(list_vt + 40) = *(u32 *)(WB_VT_WEAPON + 40) = NW_VT_KIDS;
    *(u32 *)(WB_VT_TOGGLE + 40) = 0x010C4DF0;
    *(void **)(WB_VT_TOGGLE + 12) = button_input;
    static u8 panel[0x200], list[0x100], component[3][0x140], inner[3][0x100], button[3][0x400], game[0x60];
    static u8 *components[3];
    static u32 pairs[3][2] = {{0, 0}, {1, 0}, {2, 0}};
    widget(panel, PANEL_VTABLE); widget(list, list_vt); child(panel, list);
    for (int k = 0; k < 3; k++) {
        widget(component[k], WB_VT_WEAPON); widget(inner[k], list_vt); widget(button[k], WB_VT_TOGGLE);
        child(list, component[k]); child(component[k], inner[k]); child(inner[k], button[k]);
        components[k] = component[k];
        *(u8 **)(component[k] + 0xD0) = button[k];
        *(u32 **)(component[k] + 0xF4) = pairs[k]; *(u32 *)(component[k] + 0xF8) = 1;
        component[k][0xFE] = component[k][0x104] = component[k][0x105] = 1;
        /* Native stock order differs from the drawn column order. */
        g_pm.wcol[k][0] = (u8)(3 - k);
        g_pl_hits.col_shown[k] = 1;
        wd_set(g_pl_hits.col[k], 225 + 250*k, 190, 472 + 250*k, 219);
    }
    *(u8 ***)(panel + PM_WCOMPS) = components; *(u32 *)(panel + PM_NWCOMPS) = 3;
    *(u8 **)0x0201AC70 = game;
    panel[P_SHOWN] = 1; g_pm.n = 1; g_pm.id[0] = 42;
    g_pl_hits.shown = g_wb_actions_enabled = 1;
    wd_set(g_pl_hits.frame, 225, 190, 975, 300);
    wb_relocate(panel);
    CHECK(g_wb_ncontrol == 3 && g_pl_click.col[0] && g_pl_click.col[1] && g_pl_click.col[2]);
    CHECK(g_wb_nspot == 0); /* no native weapon input to fire twice */
    click(panel, 300, 200);
    CHECK(actions == 1 && action_component == component[2] && !action_active && button[2][0xF8] == 1);
    click(panel, 300, 200);
    CHECK(actions == 2 && action_active && !button[2][0xF8] && *(u32 *)(component[2] + 0x108) == 2);
    click(panel, 550, 200); CHECK(actions == 3 && action_component == component[1]);
    click(panel, 800, 200); CHECK(actions == 4 && action_component == component[0]);
    CHECK(toggles == 0);

    /* A hidden native ancestor must not remove a visible custom control or its hover highlight. */
    list[0x26] &= (u8)~1;
    wb_relocate(panel);
    CHECK(!wb_shown(button[2]) && g_pl_click.col[0] && g_wb_ncontrol == 3);
    click(panel, 300, 200); CHECK(actions == 5);
    /* Nor does a cosmetic container that the old tree walker cannot descend into. */
    *(u32 *)(list_vt + 40) = 0x0118D9C0;
    wb_relocate(panel); CHECK(g_wb_n == 2 && g_wb_ncontrol == 3 && g_pl_click.col[0]);
    click(panel, 300, 200); CHECK(actions == 6);

    root_input(panel, 1, 300, 200, 0, 0); root_input(panel, 2, 550, 200, 0, 0); CHECK(actions == 6);
    root_input(panel, 1, 300, 200, 1, 0); root_input(panel, 2, 300, 200, 0, 0); CHECK(actions == 6);
    root_input(panel, 1, 300, 200, 0, 0); root_input(panel, 2, 300, 200, 0, 1); CHECK(actions == 6);
    root_input(panel, 1, 300, 200, 0, 0); g_pm.id[0] = 43;
    root_input(panel, 2, 300, 200, 0, 0); CHECK(actions == 6);
    root_input(panel, 1, 300, 200, 0, 0); *(u32 *)(component[2] + 0x100) = 99;
    root_input(panel, 2, 300, 200, 0, 0); CHECK(actions == 6); /* native selection updated before redraw */
    component[2][0x104] = 0; wb_relocate(panel); CHECK(!g_pl_click.col[0]);
    click(panel, 300, 200); CHECK(actions == 6); /* ally/enemy */
    component[2][0x104] = 1; wb_relocate(panel); click(panel, 300, 200); CHECK(actions == 7);
    *(u32 *)(game + 0x58) = 1; wb_relocate(panel); CHECK(!g_pl_click.col[0]);
    click(panel, 300, 200); CHECK(actions == 7);
    *(u32 *)(game + 0x58) = 0;
    g_pl_hits.shown = 0; wb_controls_input(0, 0, (u8[0x50]){0}); CHECK(!g_wb_pressed.button);
    g_pl_hits.shown = 1; wb_relocate(panel);
    input_tick += 251; wb_controls_input(0, 0, (u8[0x50]){0}); CHECK(!g_wb_pressed.button && actions == 7);
    wb_relocate(panel);

    g_pl_hits.sup_shown = 1;
    for (int k = 0; k < 3; k++) { component[k][0xE8] = 1; memcpy(g_pl_hits.sup[k], g_pl_hits.col[k], 16); }
    wb_relocate(panel); CHECK(g_wb_ncontrol == 3 && g_pl_click.sup[0]);
    click(panel, 300, 200); CHECK(actions == 8 && action_component == component[0]);
    click(panel, 550, 200); CHECK(actions == 9 && action_component == component[1]);
    click(panel, 800, 200); CHECK(actions == 10 && action_component == component[2]);
    root_input(panel, 1, 300, 200, 0, 0);
    wb_controls_clear(); CHECK(!g_wb_panel && !g_wb_ncontrol && !g_wb_pressed.button);
    puts(fails ? "panel controls: FAIL" : "panel controls: discovery, hidden tree, shuffled columns, off/on, pending orders, cancellation, ownership and supply pass");
    return fails ? 1 : 0;
}
