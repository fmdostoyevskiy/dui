/* See module.h. */
#include "rail.h"

static const wg_module module_rail = {
    .config = rail_config, .rows = rail_rows, .row_count = sizeof rail_rows/sizeof rail_rows[0], .on = &g_rail_redraw,
    .install = install_rail, .needs = WG_NEEDS(HUD),
};
