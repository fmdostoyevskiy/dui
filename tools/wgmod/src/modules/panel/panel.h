/* ------------------------------------------------------------------------------------------------ */
#ifndef WGMOD_PANEL_H
#define WGMOD_PANEL_H

/* Selected-unit panel redraw                                                                         */
/*
 * The selected-unit panel (TUIWargame2InGameHUDSelectedCompanyInfoPanel P, a TUIFramedContainer) is laid out in
 * C++, not NDF. Its draw is vtable slot 2:
 *   0x11E3EE0 Draw(P, ctx)   thiscall, ret 4
 *     0x11E0040 Update(P)                          (refreshes every child widget from the selection)
 *     if P+0xDC (shown) and S > 0 and P+0x26 & 8:  S = style->vt[0](), style = 0x117CDD0(P+0xC0): the HUD scale
 *       FillRect(drawer, ctx, inset(P+0x14), colour 5, -1)   drawer = [[[P+0xC0]+4]+0xC]+0x10
 *       0x10C4B90 DrawChildren(P, ctx)             (TUIFramedContainer: draws every child widget)
 * P+0x14 is the panel's screen rectangle (x0, y0, x1, y1). FillRect clips to the rectangle at [ctx+0x34].
 *
 * With [panel] redraw=1 the hook runs Update, so the children keep their data (and the vanilla buttons keep
 * working, invisibly, where they normally sit), but skips the vanilla background and children and draws our own
 * panel instead: data from panel_model.h, layout from panel_layout.h, text with our own anti-aliased font
 * (src/panel_font.h, one rectangle per run of equal coverage). The panel sits on the vanilla rectangle's bottom
 * edge, centred on the game window (the vanilla rectangle itself is off centre: 449..1281 on a 1920 px screen);
 * drawing outside that rectangle is not clipped (tested in game). It logs the rectangle, scale, clip rectangle and
 * the time the model and drawing take.
 *
 * Rectangles reach the renderer in one of two ways ([panel] batch):
 *   0  one FillRect per rectangle. Measured in game: ~3.4 us each (10.6 ms for the 3159-rectangle test pattern).
 *   1  (default) queued, then written into one vertex batch per frame. FillRect 0x10D7860 per call does:
 *        layer = [ctx+0x40]->vt[0x28](ctx, clipped rect, 1)             (when its layer argument is -1)
 *        mgr   = 0x10E2F90([ctx+0x40])
 *        batch = *0x10E3370(mgr, *(void **)0x200E298, [drawer+0xC], 4)    (vertex format, material)
 *        batch->vt[0](&out, 4 verts, 6 indices, 2 = triangle list, layer)  out = {verts, indices, idx16, base, handle}
 *        4 vertices of 16 bytes {x, y, z = 1, colour 0xAARRGGBB}: (x0,y0) (x1,y0) (x0,y1) (x1,y1)
 *        indices (0x7C6620) base+{0, 1, 3, 0, 3, 2}, 16-bit when idx16 != 0
 *        if [ctx+0x30]: every vertex goes through the 4x4 matrix from 0x96DDF0(ctx, &m) with a divide by w
 *        batch->vt[2](handle)
 *      The batched path does the layer, manager and batch lookups once per frame (layer from the union of all the
 *      rectangles) and allocates vertices in chunks. Other callers (0x10E1484) allocate variable counts too.
 */

#include "lib/game_palette.h"
#include "lib/util.h"
#include "lib/text.h"

#ifndef PF_FIRST
#include "lib/panel_font.h"
#endif
#ifndef GF_SIZES
#include "lib/ground_font.h"   /* the sizes past PF_MAX_PX */
#endif

#define PANEL_DRAW      0x011E3EE0
#define P_RECT          0x14
#define P_FLAGS         0x26
#define P_STYLE         0xC0
#define P_SHOWN         0xDC
#define CTX_CLIP        0x34

typedef void(THISCALL *fn_panel_draw)(void *panel, void *ctx);
#define PanelUpdateFn   ((fn_void)0x011E0040)
#define StyleObject     ((fn_ptr)0x0117CDD0)


static fn_panel_draw orig_panel_draw;

