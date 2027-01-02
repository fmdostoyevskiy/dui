/* The mouse over the in-game HUD, as its root widget receives it (the hook is in rail.h). */
#ifndef WGMOD_UI_INPUT_H
#define WGMOD_UI_INPUT_H

/* The mouse in UI coordinates, recorded from the in-game root's input (rail.h); ok = 0 when unknown or a modal
 * window has it. Only used for hover highlights. */
static float g_ui_mouse[2];
static int g_ui_mouse_ok;

/* Mouse events the HUD's root has received (rail.h counts them). */
static u32 g_ui_events;
/* Whether what was drawn at tick, when the count was events, may still take the mouse. By the clock a hidden HUD lets
 * go after a quarter of a second; by the count one that merely had a slow frame keeps the click queued behind it. */
static int ui_fresh(u32 tick, u32 events)
{ return GetTickCount() - tick <= 250 || g_ui_events - events <= 16; }

#endif
