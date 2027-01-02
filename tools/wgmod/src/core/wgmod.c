/* Dostoyevsky UI: HUD tweaks for WarGame3.exe build 131544. Built as dui.dll, loaded by the version.dll proxy
 * (loader.c).
 * This is the single translation unit: headers contain private implementations.
 * This file is the core: it reads the configuration, then walks the modules of modules/list.h and installs each.
 */
#include "lib/base.h"
#include "modules/events/event_queue.h"
#include "config.h"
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
    if (g_modules[feature]->on) *g_modules[feature]->on = 0;
    if (g_modules[feature]->disable) g_modules[feature]->disable();
    for (u32 i = feature+1; i < WF_COUNT; i++) if (g_modules[i]->needs & 1u << feature) feature_disable(i);
}

/* Bit per module to install: what is switched on, and the services those need or use, directly or through another
 * service (services come first in the list, so one pass from the end finds them all). */
static u32 modules_wanted(void)
{
    u32 wanted = 0;
    for (u32 i = WF_COUNT; i-- > 1;) {
        const wg_module *m = g_modules[i];
        int on = !WG_FEATURE_OFF(i) && (m->service ? (int)(wanted >> i & 1) : !m->on || *m->on);
        wanted = on ? wanted | 1u << i | m->needs | m->uses : wanted & ~(1u << i);
    }
    return wanted;
}

/* The picture's size, in the log once for each one seen. */
static void screen_size_log(void *root, void *ctx)
{
    (void)root; (void)ctx;
    u32 size[2];
    if (display_size(size)) screen_log(size);
}

/* The release tag, from build.sh. */
#ifndef WG_VERSION
#define WG_VERSION "dev"
#endif

static void module_log(u32 i, const char *what) { log_s("dui: "); log_s(g_feature_name[i]); log_s(what); log_s("\n"); }

/* One patch transaction per module: all of it goes in, or none and the module is off. 1 when it is in and on. */
static int module_install(u32 i)
{
    const wg_module *m = g_modules[i];
    if (WG_FEATURE_OFF(i)) return 0;     /* marker_apply has said why */
    if (m->on && !*m->on) { module_log(i," off in dui.ini"); return 0; }
    if (m->guard_count && !images_match(m->guards,m->guard_count)) {
        module_log(i," disabled: the game's code is not the one it was made for (WarGame3.exe build 131544)");
        feature_disable(i); return 0;
    }
    int ok = 1;
    if (m->install) {
        patch_begin(g_feature_name[i]);
        m->install();
        ok = patch_commit();
    }
    if (!ok) { handlers_drop(i); feature_disable(i); }
    if (m->installed) m->installed(ok);
    ok = ok && (!m->on || *m->on);       /* its installer may have switched it off, and said why */
    if (ok) module_log(i," on");
    return ok;
}

static void install_game_features(void)
{
    QueryPerformanceFrequency(&g_clock_frequency);
    handler_add(WH_HUD_DRAW,WF_HUD,0,(void *)screen_size_log);
    u32 wanted = modules_wanted(), in = 0;
    for (u32 i = 1; i < WF_COUNT; i++) {
        const wg_module *m = g_modules[i];
        int want = wanted >> i & 1;
        u32 missing = m->needs & ~in;
        if (want && missing) {
            log_s("dui: "); log_s(g_feature_name[i]); log_s(" stays off: it needs the ");
            log_s(g_feature_name[__builtin_ctz(missing)]); log_s("\n");
            continue;
        }
        if (m->service && !want) continue;
        if (module_install(i)) in |= 1u << i;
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
        guard_register_lock(&g_gd_overlay_render_busy);
        marker_apply(g_fault_self_stamp);
        install_game_features();
    }
    return 1;
}
