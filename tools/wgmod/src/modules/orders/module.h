/* See module.h. */
#include "../../orders.h"

static void orders_disable(void) { g_orders = 0; }

static const wg_module module_orders = {
    .config = orders_config, .rows = orders_rows, .row_count = sizeof orders_rows/sizeof orders_rows[0],
    /* installed by install_los, on its hooks */
    .disable = orders_disable, .needs = WG_NEEDS(LOS),
};
