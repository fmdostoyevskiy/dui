/* The event log: what happened in the battle, as a page of the rail, with its own sounds in place of the game's. */
#include "lib/base.h"
#include "config.h"
#include "events.h"

static void events_disable(void) { g_events_active = 0; }

static const wg_module module_events = {
    .library = WG_LIBRARY, .config = events_config, WG_ROWS(events_rows), .on = &g_events_enabled, .guards = {WG_GUARDS(g_events_guards)},
    .install = install_events, .disable = events_disable, .needs = WG_NEEDS(RAIL),   /* the rail shows the log */
};
