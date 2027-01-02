/* Hooks that several modules share; they have no settings of their own. See module.h. */
#include "modules/panel/panel_lifecycle.h"
#include "damage_tick.h"

static void panel_dtor_disable(void) { g_panel_dtor_ok = 0; }
static const wg_module module_panel_dtor = {.install = install_panel_dtor, .disable = panel_dtor_disable};

static const wg_module module_damage_tick = {.install = install_damage_tick};

/* Off: lines and captions are no longer pulled toward the eye. Found by install_orders. */
static void camera_disable(void) { g_view_camera_ok = 0; }
static const wg_module module_camera = {.disable = camera_disable};
