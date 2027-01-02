/* ------------------------------------------------------------------------------------------------ */
#ifndef WGMOD_PANEL_GDIFONT_H
#define WGMOD_PANEL_GDIFONT_H

/* Panel font from a TTF in the game folder, baked at run time through GDI                           */
/*
 * The game's HUD font is Bombardier (Apostrophic Labs, assets\fonts\bombard.ttf inside the game's Data.dat). Its
 * licence forbids re-releasing it modified, so the mod doesn't ship it: with [panel] font=BOMBARD_.ttf (the default)
 * and that file next to dui.dll, the first panel draw registers it privately (AddFontResourceExA,
 * FR_PRIVATE), renders printable ASCII at every size the built-in font has (GetGlyphOutlineA, GGO_GRAY4_BITMAP:
 * 0..16 coverage, rows padded to 4 bytes) into the built-in font's format (4-bit coverage, two pixels per byte),
 * and points pf_pick / pd_text at it. Without the file, or if GDI picks another face than [panel] font_face, the
 * built-in Noto Sans stays. Runs once, on the UI thread, outside DllMain.
 */

static const pf_size *g_pf_sizes = pf_sizes;
static const unsigned char *g_pf_data = pf_data;
/* The sizes past PF_MAX_PX, for 4K screens and large menu or panel scales: those of ground_font.h. */
static const pf_size *g_pf_large = gf_sizes;
static const unsigned char *g_pf_large_data = gf_data;
#define PF_NSIZES (PF_MAX_PX - PF_MIN_PX + 1 + GF_SIZES)

/* Where the glyphs of a size are. */
static const unsigned char *pf_rows(const pf_size *f) { return f->px > PF_MAX_PX ? g_pf_large_data : g_pf_data; }

#ifndef PANEL_NO_GAME

#define PF_NGLYPHS (PF_LAST - PF_FIRST + 1)
#define PF_DATA_CAP (2u << 20)

typedef struct { u32 bx, by; int ox, oy; short incx, incy; } pf_gm;   /* GLYPHMETRICS */
typedef struct { unsigned short f; short v; } pf_fixed;
typedef struct { pf_fixed m11, m12, m21, m22; } pf_mat2;

typedef int(WINAPI *fn_add_font)(const char *, u32, void *);
typedef void *(WINAPI *fn_create_font)(int, int, int, int, int, u32, u32, u32, u32, u32, u32, u32, u32, const char *);
typedef void *(WINAPI *fn_dc)(void *);
typedef void *(WINAPI *fn_select)(void *, void *);
typedef int(WINAPI *fn_del)(void *);
typedef u32(WINAPI *fn_outline)(void *, u32, u32, pf_gm *, u32, void *, const pf_mat2 *);
typedef int(WINAPI *fn_metrics)(void *, int *);
typedef int(WINAPI *fn_face)(void *, int, char *);

static int pf_same(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        char x = *a >= 'A' && *a <= 'Z' ? (char)(*a + 32) : *a, y = *b >= 'A' && *b <= 'Z' ? (char)(*b + 32) : *b;
        if (x != y) return 0;
    }
    return *a == *b;
}

/* Renders character c of dc's font through outline into data, in the font tables' packing. tmp: scratch. g->off is
 * left to the caller. Returns 0, or 8 the outline call failed, 9 it needs more scratch, 10 data is full. */
static int pf_outline(fn_outline outline, void *dc, u32 c, pf_glyph *o, u8 *data, u32 cap, u8 *tmp, u32 tmp_cap)
{
    static const pf_mat2 id = {{0, 1}, {0, 0}, {0, 0}, {0, 1}};
    pf_gm gm;
    memset(o, 0, sizeof *o);
    memset(&gm, 0, sizeof gm);
    u32 need = outline(dc, c, 5 /* GGO_GRAY4_BITMAP */, &gm, 0, 0, &id), n = 0;
    if (need == 0xFFFFFFFFu) return 8;
    if (need > tmp_cap) return 9;
    if (need && outline(dc, c, 5, &gm, need, tmp, &id) == 0xFFFFFFFFu) return 8;
    o->adv16 = (unsigned short)(gm.incx * 16);
    if (!need || !gm.bx || !gm.by || gm.bx > 120 || gm.by > 120) return 0;   /* space and the like */
    u32 pitch = (gm.bx + 3) & ~3u, stride = (gm.bx + 1) / 2;
    if (pitch * gm.by > tmp_cap) return 9;
    if (stride * gm.by > cap) return 10;
    o->x = (signed char)gm.ox;
    o->y = (signed char)-gm.oy;                       /* top of the glyph relative to the baseline */
    o->w = (unsigned char)gm.bx;
    o->h = (unsigned char)gm.by;
    for (u32 y = 0; y < gm.by; y++)
        for (u32 x = 0; x < stride * 2; x += 2) {
            u32 a = x < gm.bx ? tmp[y * pitch + x] : 0, b = x + 1 < gm.bx ? tmp[y * pitch + x + 1] : 0;
            a = (a * 15 + 8) / 16; b = (b * 15 + 8) / 16;   /* 0..16 -> 0..15 */
            data[n++] = (u8)(a << 4 | b);
        }
    return 0;
}

