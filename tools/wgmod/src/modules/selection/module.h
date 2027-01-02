/* See module.h. */
#include "selection.h"

static const wg_module module_selection = {
    .config = selection_config, .rows = selection_rows, .row_count = sizeof selection_rows/sizeof selection_rows[0], .on = &g_selection,
    .install = install_selection, .needs = WG_NEEDS(DRAW), .uses = WG_NEEDS(WORLD) | WG_NEEDS(HUD) | WG_NEEDS(UNIT_LABELS),
};
