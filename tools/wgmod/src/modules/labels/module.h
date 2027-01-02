/* See module.h. */
#include "labels.h"

static const wg_module module_labels = {
    .config = labels_config, .rows = labels_rows, .row_count = sizeof labels_rows/sizeof labels_rows[0], .on = &g_label_redesign,
    .install = install_labels, .needs = WG_NEEDS(DRAW), .uses = WG_NEEDS(UNIT_LABELS) | WG_NEEDS(DAMAGE_TICK),
};
