/* Artillery markers: where own and allied salvos go, what is in the air and what has landed. */
#include "lib/base.h"
#include "config.h"
#include "artillery.h"

static const wg_module module_artillery = {
    .library = WG_LIBRARY, .config = artillery_config, WG_ROWS(artillery_rows), .on = &g_artillery,
    .guards = {WG_GUARDS(g_ar_guards), WG_GUARDS(g_unit_orders_guards)},
    .install = install_artillery, .needs = WG_NEEDS(GROUND),
};
