/* Objective names from one side's list: its settings in dui.ini and on the options page. Requires module.h. */
#ifndef WGMOD_ZONE_NAMES_CONFIG_H
#define WGMOD_ZONE_NAMES_CONFIG_H

static int g_zone_names = -1;     /* [objectives] names: -1 by side, 0 blue (NATO), 1 red (PACT) */
static u32 g_zone_names_choice;     /* the same as the options page shows it */
static const char *const g_zone_names_shown[] = {"BY SIDE","BLUE","RED"}, *const g_zone_names_ini[] = {"0","blue","red"};

static void zone_names_config(const char *path)
{
    char names[8];
    GetPrivateProfileStringA("objectives", "names", "blue", names, sizeof names, path);
    for (char *c = names; *c; c++) *c |= 0x20; /* BLUE = blue */
    g_zone_names = !memcmp(names, "blue", 5) ? 0 : !memcmp(names, "red", 4) ? 1 : -1;
    g_zone_names_choice = (u32)(g_zone_names+1);
}

static const st_row zone_names_rows[] = {
    ST_PICK(ST_HUD,130,"DETAILS","objectives","names","Objective names","Blue: ALPHA, BRAVO... Red: ANNA, BORIS... By side: as the game picks them.",g_zone_names_choice,g_zone_names_shown,g_zone_names_ini,2),
};

#endif
