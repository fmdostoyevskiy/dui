/* Seconds until a plane is ready: its settings in dui.ini and on the options page. Requires module.h. */
#ifndef WGMOD_AIRPORT_CONFIG_H
#define WGMOD_AIRPORT_CONFIG_H

static int g_countdown = 1;   /* [airport] countdown */

static void airport_config(const char *path)
{
    g_countdown = (int)GetPrivateProfileIntA("airport", "countdown", 1, path);
}

static const st_row airport_rows[] = {
    ST_SWITCH(ST_HUD,110,"DETAILS","airport","countdown","Seconds until a plane is ready","Off: the game's refit bar.",ST_RESTART,g_countdown,0),
};

#endif
