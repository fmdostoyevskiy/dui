/* Weapon icons that answer a weapons-off order at once. */
#include "lib/base.h"
#include "config.h"
#include "weapon_icons.h"

static const wg_module module_weapon_icons = {
    .library = WG_LIBRARY, .config = weapon_icons_config, WG_ROWS(weapon_icons_rows), .on = &g_weapon_icons,
    .guards = {WG_GUARDS(g_weapon_icon_guards)}, .install = install_weapon_icons, .needs = WG_NEEDS(UNIT_PANEL),
};
