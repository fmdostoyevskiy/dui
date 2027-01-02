/* See module.h. */
#include "../../events.h"

static void events_disable(void) { g_events_enabled = 0; g_events_active = 0; }

static const wg_module module_events = {
    .config = events_config, .rows = events_rows, .row_count = sizeof events_rows/sizeof events_rows[0],
    /* installed by install_rail, which draws the log */
    .disable = events_disable, .needs = WG_NEEDS(RAIL),
};
