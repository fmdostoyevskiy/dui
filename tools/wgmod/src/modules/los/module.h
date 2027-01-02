/* See module.h. */
#include "../../los.h"

static void los_disable(void) { g_los_overlay = 0; }

static const wg_module module_los = {
    .config = los_config, .rows = los_rows, .row_count = sizeof los_rows/sizeof los_rows[0],
    .install = install_los,
    .disable = los_disable,
};