/* The resource table supplies separate rectangle (+10) and texture (+28) drawers.
 * Their +C fields hold different material types; they are not interchangeable. */
typedef struct { void *drawer, *ctx; float s; u32 rects; void *texture_drawer; } pdraw;

/* Rectangles queued for the batched path; colour is the vertex colour 0xAARRGGBB. */
/* t0 / t1 shift the top corners (y0) right, so a quad can be a trapezoid or a slanted stripe; 0 for a rectangle. */
typedef struct { float x0, y0, x1, y1; u32 argb; float t0, t1; } pb_quad;
#define PB_MAX 32768
static pb_quad g_pb[PB_MAX];
static u32 g_pb_n, g_pb_dropped;

/* Text is one quad per run of equal coverage, so a draw has no useful upper bound: a full event log of long lines is
 * about 39,000 quads at a 1.25 scale and over 90,000 at 2.5. When the queue fills mid-draw, send what is queued (same
 * order, same batch) and carry on, instead of losing the rows drawn last. Host renders have no engine to flush to and
 * supply their own. */
static int pb_flush(pdraw *d);
#ifndef PB_SPILL
#define PB_SPILL(d) ((d)->ctx && (d)->drawer && !pb_flush(d))
#endif

/* rgba = 0xRRGGBBAA. FillRect takes the bytes in B,G,R,A order (confirmed in game: R and B came out swapped), which
 * read as one little-endian dword is the vertex colour 0xAARRGGBB. */
static void pd_rect(pdraw *d, float x0, float y0, float x1, float y1, u32 rgba)
{
    if (!(rgba & 0xFF) || x1 <= x0 || y1 <= y0) return;
    d->rects++;
    if (g_panel_batch) {
        if (g_pb_n >= PB_MAX && !PB_SPILL(d)) { g_pb_dropped++; return; }
        pb_quad *q = &g_pb[g_pb_n++];
        q->x0 = x0; q->y0 = y0; q->x1 = x1; q->y1 = y1;
        q->argb = (rgba >> 8) | (rgba << 24);
        q->t0 = q->t1 = 0;
        return;
    }
    u8 c[4] = {(u8)(rgba >> 8), (u8)(rgba >> 16), (u8)(rgba >> 24), (u8)rgba};
    float r[4] = {x0, y0, x1, y1};
    FillRect(d->drawer, d->ctx, r, c, -1);
}

/* Writes n quads as FillRect would: 16-byte vertices, 6 indices per quad from base. m (4x4 rows, may be 0) is the
 * context transform. Pure function, so the host test can render its output. */
static void pb_write(const pb_quad *q, u32 n, float *v, void *idx, int idx16, u32 base, const float *m)
{
    for (u32 k = 0; k < n; k++, q++) {
        float px[4] = {q->x0 + q->t0, q->x1 + q->t1, q->x0, q->x1}, py[4] = {q->y0, q->y0, q->y1, q->y1};
        for (int j = 0; j < 4; j++, v += 4) {
            float x = px[j], y = py[j], z = 1.0f;
            if (m) {
                float tx = x * m[0] + y * m[4] + z * m[8] + m[12];
                float ty = x * m[1] + y * m[5] + z * m[9] + m[13];
                float tz = x * m[2] + y * m[6] + z * m[10] + m[14];
                float tw = x * m[3] + y * m[7] + z * m[11] + m[15];
                float iw = tw != 0 ? 1.0f / tw : 0;
                x = tx * iw; y = ty * iw; z = tz * iw;
            }
            v[0] = x; v[1] = y; v[2] = z; ((u32 *)v)[3] = q->argb;
        }
        u32 b = base + 4 * k, t[6] = {b, b + 1, b + 3, b, b + 3, b + 2};
        for (int j = 0; j < 6; j++) {
            if (idx16) ((unsigned short *)idx)[6 * k + j] = (unsigned short)t[j];
            else ((u32 *)idx)[6 * k + j] = t[j];
        }
    }
}

