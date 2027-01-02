/* See module.h. */
#include "orders.h"

static const wg_module module_orders = {
    .config = orders_config, .rows = orders_rows, .row_count = sizeof orders_rows/sizeof orders_rows[0], .on = &g_orders,
    .install = install_orders, .needs = WG_NEEDS(WORLD), .uses = WG_NEEDS(CAMERA),
};
