/* Objective names from one side's list, whichever side the player is on. */
#include "lib/base.h"
#include "config.h"
#include "zone_names.h"

static const wg_module module_zone_names = {
    .library = WG_LIBRARY, .config = zone_names_config, WG_ROWS(zone_names_rows), .on = &g_zone_names_fixed,
    .guards = {WG_GUARDS(g_zn_guards)}, .install = install_zone_names,
};