typedef struct { float *v; void *i; u32 idx16, base, handle; } pb_out;
typedef int(THISCALL *fn_pb_layer)(void *lm, void *ctx, const float *rect, int one);
typedef void **(THISCALL *fn_pb_lookup)(void *mgr, void *format, void *material, int four);
typedef void(THISCALL *fn_pb_alloc)(void *batch, pb_out *out, u32 verts, u32 indices, u32 prim, int layer);
typedef void(THISCALL *fn_pb_commit)(void *batch, u32 handle);
typedef void(THISCALL *fn_pb_matrix)(void *ctx, float *m);
#define PbBatchManager  ((fn_ptr)0x010E2F90)
#define PbBatchLookup   ((fn_pb_lookup)0x010E3370)
#define PbContextMatrix ((fn_pb_matrix)0x0096DDF0)
#define PB_FORMAT       0x0200E298      /* untextured UI vertex format, as FillRect passes it */
#define PB_CHUNK        1024            /* quads per vertex allocation */
#define CTX_LAYERS      0x40
#define CTX_XFORM       0x30

static u32 g_pb_log_count;

static int obj_ptr(const void *p) { return (__SIZE_TYPE__)p >= 0x10000u; }
static int vt_ptr(const void *p) { return (__SIZE_TYPE__)p >= IMAGE_LO && (__SIZE_TYPE__)p < IMAGE_HI; }
/* A widget's own flags (+26: bit 0 shown, +27: bit 0 hidden by its parent), not those of its parents. */
static int widget_shown(const u8 *w) { return (w[0x26] & 1) && !(w[0x27] & 1); }

/* Clips the queued quads to the context's clip rectangle and sends them as one batch. Returns 0 when done, or the
 * number of the check that failed. */
static int pb_flush(pdraw *d)
{
    u32 n = 0;
    float u[4] = {1e30f, 1e30f, -1e30f, -1e30f};
    const float *clip = *(const float **)((u8 *)d->ctx + CTX_CLIP);
    if (!heap_ptr(clip)) clip = 0;
    for (u32 k = 0; k < g_pb_n; k++) {
        pb_quad q = g_pb[k];
        float xl = q.x0 + (q.t0 < 0 ? q.t0 : 0), xr = q.x1 + (q.t1 > 0 ? q.t1 : 0);
        if (clip && (q.t0 != 0 || q.t1 != 0)) {   /* trapezoids (labels only, which have no clip) aren't cut */
            if (xr <= clip[0] || xl >= clip[2] || q.y1 <= clip[1] || q.y0 >= clip[3]) continue;
        } else if (clip) {
            if (q.x0 < clip[0]) q.x0 = clip[0];
            if (q.y0 < clip[1]) q.y0 = clip[1];
            if (q.x1 > clip[2]) q.x1 = clip[2];
            if (q.y1 > clip[3]) q.y1 = clip[3];
            if (q.x0 >= q.x1 || q.y0 >= q.y1) continue;
            xl = q.x0; xr = q.x1;
        }
        if (xl < u[0]) u[0] = xl;
        if (q.y0 < u[1]) u[1] = q.y0;
        if (xr > u[2]) u[2] = xr;
        if (q.y1 > u[3]) u[3] = q.y1;
        g_pb[n++] = q;
    }
    g_pb_n = 0;
    if (!n) return 0;

    /* Engine objects may be static, and their vtables are always inside the exe image, so heap_ptr is the wrong check
     * here: obj_ptr only rejects null / low garbage, vt_ptr wants the image. Each failure has its own code (logged). */
    void *lm = *(void **)((u8 *)d->ctx + CTX_LAYERS);
    void *material = *(void **)((u8 *)d->drawer + 0xC);
    void *format = *(void **)PB_FORMAT;
    if (!obj_ptr(lm)) return 1;
    if (!vt_ptr(*(void **)lm)) return 2;
    if (!obj_ptr(material)) return 3;
    if (!obj_ptr(format)) return 4;
    int layer = ((fn_pb_layer)((*(void ***)lm)[0x28 / 4]))(lm, d->ctx, u, 1);
    void *mgr = PbBatchManager(lm);
    if (!obj_ptr(mgr)) return 5;
    void **entry = PbBatchLookup(mgr, format, material, 4);
    if (!obj_ptr(entry)) return 6;
    void *batch = *entry;
    if (!obj_ptr(batch)) return 7;
    if (!vt_ptr(*(void **)batch)) return 8;
    void **vt = *(void ***)batch;

    float m[16] __attribute__((aligned(16)));
    const float *mp = 0;
    if (*(void **)((u8 *)d->ctx + CTX_XFORM)) { PbContextMatrix(d->ctx, m); mp = m; }

    for (u32 k = 0; k < n; k += PB_CHUNK) {
        u32 c = n - k < PB_CHUNK ? n - k : PB_CHUNK;
        pb_out o = {0, 0, 0, 0, 0};
        ((fn_pb_alloc)vt[0])(batch, &o, 4 * c, 6 * c, 2, layer);
        if (g_pb_log_count < 3) {
            g_pb_log_count++;
            sbuf b = SBUF(160);
            sb_s(&b, "dui: panel batch: "); sb_i(&b, (int)c); sb_s(&b, " quads, layer "); sb_i(&b, layer);
            sb_s(&b, ", base "); sb_i(&b, (int)o.base); sb_s(&b, o.idx16 ? ", 16-bit" : ", 32-bit");
            sb_s(&b, " indices, transform "); sb_s(&b, mp ? "yes" : "no");
            sb_s(&b, (o.v && o.i) ? "\n" : ", ALLOCATION FAILED\n");
            log_s(b.b);
        }
        if (!obj_ptr(o.v) || !obj_ptr(o.i)) {
            /* Close the allocation anyway, as FillRect (0x10D7D28) and the LoS renderer always do: an allocation left
             * open could hold the batch for every later draw this frame. */
            ((fn_pb_commit)vt[2])(batch, o.handle);
            return 9;
        }
        pb_write(g_pb + k, c, o.v, o.i, o.idx16 != 0, o.base, mp);
        ((fn_pb_commit)vt[2])(batch, o.handle);
    }
    return 0;
}

