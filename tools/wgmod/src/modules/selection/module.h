/* See module.h. */
#include "../../selection.h"

static void selection_disable(void) { g_selection = 0; }

static const wg_module module_selection = {
    .config = selection_config, .rows = selection_rows, .row_count = sizeof selection_rows/sizeof selection_rows[0],
    .install = install_selection,
    .disable = selection_disable,
};
