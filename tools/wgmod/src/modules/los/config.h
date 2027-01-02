/* The line of sight tool: its settings in dui.ini and on the options page. Requires module.h. */
#ifndef WGMOD_LOS_CONFIG_H
#define WGMOD_LOS_CONFIG_H

static int g_los_overlay;        /* [los] enabled: sampled ground visibility */
static u32 g_los_overlay_cells = 512;
static u32 g_los_overlay_budget = 3000;
static u32 g_los_overlay_opacity = 100;
static u32 g_los_overlay_grid_metres = 100; /* [los] grid_m: hidden-ground grid spacing */
static int g_los_true_colours = 1; /* [los] true_colours: colours on the ground turned into light (los_mesh.h) */
static int g_los_sweep = 1;      /* [los] sweep: the mesh from our own copy of the map, on threads of its own (los_mesh_job.h) */
static int g_los_profile;        /* [los] profile: bounded query/render timing logs */
static int g_los_check;          /* [los] check: compare our own sight tracer with the engine's answers (los_check.h) */
static int g_los_alt_double_tap = 1; /* [los] alt_double_tap: double-tapping left Alt latches the tool */

static void los_config(const char *path)
{
    g_los_overlay = (int)GetPrivateProfileIntA("los", "enabled", 1, path);
    g_los_overlay_cells = GetPrivateProfileIntA("los", "cells", 512, path);
    g_los_overlay_budget = GetPrivateProfileIntA("los", "budget_us", 3000, path);
    g_los_overlay_opacity = GetPrivateProfileIntA("los", "opacity", 100, path);
    g_los_overlay_grid_metres = GetPrivateProfileIntA("los", "grid_m", 100, path);
    g_los_true_colours = (int)GetPrivateProfileIntA("los", "true_colours", 1, path) != 0;
    g_los_sweep = (int)GetPrivateProfileIntA("los", "sweep", 1, path) != 0;
    g_los_profile = (int)GetPrivateProfileIntA("los", "profile", 0, path);
    g_los_check = (int)GetPrivateProfileIntA("los", "check", 0, path) != 0;
    g_los_alt_double_tap = (int)GetPrivateProfileIntA("los", "alt_double_tap", 1, path) != 0;
    if (g_los_overlay_cells < 16 || g_los_overlay_cells > 512 || (g_los_overlay_cells & 1))
        g_los_overlay_cells = 512;
    if (g_los_overlay_budget < 1000 || g_los_overlay_budget > 10000) g_los_overlay_budget = 3000;
    if (g_los_overlay_opacity < 1 || g_los_overlay_opacity > 100) g_los_overlay_opacity = 100;
    if (g_los_overlay_grid_metres > 1000) g_los_overlay_grid_metres = 100;
    /* A closer grid is a white sheet on screen, and in hilly country does not fit its memory (LOS_GRID_QUADS): it would
     * be worked out again in every frame. */
    if (g_los_overlay_grid_metres && g_los_overlay_grid_metres < 50) g_los_overlay_grid_metres = 50;
}

static const st_row los_rows[] = {
    ST_SWITCH(ST_FIELD,10,"LINE OF SIGHT","los","enabled","Line of sight tool","Hold left Alt. Orders, artillery and the unit list's movement icons need it.",ST_RESTART,g_los_overlay,0),
    ST_SWITCH(ST_FIELD,20,"LINE OF SIGHT","los","alt_double_tap","Double-tap left Alt keeps it open","Double-tap again to close it.",ST_LIVE,g_los_alt_double_tap,&g_los_overlay),
    ST_STEPS(ST_FIELD,30,"LINE OF SIGHT","los","opacity","Shading strength","Hidden ground only; rings and outlines stay as they are.",ST_PERCENT,g_los_overlay_opacity,&g_los_overlay,0,0,10,100,10),
    ST_LIST(ST_FIELD,40,"LINE OF SIGHT","los","grid_m","Grid spacing","The grid over hidden ground.",ST_METRES,g_los_overlay_grid_metres,&g_los_overlay,"OFF",0,7,0,50,100,200,250,500,1000),
    ST_LIST(ST_FIELD,50,"LINE OF SIGHT","los","cells","Terrain detail","Lower values update faster, with coarser edges.",ST_NUMBER,g_los_overlay_cells,&g_los_overlay,0,0,6,64,128,192,256,384,512),
    ST_STEPS(ST_FIELD,60,"LINE OF SIGHT","los","budget_us","Time per frame","More makes it follow faster and may lower the frame rate.",ST_THOUSANDTHS,g_los_overlay_budget,&g_los_overlay,0," ms",1000,10000,1000),
    ST_SWITCH(ST_COLORS,10,0,"los","true_colours","True colours on the ground","The colours below as they were given. Off: much paler.",ST_LIVE,g_los_true_colours,&g_los_overlay),
    ST_TINT(ST_COLORS,170,"LINE OF SIGHT","colors","los_hidden","Hidden ground","The shading and the grid. Their strength is set under BATTLEFIELD.",CO_HIDDEN,&g_los_overlay),
    ST_TINT(ST_COLORS,180,"LINE OF SIGHT","colors","los_edge","Edge of sight","The line between seen and hidden ground.",CO_EDGE,&g_los_overlay),
    ST_TINT(ST_COLORS,190,"LINE OF SIGHT","colors","los_armor","Front armor cone","The FA layer.",CO_ARMOR,&g_los_overlay),
    ST_TINT(ST_COLORS,200,"LINE OF SIGHT","colors","los_supply","Resupply radius","Of supply units, with the WPN layer.",CO_RESUPPLY,&g_los_overlay),
};

#endif