static void pd_frame(pdraw *d, float x0, float y0, float x1, float y1, float t, u32 rgba)
{
    pd_rect(d, x0, y0, x1, y0 + t, rgba);
    pd_rect(d, x0, y1 - t, x1, y1, rgba);
    pd_rect(d, x0, y0 + t, x0 + t, y1 - t, rgba);
    pd_rect(d, x1 - t, y0 + t, x1, y1 - t, rgba);
}

#include "lib/panel_gdifont.h"

static const pf_size *pf_pick(float px)
{
    int p = (int)(px + 0.5f);
    if (p < PF_MIN_PX) p = PF_MIN_PX;
    if (p > PF_MAX_PX) {   /* the largest that is not wider than asked for */
        u32 k = GF_SIZES;
        while (k && g_pf_large[k-1].px > p) k--;
        if (k) return &g_pf_large[k-1];
        p = PF_MAX_PX;
    }
    return &g_pf_sizes[p - PF_MIN_PX];
}

static const pf_glyph *pf_glyph_for(const pf_size *f, char ch)
{
    int c = (u8)ch;
    if (c < PF_FIRST || c > PF_LAST) c = '?';
    return &f->g[c - PF_FIRST];
}

#include "lib/panel_glyphs.h"

/* Tabular figures: f with every digit as wide as its widest digit, each glyph centred in that width. Bombardier's
 * digits are proportional (a '1' is under half a '0'), so a live number drawn in f changes width as it counts and
 * jitters when centred or right-aligned; drawn in pf_num(f) its width depends on its digit count alone. Words are
 * unchanged, so names with digits (M1A1) stay in f. Built per size on first use, and again when the font in use
 * changes (the TTF bake swaps the tables). */
static pf_size g_pf_num[PF_NSIZES];
static pf_glyph g_pf_num_g[PF_NSIZES][PF_LAST - PF_FIRST + 1];
static const pf_glyph *g_pf_num_src[PF_NSIZES];

