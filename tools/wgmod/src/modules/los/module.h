/* See module.h. */
#include "los.h"

static const wg_module module_los = {
    .config = los_config, .rows = los_rows, .row_count = sizeof los_rows/sizeof los_rows[0], .on = &g_los_overlay,
    .guards = {WG_GUARDS(g_keys_guards)},
    .install = install_los, .needs = WG_NEEDS(WORLD), .uses = WG_NEEDS(HUD) | WG_NEEDS(CAMERA),
};