/* Returns 0 on success, else the number of the step that failed (logged). */
static int pf_bake(const char *path, const char *face, u32 *bytes)
{
    HANDLE g = LoadLibraryA("gdi32.dll");
    if (!g) return 1;
    fn_add_font add = (fn_add_font)GetProcAddress(g, "AddFontResourceExA");
    fn_add_font rem = (fn_add_font)GetProcAddress(g, "RemoveFontResourceExA");
    fn_create_font cf = (fn_create_font)GetProcAddress(g, "CreateFontA");
    fn_dc mkdc = (fn_dc)GetProcAddress(g, "CreateCompatibleDC");
    fn_select sel = (fn_select)GetProcAddress(g, "SelectObject");
    fn_del delobj = (fn_del)GetProcAddress(g, "DeleteObject");
    fn_del deldc = (fn_del)GetProcAddress(g, "DeleteDC");
    fn_outline outline = (fn_outline)GetProcAddress(g, "GetGlyphOutlineA");
    fn_metrics tm = (fn_metrics)GetProcAddress(g, "GetTextMetricsA");
    fn_face tf = (fn_face)GetProcAddress(g, "GetTextFaceA");
    if (!add || !rem || !cf || !mkdc || !sel || !delobj || !deldc || !outline || !tm || !tf) return 2;
    if (add(path, 0x10 /* FR_PRIVATE */, 0) <= 0) return 3;

    int fail = 0;
    u8 *mem = VirtualAlloc(0, PF_DATA_CAP + sizeof(pf_size) * PF_NSIZES + sizeof(pf_glyph) * PF_NSIZES * PF_NGLYPHS,
                           0x3000 /* MEM_COMMIT | MEM_RESERVE */, 4 /* PAGE_READWRITE */);
    void *dc = mkdc(0);
    if (!mem || !dc) fail = 4;
    u8 *data = mem;
    pf_size *sizes = (pf_size *)(mem + PF_DATA_CAP);
    pf_glyph *glyphs = (pf_glyph *)(sizes + PF_NSIZES);
    u32 n = 0;
    static u8 tmp[16384];

    for (int k = 0; k < PF_NSIZES && !fail; k++) {
        int large = k - (PF_MAX_PX - PF_MIN_PX + 1), px = large < 0 ? PF_MIN_PX + k : gf_sizes[large].px;
        void *font = cf(-px, 0, 0, 0, 400, 0, 0, 0, 1 /* DEFAULT_CHARSET */, 7 /* OUT_TT_ONLY_PRECIS */, 0,
                        4 /* ANTIALIASED_QUALITY */, 0, face);
        if (!font) { fail = 5; break; }
        void *old = sel(dc, font);
        char got[64] = {0};
        int m[16] = {0};                                   /* TEXTMETRICA: tmHeight, tmAscent, tmDescent, ... */
        if (!tf(dc, sizeof got, got) || !pf_same(got, face)) fail = 6;   /* GDI substituted another font */
        else if (!tm(dc, m)) fail = 7;
        pf_size *s = &sizes[k];
        pf_glyph *gl = &glyphs[k * PF_NGLYPHS];
        s->px = (unsigned char)px;
        s->ascent = (unsigned char)(m[1] > 0 && m[1] < 255 ? m[1] : px);
        s->descent = (unsigned char)(m[2] > 0 && m[2] < 255 ? m[2] : 0);
        s->g = gl;
        for (int c = PF_FIRST; c <= PF_LAST && !fail; c++) {
            pf_glyph *o = &gl[c - PF_FIRST];
            fail = pf_outline(outline, dc, (u32)c, o, data + n, PF_DATA_CAP - n, tmp, sizeof tmp);
            o->off = n;
            n += (o->w + 1u) / 2u * o->h;
        }
        sel(dc, old);
        delobj(font);
    }
    if (dc) deldc(dc);
    rem(path, 0x10, 0);
    if (fail) return fail;
    g_pf_sizes = sizes;
    g_pf_large = sizes + (PF_MAX_PX - PF_MIN_PX + 1);
    g_pf_data = g_pf_large_data = data;
    *bytes = n;
    return 0;
}

static void pf_load_once(void)
{
    static int done;
    if (done) return;
    done = 1;
    if (!g_panel_font[0]) return;
    char path[400];
    path[0] = 0; scat(path, g_dir); scat(path, g_panel_font);
    u32 bytes = 0;
    int fail = pf_bake(path, g_panel_font_face, &bytes);
    sbuf b = SBUF(160);
    sb_s(&b, "dui: panel font ");
    if (!fail) {
        sb_s(&b, g_panel_font_face); sb_s(&b, " from "); sb_s(&b, g_panel_font); sb_s(&b, " (");
        sb_i(&b, (int)bytes); sb_s(&b, " bytes of glyphs)\n");
    } else {
        sb_s(&b, g_panel_font); sb_s(&b, fail == 3 ? " not found" : fail == 6 ? " is not " : " failed, step ");
        if (fail == 6) sb_s(&b, g_panel_font_face);
        else if (fail != 3) sb_i(&b, fail);
        sb_s(&b, ": using the built-in font\n");
    }
    log_s(b.b);
}

#else
static void pf_load_once(void) {}
#endif

#endif
