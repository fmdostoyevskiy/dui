/* Artillery markers: its settings in dui.ini and on the options page. Requires module.h. */
#ifndef WGMOD_ARTILLERY_CONFIG_H
#define WGMOD_ARTILLERY_CONFIG_H

static int g_artillery = 1;      /* [artillery] enabled: salvo markers for own and allied stacks (artillery.h) */
/* The salvo markers' text, percent: its size, and how much of what it takes to stay readable from afar it grows
 * (ar_caption_fit). [artillery] text_size, text_scaling */
static u32 g_salvo_text_size = 120, g_salvo_text_scaling = 50;

static void artillery_config(const char *path)
{
    g_artillery = (int)GetPrivateProfileIntA("artillery", "enabled", 1, path) != 0;
    g_salvo_text_size = GetPrivateProfileIntA("artillery", "text_size", 120, path);
    if (g_salvo_text_size < 50 || g_salvo_text_size > 300) g_salvo_text_size = 120;
    g_salvo_text_scaling = GetPrivateProfileIntA("artillery", "text_scaling", 50, path);
    if (g_salvo_text_scaling > 100) g_salvo_text_scaling = 50;
}

static const st_row artillery_rows[] = {
    ST_SWITCH(ST_FIELD,110,"ORDERS AND ARTILLERY","artillery","enabled","Artillery markers","Your own and allied salvos: aim, rounds in the air, rounds landed.",ST_RESTART,g_artillery,&g_los_overlay),
    ST_STEPS(ST_FIELD,120,"ORDERS AND ARTILLERY","artillery","text_size","Artillery text size","The text under the rings, near and far.",ST_PERCENT,g_salvo_text_size,&g_artillery,0,0,50,300,10),
    ST_STEPS(ST_FIELD,130,"ORDERS AND ARTILLERY","artillery","text_scaling","Artillery text grows with distance","100%: stays readable when you zoom out. 0%: shrinks with the ground.",ST_PERCENT,g_salvo_text_scaling,&g_artillery,"0%",0,0,100,10),
    ST_TINT(ST_COLORS,150,"ARTILLERY","colors","salvo_own","Your artillery","The ring of your salvos. Its darker and lighter shades follow.",CO_SALVO_OWN,&g_artillery),
    ST_TINT(ST_COLORS,160,"ARTILLERY","colors","salvo_ally","Allies' artillery","The ring of their salvos. Its darker and lighter shades follow.",CO_SALVO_ALLY,&g_artillery),
};

#endif
