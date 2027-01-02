/* Drawing on the HUD: rectangles, trapezoids and text, queued and sent to the game's renderer as one batch.
 * A draw hook makes a pdraw from pd_drawer(), draws with pd_rect / pd_text, and ends with pd_submit().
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
#ifndef WGMOD_DRAW_H
#define WGMOD_DRAW_H

#include "lib/game_palette.h"
#include "lib/util.h"
#include "lib/text.h"

#ifndef PF_FIRST
#include "lib/panel_font.h"
#endif
#ifndef GF_SIZES
#include "lib/ground_font.h"   /* the sizes past PF_MAX_PX */
#endif
#include "lib/pointers.h"
#include "lib/hud_config.h"

#define CTX_CLIP        0x34
typedef void(THISCALL *fn_panel_draw)(void *panel, void *ctx);
#define StyleObject     ((fn_ptr)0x0117CDD0)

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

/* Clips the queued quads to the context's clip rectangle and sends them as one batch. Returns 0 when done, or the
 * number of the check that failed. */
static int pb_flush(pdraw *d)
{
    u32 n = 0;
    float u[4] = {1e30f, 1e30f, -1e30f, -1e30f};
    const float *clip = *(const float **)((u8 *)d->ctx + CTX_CLIP);
    if (!mapped_ptr(clip, 16)) clip = 0;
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

#ifndef PANEL_NO_GAME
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
static void *pd_drawer(u8 *style, float *scale, void **textures) { (void)style; (void)textures; *scale = 0; return 0; }
#endif

#endif
