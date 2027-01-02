/* See module.h. */
#include "../../minimap.h"

static void minimap_disable(void) { g_minimap_compass = 0; }

static const wg_module module_minimap = {
    .config = minimap_config, .rows = minimap_rows, .row_count = sizeof minimap_rows/sizeof minimap_rows[0],
    .install = install_minimap,
    .disable = minimap_disable,
};
