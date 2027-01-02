/* See module.h. */
#include "weapon_icons.h"

static const wg_module module_weapon_icons = {
    .config = weapon_icons_config, .rows = weapon_icons_rows, .row_count = sizeof weapon_icons_rows/sizeof weapon_icons_rows[0], .on = &g_weapon_icons,
    .install = install_weapon_icons, .needs = WG_NEEDS(UNIT_PANEL),
};
