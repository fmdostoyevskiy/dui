/* The rail at the right edge: score, clock, speed, markers, the roster, and what other modules add (lib/rail_parts.h). */
#include "lib/base.h"
#include "config.h"
#include "rail.h"

static const wg_module module_rail = {
    .library = WG_LIBRARY, .config = rail_config, WG_ROWS(rail_rows), .on = &g_rail_redraw, .guards = {WG_GUARDS(g_rail_guards)},
    .install = install_rail, .needs = WG_NEEDS(DRAW) | WG_NEEDS(HUD),
};
