/* Seconds until a plane is ready, in place of the refit bar. */
#include "lib/base.h"
#include "config.h"
#include "airport.h"

static const wg_module module_airport = {
    .library = WG_LIBRARY, .config = airport_config, WG_ROWS(airport_rows), .on = &g_countdown,
    .guards = {WG_GUARDS(g_airport_guards)}, .install = install_airport,
};
