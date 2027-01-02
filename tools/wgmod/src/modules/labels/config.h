/* Battlefield labels: its settings in dui.ini and on the options page. Requires module.h. */
#ifndef WGMOD_LABELS_CONFIG_H
#define WGMOD_LABELS_CONFIG_H

static int g_label_redesign;     /* [labels] redesign: the redesigned label status elements (labels.h) */
static int g_label_tiles = 1;        /* [labels] tiles: packed status tiles instead of vanilla's squares */
static int g_label_lock_tile = 1;    /* [labels] lock_tile: lock-on tile left of the plate instead of the crosshair */
static int g_label_crit_line = 1;    /* [labels] crit_line: one line of crit words instead of the crit list */
static int g_label_morale_ring = 1;  /* [labels] morale_ring: morale-coloured plate edge */
static int g_label_stun_stripes = 1; /* [labels] stun_stripes: stun timer stripes instead of STUNNED; needs crit_line */

static void labels_config(const char *path)
{
    g_label_redesign = (int)GetPrivateProfileIntA("labels", "redesign", 1, path);
    g_label_tiles = (int)GetPrivateProfileIntA("labels", "tiles", 1, path) != 0;
    g_label_lock_tile = (int)GetPrivateProfileIntA("labels", "lock_tile", 1, path) != 0;
    g_label_crit_line = (int)GetPrivateProfileIntA("labels", "crit_line", 1, path) != 0;
    g_label_morale_ring = (int)GetPrivateProfileIntA("labels", "morale_ring", 1, path) != 0;
    g_label_stun_stripes = (int)GetPrivateProfileIntA("labels", "stun_stripes", 1, path) != 0;
}

static const st_row labels_rows[] = {
    ST_SWITCH(ST_LABELS,10,"UNIT LABELS","labels","redesign","Redesigned labels","Off: the game's labels, and nothing below applies.",ST_RESTART,g_label_redesign,0),
    ST_SWITCH(ST_LABELS,20,"UNIT LABELS","labels","tiles","Status tiles","Small ammo, repair, fuel and supply tiles. Off: the game's squares.",ST_RESTART,g_label_tiles,&g_label_redesign),
    ST_SWITCH(ST_LABELS,30,"UNIT LABELS","labels","lock_tile","Lock-on tile","Fills while aiming, white when locked. Off: the game's crosshair.",ST_RESTART,g_label_lock_tile,&g_label_redesign),
    ST_SWITCH(ST_LABELS,40,"UNIT LABELS","labels","crit_line","Critical hits in one line","Short words with the seconds left. Off: the game's list.",ST_RESTART,g_label_crit_line,&g_label_redesign),
    ST_SWITCH(ST_LABELS,50,"UNIT LABELS","labels","stun_stripes","Stun stripes","Stripes that count down a stun. Off: the STUNNED text.",ST_RESTART,g_label_stun_stripes,&g_label_crit_line),
    ST_SWITCH(ST_LABELS,60,"UNIT LABELS","labels","morale_ring","Morale-coloured edge","Off: the game's panic square comes back.",ST_LIVE,g_label_morale_ring,&g_label_redesign),
};

#endif
