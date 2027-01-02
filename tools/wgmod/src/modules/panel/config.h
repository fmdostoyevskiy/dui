/* The selected-unit panel, and the HUD text font: its settings in dui.ini and on the options page. Requires module.h. */
#ifndef WGMOD_PANEL_CONFIG_H
#define WGMOD_PANEL_CONFIG_H

static int g_panel_redraw;      /* [panel] redraw: selected-unit panel replacement */
static int g_panel_batch = 1;   /* one vertex batch per frame; 0 (one FillRect per rectangle) only as the fallback when the batch path does not match the exe */
static int g_panel_detail_always;   /* [panel] fire_detail=1: fire detail above every weapon, not only engaged ones */
static u32 g_panel_scale = 125;     /* [panel] scale: percentage of the redesigned panel's original size */
static char g_panel_font[64];   /* [panel] font: TTF next to dui.dll for the panel text ("" = built-in) */
static char g_panel_font_face[64]; /* [panel] font_face: its family name, checked against what GDI picks */
static u32 g_panel_font_choice;     /* the font setting as the options page shows it: 0 built-in, 1 the file */
static char g_panel_font_file[64] = "BOMBARD_.ttf";
static const char *const g_panel_font_names[] = {"BUILT-IN","BOMBARDIER"}, *const g_panel_font_ini[] = {"",g_panel_font_file};

/* dui.ini names this file, or none. A file of the player's own stays what the options page switches back to. */
static void panel_font_choose(const char *font)
{
    g_panel_font_choice = font[0] != 0;
    u32 n = 0;
    for (; font[0] && font[n] && n < sizeof g_panel_font_file-1; n++) g_panel_font_file[n] = font[n];
    if (n) g_panel_font_file[n] = 0;
}

static void panel_config(const char *path)
{
    g_panel_redraw = (int)GetPrivateProfileIntA("panel", "redraw", 1, path);
    g_panel_detail_always = (int)GetPrivateProfileIntA("panel", "fire_detail", 0, path) == 1;
    g_panel_scale = GetPrivateProfileIntA("panel", "scale", 125, path);
    if (g_panel_scale > 200) g_panel_scale = 125;
    if (g_panel_scale < 75) g_panel_scale = 75;   /* smaller, the text can't shrink any more and overlaps */
    GetPrivateProfileStringA("panel", "font", "BOMBARD_.ttf", g_panel_font, sizeof g_panel_font, path);
    GetPrivateProfileStringA("panel", "font_face", "Bombardier", g_panel_font_face, sizeof g_panel_font_face, path);
    panel_font_choose(g_panel_font);
}

static const st_row panel_rows[] = {
    ST_SWITCH(ST_HUD,10,"PANELS","panel","redraw","Unit panel","Weapon ammo, unit tiles and firing details. Off: the game's panel.",ST_RESTART,g_panel_redraw,0),
    ST_SWITCH(ST_HUD,20,"PANELS","panel","fire_detail","Always show firing details","Off: only while the weapon is engaged.",ST_LIVE,g_panel_detail_always,&g_panel_redraw),
    ST_STEPS(ST_HUD,60,"PANELS","panel","scale","Panel and rail size","The unit panel and the right-side rail, on top of the game's HUD size.",ST_PERCENT,g_panel_scale,0,0,0,75,200,5),
    ST_PICK(ST_HUD,80,"PANELS","panel","font","Font","Bombardier is the game's font. Its file is not included; without it the built-in font is used.",g_panel_font_choice,g_panel_font_names,g_panel_font_ini,1),
};

#endif
