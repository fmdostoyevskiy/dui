/* Orders on the ground: own units' current and queued ones, and bought units on their way. */
#include "lib/base.h"
#include "config.h"
#include "orders.h"

static const wg_module module_orders = {
    .library = WG_LIBRARY, .config = orders_config, WG_ROWS(orders_rows), .on = &g_orders,
    .guards = {WG_GUARDS(g_orders_guards), WG_GUARDS(g_unit_orders_guards)},
    .install = install_orders, .needs = WG_NEEDS(GROUND),
};
