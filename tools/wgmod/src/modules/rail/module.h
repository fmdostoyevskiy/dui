/* See module.h. */
#include "../../rail.h"

/* The weapon/supply cells take their clicks from the root input hook. Without it they would be dead and let the click
 * through to the battlefield: hand the panel's input back to the game's own buttons. */
static void rail_installed(int ok)
{
    if (!ok) g_rh_input_ok = 0;
    if (!g_wb_actions_enabled || g_rh_input_ok) return;
    g_wb_actions_enabled = 0;
    log_s("dui: panel clicks disabled (no root input hook)\n");
}

static void rail_disable(void) { g_rail_redraw = 0; }

static const wg_module module_rail = {
    .config = rail_config, .rows = rail_rows, .row_count = sizeof rail_rows/sizeof rail_rows[0],
    .install = install_rail, .installed = rail_installed,
    .disable = rail_disable,
};
