/* See module.h. */
#include "airport.h"

static const wg_module module_airport = {
    .config = airport_config, .rows = airport_rows, .row_count = sizeof airport_rows/sizeof airport_rows[0], .on = &g_countdown,
    .install = install_airport,
};
