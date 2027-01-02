/* See module.h. */
#include "../../weapon_icons.h"

static void weapon_icons_disable(void) { g_weapon_icons = 0; }

static const wg_module module_weapon_icons = {
    .config = weapon_icons_config, .rows = weapon_icons_rows, .row_count = sizeof weapon_icons_rows/sizeof weapon_icons_rows[0],
    .install = install_weapon_icons,
    .disable = weapon_icons_disable,
};
