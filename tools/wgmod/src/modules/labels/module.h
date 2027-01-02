/* The labels over the units: tiles, the lock-on tile, the crit line, the morale ring and the stun stripes. */
#include "lib/base.h"
#include "config.h"
#include "labels.h"

static const wg_module module_labels = {
    .library = WG_LIBRARY, .config = labels_config, WG_ROWS(labels_rows), .on = &g_label_redesign, .guards = {WG_GUARDS(g_labels_guards)},
    .install = install_labels, .needs = WG_NEEDS(DRAW), .uses = WG_NEEDS(UNIT_LABELS) | WG_NEEDS(DAMAGE_TICK),
};
