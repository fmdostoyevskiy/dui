/* See module.h. */
#include "artillery.h"

static const wg_module module_artillery = {
    .config = artillery_config, .rows = artillery_rows, .row_count = sizeof artillery_rows/sizeof artillery_rows[0], .on = &g_artillery,
    /* installed by install_orders */ .needs = WG_NEEDS(WORLD), .uses = WG_NEEDS(CAMERA),
};
