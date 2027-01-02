/* Dostoyevsky UI: HUD tweaks for WarGame3.exe build 131544. Built as dui.dll, loaded by the version.dll proxy
 * (loader.c).
 * This is the single translation unit: headers contain private implementations.
 * This file is the core: it reads the configuration, then walks the modules of modules/list.h and installs each.
 */
#include "lib/runtime.h"
#include "modules/events/event_queue.h"
#include "lib/module.h"
#include "config.h"
#include "lib/patch.h"
#include "lib/fault_guard.h"
#include "lib/game_api.h"
#include "crash_log.h"
#include "system_log.h"
#include "modules/settings_all.h"
#include "modules/modules.h"

static void modules_config(const char *ini)
{
    for (u32 i = 1; i < WF_COUNT; i++) {
        if (g_modules[i]->config) g_modules[i]->config(ini);
        st_add(g_modules[i]->rows,g_modules[i]->row_count);
    }
    st_remember();
}

/* Switches a module off, and the ones that need it: for the guards (fault_guard.h), dui.fault and a failed install.
 * Before the installers that is a plain "off"; after them the hooks read the switches on every call and forward to
 * the game. */
static void feature_disable(u32 feature)
{
    if (feature == WF_NONE || feature >= WF_COUNT) return;
    if (g_modules[feature]->disable) g_modules[feature]->disable();
    for (u32 i = feature+1; i < WF_COUNT; i++) if (g_modules[i]->needs & 1u << feature) feature_disable(i);
}

/* The release tag, from build.sh. */
#ifndef WG_VERSION
#define WG_VERSION "dev"
#endif

/* One patch transaction per module: all of it goes in, or none and the module is off. */
static void install_game_features(void)
{
    for (u32 i = 1; i < WF_COUNT; i++) {
        const wg_module *m = g_modules[i];
        if (!m->install) continue;
        patch_begin(g_feature_name[i]);
        m->install();
        int ok = patch_commit();
        if (!ok) feature_disable(i);
        if (m->installed) m->installed(ok);
    }
}

BOOL WINAPI DllMain(HANDLE self, u32 reason, void *reserved)
{
    (void)reserved;
    if (reason == 1 /*DLL_PROCESS_ATTACH*/) {
        DisableThreadLibraryCalls(self);
        log_open(self);
        load_config(self);
        install_fault_log(self);
        log_hex("dui: Dostoyevsky UI " WG_VERSION ", build ",g_fault_self_stamp);
        log_system();
        if (!validate_game_image()) {
            log_s("dui: unsupported executable image; no game hooks\n");
            return 1;
        }
        guard_register_lock(&g_events_lock);
        guard_register_lock(&g_los_overlay_render_busy);
        marker_apply(g_fault_self_stamp);
        install_game_features();
    }
    return 1;
}
