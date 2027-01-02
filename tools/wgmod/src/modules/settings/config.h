/* The options page: its settings in dui.ini and on the options page. Requires module.h. */
#ifndef WGMOD_SETTINGS_CONFIG_H
#define WGMOD_SETTINGS_CONFIG_H

static u32 g_menu_scale = 150;      /* [panel] menu_scale: the options page, percent of the game's HUD size */

static void settings_config(const char *path)
{
    g_menu_scale = GetPrivateProfileIntA("panel", "menu_scale", 150, path);
    if (g_menu_scale < 100 || g_menu_scale > 200) g_menu_scale = 150;
}

static const st_row settings_rows[] = {
    ST_STEPS(ST_START,10,"SIZE AND FONT","panel","menu_scale","Size of this menu","On top of the game's HUD size. The page scrolls: mouse wheel or the bar on the right.",ST_PERCENT,g_menu_scale,0,0,0,100,200,10),
};

#endif
