/* The mod's page in the game's options menu. Without a switch: it is where the others are. */
#include "lib/base.h"
#include "config.h"
#include "settings.h"

static const wg_module module_settings = {
    .library = WG_LIBRARY, .config = settings_config, WG_ROWS(settings_rows), .guards = {WG_GUARDS(g_settings_guards)},
    .install = install_settings, .disable = st_close, .needs = WG_NEEDS(DRAW),
};
