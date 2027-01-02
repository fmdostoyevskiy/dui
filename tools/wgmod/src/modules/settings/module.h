/* See module.h. */
#include "settings.h"

static const wg_module module_settings = {
    .config = settings_config, .rows = settings_rows, .row_count = sizeof settings_rows/sizeof settings_rows[0],
    .install = install_settings, .disable = st_close, .needs = WG_NEEDS(DRAW),
};
