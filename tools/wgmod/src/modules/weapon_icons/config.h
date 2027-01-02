/* Weapon icons that react at once: its settings in dui.ini and on the options page. Requires module.h. */
#ifndef WGMOD_WEAPON_ICONS_CONFIG_H
#define WGMOD_WEAPON_ICONS_CONFIG_H

static int g_weapon_icons = 1;   /* [weapons] instant_icons */

static void weapon_icons_config(const char *path)
{
    g_weapon_icons = (int)GetPrivateProfileIntA("weapons", "instant_icons", 0, path);
}

static const st_row weapon_icons_rows[] = {
    ST_SWITCH(ST_PANELS,30,"UNIT PANEL","weapons","instant_icons","Weapon icons react at once","When ordering weapons off. The weapons still switch off at the usual time.",ST_RESTART,g_weapon_icons,0),
};

#endif
