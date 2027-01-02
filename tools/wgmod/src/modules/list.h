/* Every module, in the order they are installed: id for the fault guards (WF_<id>), symbol, name in the log and in
 * dui.fault. Handlers of the same hook run in this order. A module stands below the ones it needs, the services
 * (lib/services.h) first.
 * A new module takes a line here and its includes in modules.h and settings_all.h. */
#ifndef WGMOD_MODULE_LIST_H
#define WGMOD_MODULE_LIST_H

#define WG_MODULES(X) \
    X(DRAW,hud_draw,"HUD drawing") \
    X(HUD,hud_root,"HUD root") \
    X(CAMERA,camera,"camera") \
    X(WORLD,battlefield,"battlefield") \
    X(GROUND,ground_marks,"ground marks") \
    X(UNIT_LABELS,unit_labels,"unit labels") \
    X(UNIT_PANEL,unit_panel,"unit panel") \
    X(DAMAGE_TICK,damage_tick,"damage tick") \
    X(INCOME,income,"income") \
    X(AIRPORT,airport,"airport") \
    X(WEAPON_ICONS,weapon_icons,"weapon icons") \
    X(LOS,los,"los") \
    X(ORDERS,orders,"orders") \
    X(ARTILLERY,artillery,"artillery") \
    X(PANEL,panel,"panel") \
    X(MINIMAP,minimap,"minimap") \
    X(ZONE_NAMES,zone_names,"objective names") \
    X(RAIL,rail,"rail") \
    X(EVENTS,events,"events") \
    X(LABELS,labels,"labels") \
    X(SELECTION,selection,"selection") \
    X(SETTINGS,settings,"settings")

#define WG_MODULE_ID(id,symbol,name) WF_##id,
enum { WF_NONE, WG_MODULES(WG_MODULE_ID) WF_COUNT };
_Static_assert(WF_COUNT <= 32, "modules are bits of a u32 (wg_module.needs, dui.fault)");

#endif
