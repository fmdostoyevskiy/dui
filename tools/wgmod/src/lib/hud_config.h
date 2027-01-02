/* Settings of the shared drawing, read with the panel's ([panel] in dui.ini). */
#ifndef WGMOD_HUD_CONFIG_H
#define WGMOD_HUD_CONFIG_H

static int g_panel_batch = 1;   /* one vertex batch per frame; 0 (one FillRect per rectangle) only as the fallback when the batch path does not match the exe */
static u32 g_panel_scale = 125;     /* [panel] scale: percentage of the redesigned panel's original size */
static char g_panel_font[64];   /* [panel] font: TTF next to dui.dll for the panel text ("" = built-in) */
static char g_panel_font_face[64]; /* [panel] font_face: its family name, checked against what GDI picks */

#endif
