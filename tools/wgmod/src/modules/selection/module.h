/* The selection panel on the left: unit, control group and airport tabs. */
#include "lib/base.h"
#include "config.h"
#include "selection.h"

static const wg_module module_selection = {
    .library = WG_LIBRARY, .config = selection_config, WG_ROWS(selection_rows), .on = &g_selection,
    .guards = {WG_GUARDS(g_selection_guards), WG_GUARDS(g_keys_guards), WG_GUARDS(g_unit_data_guards)},
    .install = install_selection, .needs = WG_NEEDS(DRAW), .uses = WG_NEEDS(WORLD) | WG_NEEDS(HUD) | WG_NEEDS(UNIT_LABELS),
};