static const pf_size *pf_num(const pf_size *f)
{
    if (f >= g_pf_num && f < g_pf_num + PF_NSIZES) return f;
    int k = f->px > PF_MAX_PX ? PF_MAX_PX - PF_MIN_PX + 1 + (int)(f - g_pf_large) : f->px - PF_MIN_PX;
    if (k < 0 || k >= PF_NSIZES) return f;
    if (g_pf_num_src[k] != f->g) {
        pf_glyph *g = g_pf_num_g[k];
        unsigned short max = 0;
        for (int c = PF_FIRST; c <= PF_LAST; c++) g[c - PF_FIRST] = f->g[c - PF_FIRST];
        for (int c = '0'; c <= '9'; c++) if (g[c - PF_FIRST].adv16 > max) max = g[c - PF_FIRST].adv16;
        for (int c = '0'; c <= '9'; c++) {
            pf_glyph *o = &g[c - PF_FIRST];
            o->x = (signed char)(o->x + (max - o->adv16 + 16) / 32);   /* half the slack, to a whole pixel */
            o->adv16 = max;
        }
        g_pf_num[k] = *f;
        g_pf_num[k].g = g;
        g_pf_num_src[k] = f->g;
    }
    return &g_pf_num[k];
}

/* Draws s with its baseline at y; returns the pen position after the last glyph. */
static float pd_text(pdraw *d, const pf_size *f, float x, float y, const char *s, u32 rgba)
{
    u32 a = rgba & 0xFF, rgb = rgba & 0xFFFFFF00u;
    float base = snap(y);
    while (*s) {
        const u8 *row;
        const pf_glyph *g = pf_next(f, &s, &row);
        if (g->w && g->h) {
            float gx = snap(x) + g->x, gy = base + g->y;
            u32 stride = (g->w + 1u) / 2u;
            for (u32 j = 0; j < g->h; j++, row += stride) {
                u32 i, e = 0, q;
                while ((q = glyph_run(row, g->w, &i, &e)))
                    pd_rect(d, gx + i, gy + j, gx + e, gy + j + 1, rgb | (a * q / 15));
            }
        }
        x += g->adv16 / 16.0f;
    }
    return x;
}

/* Timing and one-off logging */
static long long g_pd_freq;
static u32 g_pd_frames, g_pd_us_sum, g_pd_us_max, g_pd_rects_last, g_pd_us_last;
static float g_pd_logged[5];
static u32 g_pd_log_count;

static void pd_log_geometry(const float *r, float s, const float *clip)
{
    if (g_pd_log_count >= 20) return;
    if (r[0] == g_pd_logged[0] && r[1] == g_pd_logged[1] && r[2] == g_pd_logged[2] && r[3] == g_pd_logged[3] &&
        s == g_pd_logged[4]) return;
    for (int i = 0; i < 4; i++) g_pd_logged[i] = r[i];
    g_pd_logged[4] = s;
    g_pd_log_count++;
    sbuf b = SBUF(160);
    sb_s(&b, "dui: panel rect "); sb_f(&b, r[0], 2); sb_s(&b, ","); sb_f(&b, r[1], 2); sb_s(&b, " - ");
    sb_f(&b, r[2], 2); sb_s(&b, ","); sb_f(&b, r[3], 2); sb_s(&b, " scale "); sb_f(&b, s, 2);
    if (clip) {
        sb_s(&b, " clip "); sb_f(&b, clip[0], 2); sb_s(&b, ","); sb_f(&b, clip[1], 2); sb_s(&b, " - ");
        sb_f(&b, clip[2], 2); sb_s(&b, ","); sb_f(&b, clip[3], 2);
    } else sb_s(&b, " clip none");
    sb_log(&b);
}

/* Sends what was queued. If a layout check fails, batching ends for the session, for every feature, and the result is 1:
 * the caller can draw again, now with one FillRect per rectangle. */
static int pd_submit(pdraw *d, const char *what)
{
    int fail = g_panel_batch ? pb_flush(d) : 0;
    if (!fail) return 0;
    /* 1-2 layer manager/vtable, 3 material, 4 format, 5 manager, 6-8 batch entry/vtable, 9 allocation */
    sbuf b = SBUF(160);
    sb_s(&b, "dui: "); sb_s(&b, what); sb_s(&b, " batch check "); sb_i(&b, fail);
    sb_s(&b, " failed, falling back to one FillRect per rectangle");
    sb_log(&b);
    g_panel_batch = 0; g_pb_n = 0;
    return 1;
}

