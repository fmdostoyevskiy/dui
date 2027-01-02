/* See module.h. */
#include "../../zone_names.h"

static void zone_names_disable(void) { g_zone_names = -1; }

static const wg_module module_zone_names = {
    .config = zone_names_config, .rows = zone_names_rows, .row_count = sizeof zone_names_rows/sizeof zone_names_rows[0],
    .install = install_zone_names,
    .disable = zone_names_disable,
};
