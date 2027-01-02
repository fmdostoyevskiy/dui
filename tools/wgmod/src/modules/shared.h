/* Hooks that several modules share; they have no settings of their own. See module.h. */
#include "modules/panel/panel_lifecycle.h"
#include "damage_tick.h"
#include "lib/hud_root.h"
#include "lib/camera_follow.h"
#include "lib/battlefield.h"
#include "lib/unit_labels.h"

static void panel_dtor_disable(void) { g_panel_dtor_ok = 0; }
static const wg_module module_panel_dtor = {.install = install_panel_dtor, .disable = panel_dtor_disable};

static const wg_module module_damage_tick = {.install = install_damage_tick};

static void hud_root_disable(void) { g_hud_root_ok = 0; }
static const wg_module module_hud_root = {.install = install_hud_root, .disable = hud_root_disable, .service = 1};

/* Off: lines and captions are no longer pulled toward the eye. */
static void camera_disable(void) { g_view_camera_ok = 0; }
static const wg_module module_camera = {.install = install_camera, .disable = camera_disable, .needs = WG_NEEDS(HUD), .service = 1};

static void battlefield_disable(void) { g_battlefield_ok = 0; }
static const wg_module module_battlefield = {.install = install_battlefield, .disable = battlefield_disable, .service = 1};

static void unit_labels_disable(void) { g_unit_labels_ok = 0; }
static const wg_module module_unit_labels = {.install = install_unit_labels, .disable = unit_labels_disable, .service = 1};