#include "lib/panel_textures.h"
#include "panel_layout.h"
#ifndef PANEL_NO_GAME
#include "panel_model.h"
#include "lib/camera.h"

/* The 2D drawer behind a widget's style, and the style's UI scale (0 when it has none); 0 when either is unreadable.
 * textures: also the style's texture drawer, or 0. */
static void *pd_drawer(u8 *style, float *scale, void **textures)
{
    *scale = 0;
    u8 *r1 = readable(style, 8) ? *(u8 **)(style + 4) : 0;
    u8 *r2 = readable(r1, 0x10) ? *(u8 **)(r1 + 0xC) : 0;
    void *drawer = readable(r2, textures ? 0x2C : 0x14) ? *(void **)(r2 + 0x10) : 0;
    if (!readable(drawer, 0x10)) return 0;
    if (textures) *textures = *(void **)(r2 + 0x28);
    void *so = StyleObject(style);
    if (heap_ptr(so) && readable(so, 4)) *scale = ((fn_float)(**(void ***)so))(so);
    return drawer;
}
#else
static int pm_collect(const u8 *panel, pm_model *pm) { (void)panel; (void)pm; return 0; }
static void *pd_drawer(u8 *style, float *scale, void **textures) { (void)style; (void)textures; *scale = 0; return 0; }
static int install_panel_model(void) { return 1; }
static void camera_follow(void) {}
#endif

static pm_model g_pm;
#ifndef PANEL_NO_GAME
#include "panel_buttons.h"
#else
static void wb_relocate(u8 *panel) { (void)panel; }
static void install_panel_input(void) {}
#endif

/* Horizontal centre of the picture the game draws (camera.h). Not the window's:
 * "fullscreen windowed" stretches a smaller picture over the whole monitor. The vanilla rectangle's centre without it. */
static float pd_center_x(const float *rect)
{
#ifndef PANEL_NO_GAME
    u32 size[2];
    if (display_size(size)) {
        float cx = size[0] / 2.0f;
        if (cx > rect[0] - 2000 && cx < rect[2] + 2000) return cx;
    }
#endif
    return (rect[0] + rect[2]) / 2;
}

static void pd_draw_frame(void *panel, void *ctx)
{
    u8 *p = panel;
    if (!p[P_SHOWN] || !ctx) return;
    pf_load_once();
    float s;
    void *texture_drawer, *drawer = pd_drawer(*(u8 **)(p + P_STYLE), &s, &texture_drawer);
    if (!drawer || !(s > 0) || !(p[P_FLAGS] & 8)) return;
    if (s > 8) s = 8;

    const float *rect = (const float *)(p + P_RECT);
    const float *clip = *(const float **)((u8 *)ctx + CTX_CLIP);
    pd_log_geometry(rect, s, heap_ptr(clip) ? clip : 0);

    long long t0, t1;
    QueryPerformanceCounter(&t0);
    pdraw d = {drawer, ctx, s, 0, texture_drawer};
    g_pb_n = 0;
    g_pi_n = 0;
    g_pl_hits.shown = 0;
    if (pm_collect(p, &g_pm)) pd_panel(&d, pd_center_x(rect), rect[3], &g_pm);
    wb_relocate(p);
    pd_submit(&d, "panel");
    pi_flush(&d);
    QueryPerformanceCounter(&t1);

    u32 us = g_pd_freq ? (u32)((double)(t1 - t0) * 1000000.0 / (double)g_pd_freq) : 0;
    g_pd_us_last = us; g_pd_rects_last = d.rects;
    g_pd_us_sum += us; if (us > g_pd_us_max) g_pd_us_max = us;
    if (++g_pd_frames == 600) {
        sbuf b = SBUF(160);
        sb_s(&b, "dui: panel draw over 600 frames: avg "); sb_i(&b, (int)(g_pd_us_sum / 600));
        sb_s(&b, " us, max "); sb_i(&b, (int)g_pd_us_max); sb_s(&b, " us, "); sb_i(&b, (int)d.rects);
        sb_s(&b, " rects per frame"); sb_s(&b, g_panel_batch ? " (batched)" : " (FillRect each)");
        if (g_pb_dropped) { sb_s(&b, ", "); sb_i(&b, (int)g_pb_dropped); sb_s(&b, " dropped"); g_pb_dropped = 0; }
        sb_log(&b);
        g_pd_frames = g_pd_us_sum = g_pd_us_max = 0;
    }
}

