/* INI settings shared by feature installers. Requires runtime.h and events_config(). */
#ifndef WGMOD_CONFIG_H
#define WGMOD_CONFIG_H

#include "colors.h"

static int g_countdown = 1;   /* [airport] countdown */
static int g_label_redesign;     /* [labels] redesign: the redesigned label status elements (labels.h) */
static int g_label_tiles = 1;        /* [labels] tiles: packed status tiles instead of vanilla's squares */
static int g_label_lock_tile = 1;    /* [labels] lock_tile: lock-on tile left of the plate instead of the crosshair */
static int g_label_crit_line = 1;    /* [labels] crit_line: one line of crit words instead of the crit list */
static int g_label_morale_ring = 1;  /* [labels] morale_ring: morale-coloured plate edge */
static int g_label_stun_stripes = 1; /* [labels] stun_stripes: stun timer stripes instead of STUNNED; needs crit_line */
static int g_weapon_icons = 1;   /* [weapons] instant_icons */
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
static int g_artillery = 1;      /* [artillery] enabled: salvo markers for own and allied stacks (artillery.h) */
/* The salvo markers' text, percent: its size, and how much of what it takes to stay readable from afar it grows
 * (ar_caption_fit). [artillery] text_size, text_scaling */
static u32 g_salvo_text_size = 120, g_salvo_text_scaling = 50;
static int g_orders = 1;         /* [orders] enabled: own selected units' current and queued orders (orders.h) */
static int g_orders_always;      /* [orders] always: every own unit's, selected or not */
static u32 g_orders_always_opacity = 100;   /* [orders] always_opacity: percent, of units that are not selected */
static int g_orders_incoming = 1; /* [orders] incoming: arrows for bought units that have not come yet (incoming.h) */
static int g_panel_redraw;      /* [panel] redraw: selected-unit panel replacement */
static int g_panel_batch = 1;   /* one vertex batch per frame; 0 (one FillRect per rectangle) only as the fallback when the batch path does not match the exe */
static int g_panel_detail_always;   /* [panel] fire_detail=1: fire detail above every weapon, not only engaged ones */
static u32 g_panel_scale = 125;     /* [panel] scale: percentage of the redesigned panel's original size */
static u32 g_menu_scale = 150;      /* [panel] menu_scale: the options page, percent of the game's HUD size */
static int g_selection;         /* [selection] enabled: unit, control group and airport tabs on the left (selection.h) */
static int g_rail_redraw;       /* [rail] redraw: right-side score/marker/player rail */
static int g_rail_timer;        /* [rail] timer: game clock at the top of the rail */
static int g_minimap_compass = 1; /* [minimap] compass: upright N/E/S/W on the minimap rim */
static int g_income_decimals = 1; /* [income] decimals: one decimal place on purchase-button counters */
static int g_zone_names = -1;     /* [objectives] names: -1 by side, 0 blue (NATO), 1 red (PACT) */
static char g_panel_font[64];   /* [panel] font: TTF next to dui.dll for the panel text ("" = built-in) */
static char g_panel_font_face[64]; /* [panel] font_face: its family name, checked against what GDI picks */

IMPORT u32 WINAPI GetShortPathNameW(const unsigned short *, unsigned short *, u32);
IMPORT int WINAPI WideCharToMultiByte(u32, u32, const unsigned short *, int, char *, int, const char *, BOOL *);

/* A folder in the system's ANSI code page; 0 when that cannot spell it. */
static int folder_ansi(const unsigned short *folder, char *out, int cap)
{
    BOOL lost = 0;
    return WideCharToMultiByte(0 /* CP_ACP */, 0x400 /* WC_NO_BEST_FIT_CHARS */, folder, -1, out, cap, 0, &lost) > 0 && !lost;
}

/* g_dir, this DLL's folder. The mod's file calls take ANSI paths, so a folder that code page cannot spell goes by its
 * short (8.3) name. A drive without short names leaves the lossy path: no settings, log or font file then. */
static void find_folder(HANDLE self)
{
    GetModuleFileNameA(self, g_dir, sizeof g_dir);
    for (int i = (int)slen(g_dir) - 1; i >= 0 && g_dir[i] != '\\' && g_dir[i] != '/'; i--) g_dir[i] = 0;
    unsigned short folder[260], brief[260];
    char ansi[sizeof g_dir];
    u32 n = GetModuleFileNameW(self, folder, 260);
    if (!n || n >= 260) return;
    while (n && folder[n-1] != '\\' && folder[n-1] != '/') n--;
    folder[n] = 0;
    if (folder_ansi(folder, ansi, sizeof ansi)) return;
    n = GetShortPathNameW(folder, brief, 260);
    if (n && n < 260 && folder_ansi(brief, ansi, sizeof ansi)) { g_dir[0] = 0; scat(g_dir, ansi); }
}

