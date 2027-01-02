/* The event log: its settings in dui.ini and on the options page; the sounds are read in events.h. Requires module.h. */
#ifndef WGMOD_EVENTS_CONFIG_H
#define WGMOD_EVENTS_CONFIG_H

#include "modules/rail/config.h"   /* the log is on the rail: greyed while that is off */

static int g_events_enabled = 1, g_events_offscreen = 1;
static int g_events_match_start, g_events_match_end, g_events_score_margin = 1;
static u32 g_events_merge_ms = 15000, g_events_sound_ms = 1500;
static u32 g_events_damage_min = 2, g_events_suppression_min = 200, g_events_hit_ms = 6000;

static void events_settings(const char *path)
{
    g_events_enabled = GetPrivateProfileIntA("events","enabled",1,path) != 0;
    g_events_merge_ms = GetPrivateProfileIntA("events","merge_ms",15000,path);
    if (g_events_merge_ms > 60000) g_events_merge_ms = 15000;
    g_events_damage_min = GetPrivateProfileIntA("events","damage_threshold",2,path);
    if (g_events_damage_min > 1000000) g_events_damage_min = 2;
    g_events_suppression_min = GetPrivateProfileIntA("events","suppression_threshold",200,path);
    if (g_events_suppression_min > 1000000) g_events_suppression_min = 200;
    g_events_hit_ms = GetPrivateProfileIntA("events","threshold_window_ms",6000,path);
    if (!g_events_hit_ms || g_events_hit_ms > 60000) g_events_hit_ms = 6000;
    g_events_offscreen = GetPrivateProfileIntA("events","offscreen_only",1,path) != 0;
    g_events_match_start = GetPrivateProfileIntA("events","match_start",0,path) != 0;
    g_events_match_end = GetPrivateProfileIntA("events","match_end",0,path) != 0;
    g_events_score_margin = GetPrivateProfileIntA("events","score_margin",1,path) != 0;
    g_events_sound_ms = GetPrivateProfileIntA("events","sound_cooldown_ms",1500,path);
    if (g_events_sound_ms > 60000) g_events_sound_ms = 1500;
}

static const st_row events_rows[] = {
    ST_SWITCH(ST_EVENTS,10,"EVENT LOG","events","enabled","Event log","On the rail; replaces the game's alert sounds. Off: the game's notifications.",ST_RESTART,g_events_enabled,&g_rail_redraw),
    ST_LIST(ST_EVENTS,20,"EVENT LOG","events","merge_ms","Merge repeated events within","Game time. Off: every event gets its own row.",ST_THOUSANDTHS,g_events_merge_ms,&g_events_enabled,"OFF"," s",8,0,5000,10000,15000,20000,30000,45000,60000),
    ST_LIST(ST_EVENTS,30,"EVENT LOG","events","sound_cooldown_ms","Pause between alert sounds","Beacons always sound.",ST_THOUSANDTHS,g_events_sound_ms,&g_events_enabled,"NONE"," s",8,0,500,1000,1500,2000,3000,5000,10000),
    ST_SWITCH(ST_EVENTS,40,"HITS","events","offscreen_only","Only units off screen","Damage, suppression and losses. Off: units anywhere.",ST_LIVE,g_events_offscreen,&g_events_enabled),
    ST_LIST(ST_EVENTS,50,"HITS","events","damage_threshold","Damage worth a row","Hits on one unit add up over the time below.",ST_NUMBER,g_events_damage_min,&g_events_enabled,"ANY",0,8,0,1,2,3,4,5,7,10),
    ST_LIST(ST_EVENTS,60,"HITS","events","suppression_threshold","Suppression worth a row","Hits on one unit add up over the time below.",ST_NUMBER,g_events_suppression_min,&g_events_enabled,"ANY",0,8,0,50,100,200,300,400,500,1000),
    ST_LIST(ST_EVENTS,70,"HITS","events","threshold_window_ms","Hits add up over","Game time.",ST_THOUSANDTHS,g_events_hit_ms,&g_events_enabled,0," s",8,1000,2000,4000,6000,8000,10000,20000,60000),
    ST_SWITCH(ST_EVENTS,80,"MATCH","events","match_start","End of deployment","A row when the match starts.",ST_LIVE,g_events_match_start,&g_events_enabled),
    ST_SWITCH(ST_EVENTS,90,"MATCH","events","match_end","End of the match","A row with the result.",ST_LIVE,g_events_match_end,&g_events_enabled),
    ST_SWITCH(ST_EVENTS,100,"MATCH","events","score_margin","A team starts or stops winning","After two minutes that way, once a team has 25% of the points.",ST_LIVE,g_events_score_margin,&g_events_enabled),
};

#endif
