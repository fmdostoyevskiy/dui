/* Every module of modules/list.h: the code, then the table the core walks. */
#include "lib/services.h"
#include "income/module.h"
#include "airport/module.h"
#include "los/module.h"
#include "orders/module.h"
#include "artillery/module.h"
#include "panel/module.h"
#include "weapon_icons/module.h"
#include "events/module.h"
#include "rail/module.h"
#include "minimap/module.h"
#include "labels/module.h"
#include "selection/module.h"
#include "zone_names/module.h"
#include "settings/module.h"

#define WG_MODULE_ENTRY(id,symbol,name) &module_##symbol,
static const wg_module *const g_modules[WF_COUNT] = {0, WG_MODULES(WG_MODULE_ENTRY)};
