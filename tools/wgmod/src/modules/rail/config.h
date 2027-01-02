/* The right-side rail: its settings in dui.ini and on the options page. Requires module.h. */
#ifndef WGMOD_RAIL_CONFIG_H
#define WGMOD_RAIL_CONFIG_H

static int g_rail_redraw;       /* [rail] redraw: right-side score/marker/player rail */
static int g_rail_timer;        /* [rail] timer: game clock at the top of the rail */

static void rail_config(const char *path)
{
    g_rail_redraw = (int)GetPrivateProfileIntA("rail", "redraw", 1, path);
    g_rail_timer = (int)GetPrivateProfileIntA("rail", "timer", 1, path);
}

static const st_row rail_rows[] = {
    ST_MAIN(ST_PANELS,50,"RIGHT-SIDE RAIL","rail","redraw","Right-side rail","Score, markers, players and event log. Off: the game's HUD.",ST_RESTART,g_rail_redraw,0),
    ST_SWITCH(ST_PANELS,60,"RIGHT-SIDE RAIL","rail","timer","Game clock","Click the clock to switch between time left and elapsed.",ST_LIVE,g_rail_timer,&g_rail_redraw),
};

#endif
