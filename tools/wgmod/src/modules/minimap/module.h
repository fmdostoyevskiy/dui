/* N, E, S and W on the minimap's rim. The smallest module: a template for a new one (ADDONS.md). */
#include "lib/base.h"
#include "config.h"
#include "minimap.h"

static const wg_module module_minimap = {
    .library = WG_LIBRARY_AT(1,0), .config = minimap_config, WG_ROWS(minimap_rows), .on = &g_minimap_compass,
    .guards = {WG_GUARDS(g_mm_guards)}, .install = install_minimap, .needs = WG_NEEDS(DRAW),
};
