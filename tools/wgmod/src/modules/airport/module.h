/* See module.h. */
#include "../../airport.h"

static void airport_disable(void) { g_countdown = 0; }

static const wg_module module_airport = {
    .config = airport_config, .rows = airport_rows, .row_count = sizeof airport_rows/sizeof airport_rows[0],
    .install = install_airport,
    .disable = airport_disable,
};