/* The replacement draws nothing of the game's panel. If it has been switched off (fault_guard.h) the game's own
 * draw takes over; a frame in which it faults is left empty. */
static void THISCALL hk_panel_draw(void *panel, void *ctx)
{
    if (WG_FEATURE_OFF(WF_PANEL)) {
#ifndef PANEL_NO_GAME
        wb_release();
#endif
        orig_panel_draw(panel, ctx);
        return;
    }
    PanelUpdateFn(panel);
    camera_follow();
    WG_GUARD(WF_PANEL) { pd_draw_frame(panel, ctx); }
}

static void install_panel_redraw(void)
{
    if (!g_panel_redraw && !WG_FEATURE_OFF(WF_PANEL)) log_s("dui: panel redraw off in dui.ini\n");
    if (g_panel_redraw && !install_panel_model()) {
        log_s("dui: panel redraw disabled (no unit data)\n");
        g_panel_redraw = 0;
    }
    if (!g_panel_redraw) return;

    static const u8 b_draw[8] = {0x83, 0xEC, 0x1C, 0xA1, 0x18, 0x17, 0xDD, 0x01};  /* sub esp,0x1c; mov eax,[cookie] */
    /* What the hook repeats or relies on, checked inside the original Draw and its helpers. */
    static const u8 c_update[5] = {0xE8, 0x45, 0xC1, 0xFF, 0xFF};                 /* call 0x11E0040 */
    static const u8 c_shown[7] = {0x80, 0xBF, 0xDC, 0x00, 0x00, 0x00, 0x00};      /* cmp byte [edi+0xdc],0 */
    static const u8 c_style[6] = {0x8B, 0x8F, 0xC0, 0x00, 0x00, 0x00};            /* mov ecx,[edi+0xc0] */
    static const u8 c_chain[9] = {0x8B, 0x41, 0x04, 0x8B, 0x40, 0x0C, 0x8B, 0x68, 0x10}; /* drawer chain */
    static const u8 c_scale[13] = {0xE8, 0xB3, 0x8E, 0xF9, 0xFF, 0x8B, 0xC8, 0x8B, 0x10, 0x8B, 0x02, 0xFF, 0xD0};
    static const u8 c_flags[4] = {0xF6, 0x47, 0x26, 0x08};                        /* test byte [edi+0x26],8 */
    static const u8 c_rect[4] = {0x8D, 0x41, 0x14, 0xC3};                         /* 0x5A3840: lea eax,[ecx+0x14] */
    static const u8 c_fill[5] = {0xE9, 0x4B, 0x82, 0xFF, 0xFF};                   /* FillRect thunk */
    static const u8 c_clip[3] = {0x8B, 0x7A, 0x34};                               /* FillRect: clip = [ctx+0x34] */
    static const u8 c_style_obj[6] = {0x8B, 0x01, 0x85, 0xC0, 0x75, 0x09};        /* 0x117CDD0 */
    static const u8 c_layout[9] = {0x53, 0x56, 0x8B, 0xF1, 0xBB, 0xAC, 0xFF, 0xFF, 0xFF}; /* 0x10C4250 Layout(w) */
    /* FillRect body (0x10D792F..0x10D798C): layer, manager, format, material and allocation as pb_flush repeats them */
    static const u8 c_fill_body[] = {
        0x8B, 0x4A, 0x40, 0x8D, 0x75, 0xDC, 0x6A, 0x01, 0x56, 0x52, 0x8B, 0x01, 0x8B, 0x40, 0x28, 0xFF, 0xD0,
        0x89, 0x43, 0x14, 0x8B, 0x4D, 0xD8, 0x8B, 0x75, 0xA4, 0x8B, 0x3D, 0x98, 0xE2, 0x00, 0x02, 0x8B, 0x49,
        0x40, 0x8B, 0x76, 0x0C, 0xE8, 0x36, 0xB6, 0x00, 0x00, 0x6A, 0x04, 0x56, 0x57, 0x8B, 0xC8, 0xE8, 0x0B,
        0xBA, 0x00, 0x00, 0xC7, 0x45, 0xA8, 0x00, 0x00, 0x00, 0x00, 0xC7, 0x45, 0xC8, 0x00, 0x00, 0x00, 0x00,
        0x8B, 0x30, 0x85, 0xF6, 0x74, 0x4F, 0xFF, 0x73, 0x14, 0x8B, 0x06, 0x8D, 0x4D, 0x90, 0x6A, 0x02, 0x6A,
        0x06, 0x6A, 0x04, 0x51, 0x8B, 0xCE, 0xFF, 0x10};
    static const u8 c_mgr[6] = {0x51, 0x56, 0x8B, 0xF1, 0x8B, 0x46};               /* 0x10E2F90 */
    static const u8 c_lookup[5] = {0x83, 0xEC, 0x18, 0x53, 0x8B};                  /* 0x10E3370 */
    static const u8 c_vcol[12] = {0x89, 0x46, 0x3C, 0x89, 0x46, 0x2C, 0x89, 0x46, 0x1C, 0x89, 0x46, 0x0C}; /* stride 16 */
    static const u8 c_xform[24] = {0x83, 0x78, 0x30, 0x00, 0x0F, 0x84, 0x86, 0x02, 0x00, 0x00, 0x8D, 0x8D, 0x50,
                                   0xFF, 0xFF, 0xFF, 0x51, 0x8B, 0xC8, 0xE8, 0x4E, 0x63, 0x89, 0xFF};
    static const u8 c_commit[8] = {0x8B, 0x01, 0xFF, 0x75, 0xAC, 0xFF, 0x50, 0x08};   /* batch->vt[2](handle) */

    if (!bytes_match(PANEL_DRAW, b_draw, 8) || !bytes_match(0x11E3EF6, c_update, 5) ||
        !bytes_match(0x11E3EFB, c_shown, 7) || !bytes_match(0x11E3F08, c_style, 6) ||
        !bytes_match(0x11E3F0F, c_chain, 9) || !bytes_match(0x11E3F18, c_scale, 13) ||
        !bytes_match(0x11E3F37, c_flags, 4) || !bytes_match(0x5A3840, c_rect, 4) ||
        !bytes_match(0x10DF610, c_fill, 5) || !bytes_match(0x10DF6A0, c_clip, 3) ||
        !bytes_match(0x117CDD0, c_style_obj, 6) || !bytes_match(0x10C4250, c_layout, 9)) {
        log_s("dui: panel redraw disabled (expected WarGame3.exe build 131544)\n");
        g_panel_redraw = 0;     /* no draw hook: later installers must not treat the panel as on */
        return;
    }
    if (g_panel_batch && (!bytes_match(0x10D792F, c_fill_body, sizeof c_fill_body) ||
                          !bytes_match(0x10E2F90, c_mgr, 6) || !bytes_match(0x10E3370, c_lookup, 5) ||
                          !bytes_match(0x10D7A10, c_vcol, 12) || !bytes_match(0x10D7A8A, c_xform, 24) ||
                          !bytes_match(0x10D7D28, c_commit, 8))) {
        log_s("dui: panel batch path does not match this exe, using one FillRect per rectangle\n");
        g_panel_batch = 0;
    }
#ifndef PANEL_NO_GAME
    if (!install_panel_damage()) {
        g_panel_redraw = 0;
        g_patch_failed = 1; /* roll back the model hook staged earlier in this transaction */
        return;
    }
#endif
    QueryPerformanceFrequency(&g_pd_freq);
    hook_replace(PANEL_DRAW, b_draw, 8, (void *)hk_panel_draw, &orig_panel_draw);
    if (orig_panel_draw) {
        install_panel_textures();
        log_s(g_panel_batch ? "dui: panel redraw enabled (batched)\n"
                            : "dui: panel redraw enabled (one FillRect per rectangle)\n");
        install_panel_input();
    }
}

#endif
