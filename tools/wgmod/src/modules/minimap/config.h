/* The compass on the minimap: its settings in dui.ini and on the options page. Requires module.h. */
#ifndef WGMOD_MINIMAP_CONFIG_H
#define WGMOD_MINIMAP_CONFIG_H

static int g_minimap_compass = 1; /* [minimap] compass: upright N/E/S/W on the minimap rim */

static void minimap_config(const char *path)
{
    g_minimap_compass = (int)GetPrivateProfileIntA("minimap", "compass", 1, path);
}

static const st_row minimap_rows[] = {
    ST_SWITCH(ST_PANELS,70,"OTHER","minimap","compass","Compass on the minimap","N, E, S and W on the minimap's rim.",ST_RESTART,g_minimap_compass,0),
};

#endif
