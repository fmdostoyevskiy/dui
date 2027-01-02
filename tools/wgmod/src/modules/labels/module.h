/* See module.h. */
#include "../../labels.h"

static void labels_disable(void) { g_label_redesign = 0; }

static const wg_module module_labels = {
    .config = labels_config, .rows = labels_rows, .row_count = sizeof labels_rows/sizeof labels_rows[0],
    .install = install_labels,
    .disable = labels_disable,
};
