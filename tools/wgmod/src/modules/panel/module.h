/* See module.h. */
#include "../../panel.h"
#include "../../panel_lifecycle.h"

/* Click bindings could outlive the panel without its destructor hook. */
static void panel_installed(int ok)
{
    if (!ok) g_wb_actions_enabled = 0;
    if (!g_wb_actions_enabled || g_panel_dtor_ok) return;
    g_wb_actions_enabled = 0;
    log_s("dui: panel clicks disabled (no panel destructor hook)\n");
}

static void panel_disable(void) { g_panel_redraw = 0; }

static const wg_module module_panel = {
    .config = panel_config, .rows = panel_rows, .row_count = sizeof panel_rows/sizeof panel_rows[0],
    .install = install_panel_redraw, .installed = panel_installed,
    .disable = panel_disable,
};
