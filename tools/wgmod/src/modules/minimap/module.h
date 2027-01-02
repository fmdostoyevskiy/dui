/* See module.h. */
#include "minimap.h"

static const wg_module module_minimap = {
    .config = minimap_config, .rows = minimap_rows, .row_count = sizeof minimap_rows/sizeof minimap_rows[0], .on = &g_minimap_compass,
    .install = install_minimap,
};
