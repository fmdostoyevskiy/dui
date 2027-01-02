/* The selection panel on the left: its settings in dui.ini and on the options page. Requires module.h. */
#ifndef WGMOD_SELECTION_CONFIG_H
#define WGMOD_SELECTION_CONFIG_H

static int g_selection;         /* [selection] enabled: unit, control group and airport tabs on the left (selection.h) */

static void selection_config(const char *path)
{
    g_selection = (int)GetPrivateProfileIntA("selection", "enabled", 1, path) != 0;
}

static const st_row selection_rows[] = {
    ST_MAIN(ST_PANELS,40,"TABS ON THE LEFT","selection","enabled","Unit, group and airport tabs","The selection panel on the left. Off: the game's own.",ST_RESTART,g_selection,0),
};

#endif
