/* Characters outside the panel font: Chinese, Japanese, Korean, Cyrillic and the like, as in player names.
 *
 * Text in the mod is ASCII where the panel font has it (text_ascii.h folds accents and typographic marks) and UTF-8
 * for the rest. The font tables hold printable ASCII only, so any other character is rendered when it first appears,
 * per pixel size, from whichever installed font has it: GetGlyphOutline does no font fallback of its own, so the
 * usual system fonts are tried in turn and asked with GetGlyphIndices. Proton brings stand-ins under the same names.
 * A character no font has (or one past the basic plane, as emoji) is a '?'.
 *
 * UI thread only, like the font bake. A full cache starts over: a glyph is only used until the next is looked up. */
#ifndef WGMOD_PANEL_GLYPHS_H
#define WGMOD_PANEL_GLYPHS_H

#include "text_ascii.h"

#define PW_SLOTS 2048              /* a power of two */
#define PW_DATA  (512u << 10)
#define PW_GLYPH 8192              /* most bytes one glyph may take; at 62 px about 2000 are usual */

typedef struct { u32 key; int missing; pf_glyph g; } pw_slot;   /* key: character and size; 0 = empty */
static pw_slot g_pw_slot[PW_SLOTS];
static u8 g_pw_data[PW_DATA];
static u32 g_pw_n, g_pw_used;

/* Renders character c at px into data (g->off and the packing as in the font tables). 0 when no font has it. */
#ifdef PW_RENDER
static int PW_RENDER(u32 c, int px, pf_glyph *g, u8 *data, u32 cap);   /* a test's own */
#define pw_render PW_RENDER
#elif defined(PANEL_NO_GAME)
static int pw_render(u32 c, int px, pf_glyph *g, u8 *data, u32 cap)
{ (void)c; (void)px; (void)g; (void)data; (void)cap; return 0; }
#else

typedef u32(WINAPI *fn_glyph_indices)(void *, const unsigned short *, int, unsigned short *, u32);
static const struct { const char *face; u32 charset; } g_pw_face[] = {
    {"Segoe UI",1}, {"Microsoft YaHei",1}, {"MS Gothic",1}, {"Malgun Gothic",1}, {"SimSun",1},
    {"Microsoft JhengHei",1}, {"Tahoma",1}, {"Arial Unicode MS",1}, {"Noto Sans CJK SC",1},
    /* whatever GDI has for simplified Chinese, Japanese, Korean and traditional Chinese */
    {"",134}, {"",128}, {"",129}, {"",136},
};
#define PW_FACES (sizeof g_pw_face / sizeof *g_pw_face)
static struct {
    int state;                     /* 0 not tried, 1 ready, -1 unusable */
    fn_create_font create; fn_select select; fn_del del; fn_outline outline; fn_glyph_indices indices;
    void *dc, *original, *font;    /* font: selected in dc, for face and px */
    u32 face; int px;
} g_pw;

static int pw_open(void)
{
    if (g_pw.state) return g_pw.state > 0;
    g_pw.state = -1;
    HANDLE gdi = LoadLibraryA("gdi32.dll");
    if (!gdi) return 0;
    fn_dc dc = (fn_dc)GetProcAddress(gdi, "CreateCompatibleDC");
    g_pw.create = (fn_create_font)GetProcAddress(gdi, "CreateFontA");
    g_pw.select = (fn_select)GetProcAddress(gdi, "SelectObject");
    g_pw.del = (fn_del)GetProcAddress(gdi, "DeleteObject");
    g_pw.outline = (fn_outline)GetProcAddress(gdi, "GetGlyphOutlineW");
    g_pw.indices = (fn_glyph_indices)GetProcAddress(gdi, "GetGlyphIndicesW");
    if (!dc || !g_pw.create || !g_pw.select || !g_pw.del || !g_pw.outline || !g_pw.indices) return 0;
    g_pw.dc = dc(0);
    if (g_pw.dc) g_pw.state = 1;
    return g_pw.state > 0;
}

/* Selects a face at px, unless it is the one selected already. */
static int pw_font(u32 face, int px)
{
    if (g_pw.font && g_pw.face == face && g_pw.px == px) return 1;
    void *font = g_pw.create(-px, 0, 0, 0, 400, 0, 0, 0, g_pw_face[face].charset, 4 /* OUT_TT_PRECIS */, 0,
                             4 /* ANTIALIASED_QUALITY */, 0, g_pw_face[face].face);
    if (!font) return 0;
    void *old = g_pw.select(g_pw.dc, font);
    if (!old) { g_pw.del(font); return 0; }
    if (g_pw.font) g_pw.del(g_pw.font); else g_pw.original = old;
    g_pw.font = font; g_pw.face = face; g_pw.px = px;
    return 1;
}

static int pw_render(u32 c, int px, pf_glyph *g, u8 *data, u32 cap)
{
    static u8 tmp[16384];
    if (c > 0xFFFF || !pw_open()) return 0;
    unsigned short wide = (unsigned short)c;
    u32 first = g_pw.font ? g_pw.face : 0;   /* names come in one script: the last font is the likely one */
    for (u32 i = 0; i < PW_FACES; i++) {
        unsigned short index = 0xFFFF;
        if (!pw_font((first + i) % PW_FACES, px)) continue;
        if (g_pw.indices(g_pw.dc, &wide, 1, &index, 1 /* GGI_MARK_NONEXISTING_GLYPHS */) != 1 || index == 0xFFFF)
            continue;
        if (pf_outline(g_pw.outline, g_pw.dc, c, g, data, cap, tmp, sizeof tmp) == 0) return 1;
    }
    return 0;
}
#endif

/* c's glyph at px, or 0 when no font has it. */
static const pf_glyph *pw_glyph(u32 c, int px)
{
    u32 key = c << 8 | (u32)px, h = key * 2654435761u >> 7;
    pw_slot *s;
    for (;; h++) {
        s = &g_pw_slot[h & (PW_SLOTS - 1)];
        if (!s->key || s->key == key) break;
    }
    if (!s->key) {
        if (g_pw_n >= PW_SLOTS * 3 / 4 || g_pw_used + PW_GLYPH > PW_DATA) {
            memset(g_pw_slot, 0, sizeof g_pw_slot);
            g_pw_n = g_pw_used = 0;
            s = &g_pw_slot[key * 2654435761u >> 7 & (PW_SLOTS - 1)];
        }
        s->missing = !pw_render(c, px, &s->g, g_pw_data + g_pw_used, PW_GLYPH);
        if (!s->missing) {
            s->g.off = g_pw_used;
            g_pw_used += (s->g.w + 1u) / 2u * s->g.h;
        }
        s->key = key; g_pw_n++;
    }
    return s->missing ? 0 : &s->g;
}

/* The glyph of the character at *s, which moves past it, and where its rows are. Zero width for a cut-off one. */
static const pf_glyph *pf_next(const pf_size *f, const char **s, const u8 **rows)
{
    static const pf_glyph none;
    u32 c = wg_utf8_next(s);
    const pf_glyph *g;
    if (!c) { *rows = 0; return &none; }
    if (c > 0x7F && (g = pw_glyph(c, f->px))) { *rows = g_pw_data + g->off; return g; }
    g = pf_glyph_for(f, c > 0x7F ? '?' : (char)c);
    *rows = pf_rows(f) + g->off;
    return g;
}

#endif
