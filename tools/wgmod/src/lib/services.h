/* The library's services as modules: hooks that several modules share. They have no settings; each is installed when a
 * module that is switched on needs or uses it (module.h). */
#ifndef WGMOD_SERVICES_H
#define WGMOD_SERVICES_H

#include "lib/hud_draw.h"
#include "lib/hud_root.h"
#include "lib/camera_follow.h"
#include "lib/battlefield.h"
#include "lib/ground_marks.h"
#include "lib/unit_labels.h"
#include "lib/unit_panel.h"
#include "lib/damage_tick.h"

static void hud_draw_disable(void) { g_panel_batch = 0; }
static const wg_module module_hud_draw = {.library = WG_LIBRARY, .guards = {WG_GUARDS(g_hud_draw_guards)}, .install = install_hud_draw, .disable = hud_draw_disable, .service = 1};

static void hud_root_disable(void) { g_hud_root_ok = 0; }
static const wg_module module_hud_root = {.library = WG_LIBRARY, .guards = {WG_GUARDS(g_hud_root_guards)}, .install = install_hud_root, .disable = hud_root_disable, .service = 1};

/* Off: lines and captions are no longer pulled toward the eye. */
static void camera_disable(void) { g_view_camera_ok = 0; }
static const wg_module module_camera = {.library = WG_LIBRARY, .install = install_camera, .disable = camera_disable, .needs = WG_NEEDS(HUD), .service = 1};

static void battlefield_disable(void) { g_battlefield_ok = 0; }
static const wg_module module_battlefield = {.library = WG_LIBRARY, .guards = {WG_GUARDS(g_battlefield_guards)}, .install = install_battlefield, .disable = battlefield_disable, .service = 1};

static void ground_marks_disable(void) { g_ground_ok = 0; }
static const wg_module module_ground_marks = {.library = WG_LIBRARY, .guards = {WG_GUARDS(g_unit_orders_guards)}, .install = install_ground_marks, .disable = ground_marks_disable,
    .needs = WG_NEEDS(WORLD), .uses = WG_NEEDS(CAMERA), .service = 1};

static void unit_labels_disable(void) { g_unit_labels_ok = 0; }
static const wg_module module_unit_labels = {.library = WG_LIBRARY, .guards = {WG_GUARDS(g_unit_labels_guards)}, .install = install_unit_labels, .disable = unit_labels_disable, .service = 1};

static void unit_panel_disable(void) { g_panel_dtor_ok = 0; }
static const wg_module module_unit_panel = {.library = WG_LIBRARY, .guards = {WG_GUARDS(g_unit_panel_guards)}, .install = install_unit_panel, .disable = unit_panel_disable, .service = 1};

static void damage_tick_disable(void) { g_damage_tick_ok = 0; }
static const wg_module module_damage_tick = {.library = WG_LIBRARY, .install = install_damage_tick, .disable = damage_tick_disable, .service = 1};

#endif
