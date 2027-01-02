/* The redrawn panel of the selected unit, with its weapon and supply cells. */
#include "lib/base.h"
#include "config.h"
#include "panel.h"

/* Click bindings could outlive the panel without its destructor hook. */
static void panel_installed(int ok)
{
    if (!ok) g_wb_actions_enabled = 0;
    if (!g_wb_actions_enabled || g_panel_dtor_ok) return;
    g_wb_actions_enabled = 0;
    log_s("dui: panel clicks disabled (no panel destructor hook)\n");
}

static const wg_module module_panel = {
    .library = WG_LIBRARY, .config = panel_config, WG_ROWS(panel_rows), .on = &g_panel_redraw,
    .guards = {WG_GUARDS(g_panel_draw_guards), WG_GUARDS(g_panel_model_guards), WG_GUARDS(g_pm_damage_guards), WG_GUARDS(g_unit_data_guards)},
    .install = install_panel_redraw, .installed = panel_installed,
    .needs = WG_NEEDS(DRAW), .uses = WG_NEEDS(HUD) | WG_NEEDS(UNIT_PANEL) | WG_NEEDS(DAMAGE_TICK),
};
