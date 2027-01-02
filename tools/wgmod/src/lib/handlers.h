/* Who wants to hear of what a shared hook sees. A service (module.h) hooks the game once and calls its list; a module
 * adds itself in its installer. Each handler runs behind the guard of its own module: one that faults, or is switched
 * off, does not keep the others from running. Requires fault_guard.h. */
#ifndef WGMOD_HANDLERS_H
#define WGMOD_HANDLERS_H

enum {
    WH_HUD_DRAW,      /* hud_root.h: hud_draw_fn, before the in-game HUD draws itself */
    WH_HUD_INPUT,     /* hud_root.h: hud_input_fn, after the game's own widgets had the event */
    WH_HUD_GONE,      /* hud_root.h: hud_gone_fn, the match's HUD is gone, or another one has taken its place */
    WH_SCORE,         /* match.h: score_fn, called by the rail */
    WH_WORLD_TICK,    /* battlefield.h: world_tick_fn, on the thread that owns the simulation's objects */
    WH_WORLD_DRAW,    /* battlefield.h: world_draw_fn, on the render thread */
    WH_GROUND_FILL,   /* ground_marks.h: ground_fill_fn, ground_step_fn and ground_over_fn, same thread */
    WH_GROUND_STEP,
    WH_GROUND_OVER,
    WH_LABEL_UNIT,    /* unit_labels.h: label_unit_fn and label_tick_fn, on the thread that owns the simulation's objects */
    WH_LABEL_TICK,
    WH_DAMAGE_TICK,   /* damage_tick.h: damage_tick_fn, same thread */
    WH_PANEL_GONE,    /* unit_panel.h: panel_gone_fn, before the game frees the selected-unit panel */
    WH_LISTS
};
#define WG_HANDLERS 16
typedef struct { u32 feature; int place; void *call; } wg_handler;
static struct { u32 count; wg_handler at[WG_HANDLERS]; } g_handlers[WH_LISTS];

/* feature: whose guard it runs behind, or WF_NONE for one that guards its own steps. A lower place runs earlier; equal
 * ones in the order they were added. */
static void handler_add(u32 list, u32 feature, int place, void *call)
{
    u32 n = g_handlers[list].count, i = n;
    for (u32 k = 0; k < n; k++) if (g_handlers[list].at[k].call == call) return;
    if (n == WG_HANDLERS) { log_s("dui: too many handlers for a shared hook\n"); return; }
    for (; i && g_handlers[list].at[i-1].place > place; i--) g_handlers[list].at[i] = g_handlers[list].at[i-1];
    g_handlers[list].at[i].feature = feature; g_handlers[list].at[i].place = place; g_handlers[list].at[i].call = call;
    g_handlers[list].count = n+1;
}

/* A module that could not be installed hears of nothing. */
static void handlers_drop(u32 feature)
{
    for (u32 l = 0; l < WH_LISTS; l++) {
        u32 n = 0;
        for (u32 i = 0; i < g_handlers[l].count; i++)
            if (g_handlers[l].at[i].feature != feature) g_handlers[l].at[n++] = g_handlers[l].at[i];
        g_handlers[l].count = n;
    }
}

/* HANDLERS_CALL(WH_HUD_DRAW, hud_draw_fn, (root,ctx)); */
#define HANDLERS_CALL(list,type,arguments) \
    for (u32 _h = 0; _h < g_handlers[list].count; _h++) { \
        const wg_handler *_to = &g_handlers[list].at[_h]; \
        if (_to->feature == WF_NONE) ((type)_to->call) arguments; \
        else WG_GUARD(_to->feature) { ((type)_to->call) arguments; } \
    }

#endif