static void load_config(HANDLE self)
{
    char path[300];
    find_folder(self);

    path[0] = 0; scat(path, g_dir); scat(path, "dui.log");
    g_log = CreateFileA(path, 0x40000000 /*GENERIC_WRITE*/, 1 /*SHARE_READ*/, 0, 2 /*CREATE_ALWAYS*/, 0x80, 0);

    path[0] = 0; scat(path, g_dir); scat(path, "dui.ini");
    /* Missing keys, or the whole file, mean the shipped settings (tests/check-config.py compares them). */
    HANDLE ini = CreateFileA(path, 0x80000000u /*GENERIC_READ*/, 3 /*SHARE_READ|WRITE*/, 0, 3 /*OPEN_EXISTING*/, 0x80, 0);
    if (ini != (HANDLE)-1) CloseHandle(ini);
    else log_s("dui: dui.ini not found beside dui.dll (is it named dui.ini.txt?); using the default settings\n");
    events_config(path);
    g_countdown = (int)GetPrivateProfileIntA("airport", "countdown", 1, path);
    g_label_redesign = (int)GetPrivateProfileIntA("labels", "redesign", 1, path);
    g_label_tiles = (int)GetPrivateProfileIntA("labels", "tiles", 1, path) != 0;
    g_label_lock_tile = (int)GetPrivateProfileIntA("labels", "lock_tile", 1, path) != 0;
    g_label_crit_line = (int)GetPrivateProfileIntA("labels", "crit_line", 1, path) != 0;
    g_label_morale_ring = (int)GetPrivateProfileIntA("labels", "morale_ring", 1, path) != 0;
    g_label_stun_stripes = (int)GetPrivateProfileIntA("labels", "stun_stripes", 1, path) != 0;
    g_weapon_icons = (int)GetPrivateProfileIntA("weapons", "instant_icons", 0, path);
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
    g_orders = (int)GetPrivateProfileIntA("orders", "enabled", 1, path) != 0;
    g_orders_always = (int)GetPrivateProfileIntA("orders", "always", 0, path) != 0;
    g_orders_always_opacity = GetPrivateProfileIntA("orders", "always_opacity", 100, path);
    if (g_orders_always_opacity < 10 || g_orders_always_opacity > 100) g_orders_always_opacity = 100;
    g_orders_incoming = (int)GetPrivateProfileIntA("orders", "incoming", 1, path) != 0;
    g_artillery = (int)GetPrivateProfileIntA("artillery", "enabled", 1, path) != 0;
    g_salvo_text_size = GetPrivateProfileIntA("artillery", "text_size", 120, path);
    if (g_salvo_text_size < 50 || g_salvo_text_size > 300) g_salvo_text_size = 120;
    g_salvo_text_scaling = GetPrivateProfileIntA("artillery", "text_scaling", 50, path);
    if (g_salvo_text_scaling > 100) g_salvo_text_scaling = 50;
    g_panel_redraw = (int)GetPrivateProfileIntA("panel", "redraw", 1, path);
    g_panel_detail_always = (int)GetPrivateProfileIntA("panel", "fire_detail", 0, path) == 1;
    g_panel_scale = GetPrivateProfileIntA("panel", "scale", 125, path);
    if (g_panel_scale > 200) g_panel_scale = 125;
    if (g_panel_scale < 75) g_panel_scale = 75;   /* smaller, the text can't shrink any more and overlaps */
    g_menu_scale = GetPrivateProfileIntA("panel", "menu_scale", 150, path);
    if (g_menu_scale < 100 || g_menu_scale > 200) g_menu_scale = 150;
    g_selection = (int)GetPrivateProfileIntA("selection", "enabled", 1, path) != 0;
    g_rail_redraw = (int)GetPrivateProfileIntA("rail", "redraw", 1, path);
    g_rail_timer = (int)GetPrivateProfileIntA("rail", "timer", 1, path);
    g_minimap_compass = (int)GetPrivateProfileIntA("minimap", "compass", 1, path);
    g_income_decimals = (int)GetPrivateProfileIntA("income", "decimals", 1, path);
    char names[8];
    GetPrivateProfileStringA("objectives", "names", "blue", names, sizeof names, path);
    for (char *c = names; *c; c++) *c |= 0x20; /* BLUE = blue */
    g_zone_names = !memcmp(names, "blue", 5) ? 0 : !memcmp(names, "red", 4) ? 1 : -1;
    GetPrivateProfileStringA("panel", "font", "BOMBARD_.ttf", g_panel_font, sizeof g_panel_font, path);
    GetPrivateProfileStringA("panel", "font_face", "Bombardier", g_panel_font_face, sizeof g_panel_font_face, path);
    for (u32 i = 0; i < CO_COUNT; i++) {
        char text[16];
        GetPrivateProfileStringA("colors", g_co_keys[i], "", text, sizeof text, path);
        g_co[i] = co_parse(text, g_co_default[i]);
    }
    if (g_los_overlay_cells < 16 || g_los_overlay_cells > 512 || (g_los_overlay_cells & 1))
        g_los_overlay_cells = 512;
    if (g_los_overlay_budget < 1000 || g_los_overlay_budget > 10000) g_los_overlay_budget = 3000;
    if (g_los_overlay_opacity < 1 || g_los_overlay_opacity > 100) g_los_overlay_opacity = 100;
    if (g_los_overlay_grid_metres > 1000) g_los_overlay_grid_metres = 100;
    /* A closer grid is a white sheet on screen, and takes millions of quads. */
    if (g_los_overlay_grid_metres && g_los_overlay_grid_metres < 25) g_los_overlay_grid_metres = 25;
}

#endif
