/* Line of sight: what a unit, a stack or the cursor sees, with its optics, stealth, weapon and supply rings. */
#include "lib/base.h"
#include "config.h"
#include "los.h"

static const wg_module module_los = {
    .library = WG_LIBRARY, .config = los_config, WG_ROWS(los_rows), .on = &g_los_overlay, .guards = {WG_GUARDS(g_los_guards), WG_GUARDS(g_keys_guards)},
    .install = install_los, .needs = WG_NEEDS(WORLD), .uses = WG_NEEDS(HUD) | WG_NEEDS(CAMERA),
};
