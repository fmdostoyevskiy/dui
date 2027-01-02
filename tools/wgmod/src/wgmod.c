/* Dostoyevsky UI: HUD tweaks for WarGame3.exe build 131544. Built as dui.dll, loaded by the version.dll proxy
 * (loader.c).
 * This is the single translation unit: headers contain private implementations.
 * Keep shared infrastructure before features; the installation order below also
 * preserves patch transactions and feature lifecycle dependencies.
 */
#include "runtime.h"
#include "event_queue.h"
static void events_config(const char *path);
#include "config.h"
#include "patch.h"
#include "fault_guard.h"
#include "game_api.h"
#include "crash_log.h"
#include "system_log.h"

#include "income.h"
#include "airport.h"
#include "los.h"
#include "panel.h"
#include "panel_lifecycle.h"
#include "weapon_icons.h"
#include "events.h"
#include "rail.h"
#include "minimap.h"
#include "damage_tick.h"
#include "labels.h"
#include "selection.h"
#include "zone_names.h"
#include "settings.h"

/* The settings that stop a feature's hooks acting, for the guards (fault_guard.h) and dui.fault. Before the
 * installers that is a plain "off"; after them the hooks read these flags on every call and forward to the game. */
static void feature_disable(u32 feature)
{
    switch (feature) {
    case WF_LABELS: g_label_redesign = 0; break;
    case WF_LOS: g_los_overlay = 0; g_orders = 0; g_artillery = 0; break;   /* orders and artillery ride on the LoS hooks */
    case WF_ORDERS: g_orders = 0; break;
    case WF_ARTILLERY: g_artillery = 0; break;
    case WF_PANEL: g_panel_redraw = 0; break;
    case WF_RAIL: g_rail_redraw = 0; g_events_active = 0; break;           /* the event log is drawn by the rail */
    case WF_EVENTS: g_events_enabled = 0; g_events_active = 0; break;
    case WF_MINIMAP: g_minimap_compass = 0; break;
    case WF_CAMERA: g_view_camera_ok = 0; break;       /* lines and captions are no longer pulled toward the eye */
    case WF_AIRPORT: g_countdown = 0; break;
    case WF_WEAPON_ICONS: g_weapon_icons = 0; break;
    case WF_SELECTION: g_selection = 0; break;         /* the left block draws and clicks as the game made it */
    default: break;
    }
}

/* The release tag, from build.sh. */
#ifndef WG_VERSION
#define WG_VERSION "dev"
#endif

static void install_game_features(void)
{
    patch_begin("decimal points/income"); install_income(); patch_commit();
    patch_begin("airport"); install_airport();
    if (!patch_commit()) g_countdown = 0;
    patch_begin("panel destructor"); install_panel_dtor();
    if (!patch_commit()) g_panel_dtor_ok = 0;
    patch_begin("weapon icons"); install_weapon_icons();
    if (!patch_commit()) g_weapon_icons = 0;
    patch_begin("LOS"); install_los();
    if (!patch_commit()) g_los_overlay = 0;
    patch_begin("damage tick"); install_damage_tick();
    if (!patch_commit()) orig_damage_tick = 0;
    patch_begin("panel"); install_panel_redraw();
    if (!patch_commit()) { g_panel_redraw = 0; g_wb_actions_enabled = 0; }
    if (g_wb_actions_enabled && !g_panel_dtor_ok) {
        g_wb_actions_enabled = 0;   /* click bindings could outlive the panel */
        log_s("dui: panel clicks disabled (no panel destructor hook)\n");
    }
    patch_begin("minimap"); install_minimap(); patch_commit();
    patch_begin("objective names"); install_zone_names(); patch_commit();
    patch_begin("rail/events"); install_rail();
    if (!patch_commit()) { g_rail_redraw = 0; g_events_active = 0; g_rh_input_ok = 0; }
    if (g_wb_actions_enabled && !g_rh_input_ok) {
        /* The weapon/supply cells take their clicks from the root input hook. Without it they would be dead and
         * let the click through to the battlefield: hand the panel's input back to the game's own buttons. */
        g_wb_actions_enabled = 0;
        log_s("dui: panel clicks disabled (no root input hook)\n");
    }
    patch_begin("labels"); install_labels();
    if (!patch_commit()) { g_label_redesign = 0; orig_wpn_unit = 0; orig_wpn_label = 0; }
    patch_begin("selection"); install_selection();
    if (!patch_commit()) g_selection = 0;
    patch_begin("options page"); install_settings(); patch_commit();
}

BOOL WINAPI DllMain(HANDLE self, u32 reason, void *reserved)
{
    (void)reserved;
    if (reason == 1 /*DLL_PROCESS_ATTACH*/) {
        DisableThreadLibraryCalls(self);
        log_open(self);
        load_config(self);
        st_remember(g_panel_font,g_zone_names);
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
