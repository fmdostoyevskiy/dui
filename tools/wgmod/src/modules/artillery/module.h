/* See module.h. */
#include "artillery.h"

static void install_artillery(void)
{
    if (!g_artillery) { if (!WG_FEATURE_OFF(WF_ARTILLERY)) log_s("dui: artillery markers off in dui.ini\n"); return; }
    if (!images_match(g_ar_guards,sizeof g_ar_guards/sizeof g_ar_guards[0]) || !od_install_frame()) {
        log_s("dui: artillery markers disabled (ammunition/projectile/order layout fingerprint mismatch)\n");
        g_artillery = 0; return;
    }
    log_s("dui: artillery: own and allied stacks' salvo markers on\n");
}

static const wg_module module_artillery = {
    .config = artillery_config, .rows = artillery_rows, .row_count = sizeof artillery_rows/sizeof artillery_rows[0], .on = &g_artillery,
    .install = install_artillery, .needs = WG_NEEDS(WORLD), .uses = WG_NEEDS(CAMERA),
};
