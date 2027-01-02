/* See module.h. */
#include "../../artillery.h"

static void artillery_disable(void) { g_artillery = 0; }

static const wg_module module_artillery = {
    .config = artillery_config, .rows = artillery_rows, .row_count = sizeof artillery_rows/sizeof artillery_rows[0],
    /* installed by install_orders */
    .disable = artillery_disable, .needs = WG_NEEDS(LOS),
};
