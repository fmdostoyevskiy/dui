/* Drawing on the ground: quads, soft edged lines and captions, sent through the line batch of the game's tactical
 * feedback. For the render thread, between gd_render_enter() and releasing its lock; values only, no game objects but
 * the batch. */
#ifndef WGMOD_WORLD_DRAW_H
#define WGMOD_WORLD_DRAW_H

#include "lib/timing.h"
#include "lib/world.h"
#include "lib/view.h"
#include "lib/game_palette.h"
#include "lib/hud_config.h"
#ifndef PF_FIRST
#include "lib/panel_font.h"     /* the HUD's font data, without any UI drawing */
#endif
#ifndef GF_SIZES
#include "lib/ground_font.h"    /* its sizes past PF_MAX_PX */
#endif
#include "lib/text.h"

/* What was sent, while on (the LoS profile). */
static struct { int on; u32 submit_us, batches, corners; } g_world_stats;
static long long world_stats_begin(void)
{
    long long start = 0;
    if (g_world_stats.on) QueryPerformanceCounter(&start);
    return start;
}
/* corners: of a batch to count, or 0. */
static void world_stats_end(long long start, u32 corners)
{
    if (!g_world_stats.on) return;
    long long end = 0;
    QueryPerformanceCounter(&end);
    g_world_stats.submit_us += elapsed_us(start,end);
    if (corners) { g_world_stats.batches++; g_world_stats.corners += corners; }
}

/* ---- the batch ---- */

typedef struct {
    float position[3];
    u32 colour;
    float u, v, extrude[2], width, dash;
} gd_mesh_vertex;
typedef struct {
    u32 vertices, indices, short_indices, base_vertex, handle;
} gd_mesh_allocation;
typedef void (THISCALL *fn_los_mesh_allocate)(void *, gd_mesh_allocation *, u32, u32, u32, u32);
typedef void (THISCALL *fn_los_mesh_commit)(void *, u32);
_Static_assert(sizeof(gd_mesh_vertex) == 0x28, "Fire Pos. vertex stride");
_Static_assert(sizeof(gd_mesh_allocation) == 0x14, "Fire Pos. allocation result");

/* The line shader (LoS.cg) adds a vertex's colour to the picture as light: the frame is linear until the end, when the post
 * processing raises it to 1/2.2, and nothing turns our colours into light first. So every channel came out far too bright,
 * and the darker ones the most: violet as lilac, blue as white. Its solid style also covers the ground by half at most.
 * With [los] true_colours the colour is turned into light here, and the vertex picks the shader's dashed style, held in the
 * middle of a dash: that one puts out colour and alpha as they are, blended as colour+ground*(1-alpha).
 * GD_LIGHT: how much light full brightness is. The exposure follows the scene and only the GPU knows it, so this is a
 * middle value; the map's own tint stays. White is left as it was: the grid and the boundary were tuned with it.
 * From DUI-karolcha-edition; notes: tools/re/los-notes.md, Colours. */
#define GD_LIGHT 0.3f
#define GD_TEXT_LIGHT 0.6f  /* captions: thin strokes on a dark plate, white ones too (the solid style all but loses their soft edges) */
#define GD_DASH_U 4387.5f   /* fract(2*U/13000-0.5) = 0.175, where a dash covers fully */
static int g_gd_text;       /* render thread: what is drawn now is a caption's glyphs (gd_overlay_label_glyph) */
static int gd_mesh_white(u32 argb) { return (argb >> 16 & 0xFF) >= 0xF0 && (argb >> 8 & 0xFF) >= 0xF0 && (argb & 0xFF) >= 0xF0; }
static u32 gd_mesh_light(u32 argb, float light)
{
    u32 a = argb >> 24, out = a << 24;
    for (u32 shift = 0; shift < 24; shift += 8) {
        float c = (float)(argb >> shift & 0xFF)/255;
        out |= (u32)(c*c*(.8f+.2f*c)*light*(float)a+.5f) << shift;      /* within 0.01 of c^2.2 */
    }
    return out;
}

static void gd_mesh_point(gd_mesh_vertex *vertex, float x, float y, float z, u32 colour)
{
    static const gd_mesh_vertex blank;
    *vertex = blank;                     /* stores, no call: there are a hundred thousand in a frame */
    vertex->position[0] = x; vertex->position[1] = y; vertex->position[2] = z;
    vertex->colour = colour;
    /* The line shader masks V outside its middle stripe and fades solid lines by
     * saturate(U / 13000). V=0 and U=0 each suppress the entire primitive, even with
     * nonzero vertex alpha. Use the stripe center and the fully faded-in distance.
     * Keep extrusion zero to preserve positions and width/dash zero for solid style. */
    vertex->u = 13000.0f;
    vertex->v = 0.5f;
    if (g_true_colours && (g_gd_text || !gd_mesh_white(colour))) {
        /* Most points have the colour of the one before. Render thread only. */
        static struct { u32 colour; int text; u32 light; } last;
        if (last.colour != colour || last.text != g_gd_text) {
            last.colour = colour; last.text = g_gd_text;
            last.light = gd_mesh_light(colour,g_gd_text ? GD_TEXT_LIGHT : GD_LIGHT);
        }
        vertex->colour = last.light;
        vertex->u = GD_DASH_U; vertex->width = 1;   /* the shader's style: 0 solid, 1 dashed */
    }
}

/* corner: where the quad's four corners are among the allocation's vertices. */
static void gd_mesh_quad_corners(const gd_mesh_allocation *allocation, u32 quad, const u8 *corner)
{
    u32 base = allocation->base_vertex, a = base+corner[0], b = base+corner[1], c = base+corner[2], d = base+corner[3];
    if (allocation->short_indices) {                            /* same winding as 1308F70 */
        unsigned short *out = (unsigned short *)allocation->indices+quad*6;
        out[0] = (unsigned short)a; out[1] = (unsigned short)d; out[2] = (unsigned short)b;
        out[3] = (unsigned short)a; out[4] = (unsigned short)c; out[5] = (unsigned short)d;
    } else {
        u32 *out = (u32 *)allocation->indices+quad*6;
        out[0] = a; out[1] = d; out[2] = b; out[3] = a; out[4] = c; out[5] = d;
    }
}

static void gd_mesh_quad_indices(const gd_mesh_allocation *allocation, u32 quad)   /* each with corners of its own; 64 at most */
{
    u8 first = (u8)(quad*4), corner[4] = {first,(u8)(first+1),(u8)(first+2),(u8)(first+3)};
    gd_mesh_quad_corners(allocation,quad,corner);
}

static int gd_mesh_allocated(const gd_mesh_allocation *allocation, u32 vertices)
{
    return allocation->vertices && allocation->indices &&
        (!allocation->short_indices || allocation->base_vertex <= 65536u - vertices);
}

#define GD_BATCH_QUADS 64        /* quads per engine allocation */
#define GD_SOFT_POINTS 256       /* corners per allocation of soft edged pieces */
static gd_mesh_vertex g_gd_overlay_vertices[64 * 4];
/* Held while this thread draws; the value is the owner's thread id (a registered lock word, fault_guard.h): a
 * guarded render block that faults releases the hold it took, and no other thread's. */
static volatile u32 g_gd_overlay_render_busy;

static int gd_render_enter(void) { return __sync_bool_compare_and_swap(&g_gd_overlay_render_busy,0,GetCurrentThreadId()); }

static int gd_overlay_flush(void *batch, u32 quads)
{
    long long start = world_stats_begin();
    u32 *vtable = (u32 *)(*(u32 *)batch);
    gd_mesh_allocation allocation;
    memset(&allocation, 0, sizeof allocation);
    ((fn_los_mesh_allocate)vtable[0])(batch, &allocation, quads * 4, quads * 6, 0, 0);
    int valid = gd_mesh_allocated(&allocation, quads * 4);
    if (valid) {
        memcpy((void *)allocation.vertices, g_gd_overlay_vertices, quads * 4 * sizeof(gd_mesh_vertex));
        for (u32 i = 0; i < quads; i++) gd_mesh_quad_indices(&allocation, i);
    }
    ((fn_los_mesh_commit)vtable[2])(batch, allocation.handle);
    world_stats_end(start,0);
    return valid;
}

/* Counts the quad just written to the vertex buffer, and sends the buffer when it is full. */
static int gd_overlay_quad_added(void *batch, u32 *quads)
{
    (*quads)++;
    if (*quads < 64) return 1;
    *quads = 0;
    return gd_overlay_flush(batch, 64);
}

static int gd_overlay_add_quad(void *batch, const world_overlay_point *a, const world_overlay_point *b,
                                const world_overlay_point *c, const world_overlay_point *d, u32 colour, u32 *quads)
{
    const world_overlay_point *points[4] = {a,b,c,d};
    for (u32 i = 0; i < 4; i++) {
        const float *p = points[i]->position;
        gd_mesh_point(&g_gd_overlay_vertices[*quads * 4 + i], p[0], p[1], p[2] + 26, colour);
    }
    return gd_overlay_quad_added(batch, quads);
}

/* ---- the camera ---- */

/* The camera the UI thread last wrote (view.h); it can be a frame old, so chunks count as visible up to a third past the
 * screen's edge. Without a fresh one everything is drawn. */
#define GD_CULL_MARGIN 1.35f
#define GD_CULL_FRESH_MS 100
static int gd_record_camera(float *m)
{
    if (!g_view_eye_set || GetTickCount()-g_view_eye_tick > GD_CULL_FRESH_MS) return 0;
    for (u32 i = 0; i < 16; i++) m[i] = g_view_clip[i];
    return 1;
}

static int gd_record_visible(const float *m, float box[2][3])
{
    u32 out[5] = {0,0,0,0,0};
    for (u32 i = 0; i < 8; i++) {
        float p[3] = {box[i & 1][0],box[i >> 1 & 1][1],box[i >> 2][2]+26};
        float x = p[0]*m[0]+p[1]*m[4]+p[2]*m[8]+m[12], y = p[0]*m[1]+p[1]*m[5]+p[2]*m[9]+m[13];
        float w = p[0]*m[3]+p[1]*m[7]+p[2]*m[11]+m[15], edge = w*GD_CULL_MARGIN;
        out[0] += x > edge; out[1] += x < -edge; out[2] += y > edge; out[3] += y < -edge; out[4] += w <= 0;
    }
    for (u32 i = 0; i < 5; i++) if (out[i] == 8) return 0;   /* the whole box on the far side of one plane */
    return 1;
}

static void gd_pulled(float *p, const float *eye, float pull)
{ if (pull > 0) for (u32 k = 0; k < 3; k++) p[k] += (eye[k]-p[k])*pull; }

/* ---- captions ---- */

#define GD_OVERLAY_LABEL_HEIGHT 26
static int gd_overlay_surface(const world_overlay_point *point)
{ return point->state == 1 || point->state == 2; }
static float gd_overlay_label_width(const char *text)
{
    float width = 6;
    for (; *text; text++)
        if ((u8)*text >= PF_FIRST && (u8)*text <= PF_LAST) width += pf_sizes[14-PF_MIN_PX].g[(u8)*text-PF_FIRST].adv16/16.0f;
    return width;
}

static int gd_overlay_label_rect(void *batch, const world_overlay_point *corners,
                                  float width, float x0, float y0, float x1, float y1,
                                  u32 colour, float lift, u32 *quads)
{
    world_overlay_point points[4];
    for (u32 i = 0; i < 4; i++) {
        /* Glyph rows run toward world +v (corners 1/3); the engine's ground plane
         * is mirrored relative to text space, so top-of-text maps to v = 0. Taking
         * y1 for odd corners keeps the vertex winding the same as before. */
        float u = (i >= 2 ? x1 : x0)/width, v = (i & 1 ? y1 : y0)/GD_OVERLAY_LABEL_HEIGHT;
        for (u32 axis = 0; axis < 3; axis++)
            points[i].position[axis] =
                (corners[0].position[axis]*(1-u)+corners[2].position[axis]*u)*(1-v)+
                (corners[1].position[axis]*(1-u)+corners[3].position[axis]*u)*v;
        points[i].position[2] += lift;
        points[i].state = 1;
    }
    return gd_overlay_add_quad(batch,&points[0],&points[1],&points[2],&points[3],colour,quads);
}

/* One glyph with the pen and baseline in the caption's layout units, k of them to a pixel of its font. */
static int gd_overlay_label_glyph(void *batch, const world_overlay_point *corners, float width,
                                   const pf_glyph *glyph, const u8 *data, float pen, float baseline, float k,
                                   u32 rgb, float lift, u32 *quads)
{
    float left = pen+glyph->x*k, top = baseline+glyph->y*k;
    int drawn = 1;
    g_gd_text = 1;
    for (u32 y = 0; y < glyph->h && drawn; y++) {
        const u8 *row = data+glyph->off+y*((glyph->w+1u)/2);
        u32 from, to = 0, coverage;
        while (drawn && (coverage = glyph_run(row,glyph->w,&from,&to)))
            drawn = gd_overlay_label_rect(batch,corners,width,left+from*k,top+y*k,left+to*k,top+(y+1)*k,
                    ((coverage*17) << 24) | rgb,lift,quads);
    }
    g_gd_text = 0;
    return drawn;
}

/* The font size a caption is drawn at, for a caption that shows `scale` screen pixels per layout unit (the layout
 * is the 14 px font's, gd_overlay_label_width): the baked size nearest 14*scale, so one glyph pixel covers about
 * one screen pixel instead of a 14 px glyph magnified into soft blocks. Below 8 px the 8 px font, past the largest
 * baked size that one (magnified, as before). No scale known (0): the 14 px font, as before. */
static const pf_size *gd_caption_font(float scale, const u8 **data)
{
    float want = 14*scale;
    *data = pf_data;
    if (!(want > 0 && want < 1e6f)) return &pf_sizes[14-PF_MIN_PX];
    if (want < PF_MAX_PX+.5f) {
        int px = want < PF_MIN_PX ? PF_MIN_PX : (int)(want+.5f);
        return &pf_sizes[px-PF_MIN_PX];
    }
    /* Nearest by ratio: from 28 px up the baked sizes run about 1.15x apart (ground_font.h). */
    const pf_size *best = &pf_sizes[PF_MAX_PX-PF_MIN_PX];
    float best_off = want/PF_MAX_PX;
    for (u32 i = 0; i < GF_SIZES; i++) {
        float off = want > gf_sizes[i].px ? want/gf_sizes[i].px : gf_sizes[i].px/want;
        if (off < best_off) { best_off = off; best = &gf_sizes[i]; *data = gf_data; }
    }
    return best;
}

/* Screen pixels per layout unit of a caption on its four corners (0/1 left, 2/3 right, odd at the bottom): the geometric mean of its width's and its height's scales, which part as the ground tilts away from the
 * camera. 0 without a recent camera snapshot (view.h). */
static float gd_caption_scale(const world_overlay_point *c, float width, u32 now)
{
    float across = view_screen_distance(c[0].position,c[2].position,now)+
                   view_screen_distance(c[1].position,c[3].position,now);
    float down = view_screen_distance(c[0].position,c[1].position,now)+
                 view_screen_distance(c[2].position,c[3].position,now);
    if (!(across > 0 && down > 0)) return 0;
    return wg_sqrt(across/(2*width)*(down/(2*GD_OVERLAY_LABEL_HEIGHT)));
}

/* One caption on its four ground corners: the plate (ARGB), then the text; colour[i] picks rgb[] per character, or 0 for rgb[0]
 * throughout. The plate and the text's place keep the 14 px layout; the glyphs come from the size the caption shows at, scaled
 * into that layout and centred on it, so the plate fits whichever size is drawn. lift raises it over what it lies on. */
static int gd_caption(void *batch, const world_overlay_point *corners, const char *text, const u8 *colour, const u32 *rgb,
                      u32 plate, float lift, u32 now, u32 *quads)
{
    float width = gd_overlay_label_width(text);
    if (!gd_overlay_label_rect(batch,corners,width,0,0,width,GD_OVERLAY_LABEL_HEIGHT,plate,lift,quads)) return 0;
    const u8 *data;
    const pf_size *font = gd_caption_font(gd_caption_scale(corners,width,now),&data);
    float k = 14.0f/font->px, advance = 0;
    for (u32 i = 0; text[i]; i++) {
        u8 ch = (u8)text[i];
        if (ch >= PF_FIRST && ch <= PF_LAST) advance += font->g[ch-PF_FIRST].adv16/16.0f;
    }
    float pen = 3+(width-6-advance*k)/2, baseline = 3+pf_sizes[14-PF_MIN_PX].ascent;
    for (u32 i = 0; text[i]; i++) {
        u8 ch = (u8)text[i];
        if (ch < PF_FIRST || ch > PF_LAST) continue;
        const pf_glyph *glyph = &font->g[ch-PF_FIRST];
        if (!gd_overlay_label_glyph(batch,corners,width,glyph,data,pen,baseline,k,
                rgb[colour && colour[i] < 3 ? colour[i] : 0] & 0xFFFFFF,lift+26,quads)) return 0;
        pen += glyph->adv16/16.0f*k;
    }
    return 1;
}

/* A caption in one colour on the dark plate, once all its corners are known. */
static int gd_overlay_draw_label(void *batch, const world_overlay_point *corners, const char *text, u32 rgb, u32 *quads)
{
    for (u32 i = 0; i < 4; i++) if (!gd_overlay_surface(&corners[i])) return 1;
    return gd_caption(batch,corners,text,0,&rgb,GP_ARGB(GP_BLOCK_4),0,GetTickCount(),quads);
}

/* ---- soft edges ---- */

static u32 gd_layer_tint(u32 colour, u32 white) { return (colour & 0xFFFFFF) == 0xFFFFFF ? (colour & 0xFF000000u) | white : colour; }
/* On its way into the batch. */
static struct {
    void *batch; const float *camera;
    float eye[3], pull;                  /* gd_pulled */
    u32 white;                           /* what white stands for */
    u32 points, quads, flushes;
    float at[GD_SOFT_POINTS][3]; u32 colour[GD_SOFT_POINTS];
    u8 quad[GD_BATCH_QUADS][4];
} g_gd_soft_out;

static int gd_soft_flush(void)
{
    u32 points = g_gd_soft_out.points, quads = g_gd_soft_out.quads;
    g_gd_soft_out.points = g_gd_soft_out.quads = 0; g_gd_soft_out.flushes++;
    if (!quads) return 1;
    long long start = world_stats_begin();
    void *batch = g_gd_soft_out.batch;
    u32 *vtable = (u32 *)(*(u32 *)batch);
    gd_mesh_allocation allocation;
    memset(&allocation,0,sizeof allocation);
    ((fn_los_mesh_allocate)vtable[0])(batch,&allocation,points,quads*6,0,0);
    int valid = gd_mesh_allocated(&allocation,points);
    if (valid) {
        gd_mesh_vertex *v = (gd_mesh_vertex *)allocation.vertices;
        for (u32 i = 0; i < points; i++) {
            float p[3] = {g_gd_soft_out.at[i][0],g_gd_soft_out.at[i][1],g_gd_soft_out.at[i][2]+26};
            gd_pulled(p,g_gd_soft_out.eye,g_gd_soft_out.pull);
            gd_mesh_point(v++,p[0],p[1],p[2],gd_layer_tint(g_gd_soft_out.colour[i],g_gd_soft_out.white));
        }
        for (u32 i = 0; i < quads; i++) gd_mesh_quad_corners(&allocation,i,g_gd_soft_out.quad[i]);
    }
    ((fn_los_mesh_commit)vtable[2])(batch,allocation.handle);
    world_stats_end(start,points);
    return valid;
}
static int gd_soft_room(u32 points, u32 quads)
{ return g_gd_soft_out.points+points <= GD_SOFT_POINTS && g_gd_soft_out.quads+quads <= GD_BATCH_QUADS ? 1 : gd_soft_flush(); }

/* camera: gd_record_camera's, or 0. Then points and quads, each after gd_soft_room, and gd_soft_flush. */
static void world_soft_begin(void *batch, const float *camera)
{
    g_gd_soft_out.batch = batch; g_gd_soft_out.points = g_gd_soft_out.quads = 0; g_gd_soft_out.camera = camera;
    g_gd_soft_out.pull = 0; g_gd_soft_out.white = 0xFFFFFF;
}

static u32 world_soft_point(float x, float y, float z, u32 colour)
{
    u32 i = g_gd_soft_out.points++;
    float *p = g_gd_soft_out.at[i];
    p[0] = x; p[1] = y; p[2] = z;
    g_gd_soft_out.colour[i] = colour;
    return i;
}
static void gd_soft_quad(u32 a, u32 b, u32 c, u32 d)
{
    u8 *q = g_gd_soft_out.quad[g_gd_soft_out.quads++];
    q[0] = (u8)a; q[1] = (u8)b; q[2] = (u8)c; q[3] = (u8)d;
}


/* A grid line is two metres wide and the boundary four, often less than a pixel. With hard edges it then shows only where it happens to meet a
 * pixel's middle, and while the camera moves it breaks up and flickers. So its edges are soft, a pixel of this screen wide
 * in all, and a line thinner than that is as much fainter: it looks the same wherever between the pixels it runs. */
#define GD_LINE_FAINTEST .5f
#define GD_LINE_PIXEL_MAX 40.0f         /* metres; a pixel is more only for lines seen along the ground */
static struct { const float *m; float half[2]; } g_gd_line_view;
static void gd_line_view(const float *camera)
{
    float w = g_view_screen[0], h = g_view_screen[1];
    g_gd_line_view.m = camera;
    g_gd_line_view.half[0] = w > 0 && h > 0 ? w*.5f : 960; g_gd_line_view.half[1] = w > 0 && h > 0 ? h*.5f : 540;
}
/* How far on the ground a pixel reaches across a line, at p; nx, ny: straight across it, of length 1. 0: not known, or
 * behind the camera. */
static float gd_line_pixel_across(const float *p, float nx, float ny, float most)
{
    const float *m = g_gd_line_view.m;
    if (!m) return 0;
    float c[4], d[2][2];
    for (u32 i = 0; i < 4; i++) c[i] = p[0]*m[i]+p[1]*m[4+i]+p[2]*m[8+i]+m[12+i];
    if (!(c[3] > 1e-6f)) return 0;
    for (u32 k = 0; k < 2; k++) for (u32 i = 0; i < 2; i++)
        d[k][i] = (m[k*4+i]-c[i]/c[3]*m[k*4+3])/c[3]*g_gd_line_view.half[i];
    float across[2], along[2];
    for (u32 i = 0; i < 2; i++) { across[i] = d[0][i]*nx+d[1][i]*ny; along[i] = d[1][i]*nx-d[0][i]*ny; }
    float area = across[0]*along[1]-across[1]*along[0], length = wg_sqrt(along[0]*along[0]+along[1]*along[1]);
    if (area < 0) area = -area;
    return area*most > length ? length/area : most;
}
/* The same across a line of constant coordinate axis. */
static float gd_line_pixel(const float *p, u32 axis, float most) { return gd_line_pixel_across(p,axis ? 0 : 1,axis ? 1 : 0,most); }
/* The points across a line: how far off its middle the outer, clear ones and the inner ones are, and how strong those. */
typedef struct { float outer, inner, part; } gd_line_edge;
static gd_line_edge gd_line_edge_of(float half, float pixel)
{
    gd_line_edge e = {half+pixel*.5f,half-pixel*.5f,1};
    if (e.inner > 0) return e;
    e.outer = pixel; e.inner = 0; e.part = 2*half/pixel;
    if (e.part < GD_LINE_FAINTEST) e.part = GD_LINE_FAINTEST;
    return e;
}
/* How many points that makes: three with the middle one shared, or four. Two, a plain ribbon, when the camera is not known. */
static u32 gd_line_points(const float *pixel, float half0, float half1)
{ return !(pixel[0] > 0) && !(pixel[1] > 0) ? 2 : pixel[0] >= 2*half0 && pixel[1] >= 2*half1 ? 3 : 4; }
static float gd_line_off(const gd_line_edge *e, u32 points, u32 i)
{ return i == 0 ? -e->outer : i+1 == points ? e->outer : i == 1 ? -e->inner : e->inner; }
static int gd_line_clear(u32 points, u32 i) { return points > 2 && (i == 0 || i+1 == points); }
/* Strips between two rows of them. axis: see gd_line_pixel. */
static void gd_line_quads(u32 from, u32 to, u32 points, u32 axis)
{
    for (u32 i = 0; i+1 < points; i++) {
        if (axis) gd_soft_quad(to+i+1,from+i+1,to+i,from+i); else gd_soft_quad(to+i,from+i,to+i+1,from+i+1);
    }
}

/* ---- ribbons ---- */

/* Ribbons on the ground with soft edges: order lines, arrowheads, circles,
 * artillery rings, weapon ranges. Their hard edges showed as steps, and crawled as the camera moved. */
/* A place along a ribbon: across is of length 1 and to the right of the way, tilt how much the ground rises
 * that way; pull: the share of its distance to the camera
 * it is drawn nearer. */
typedef struct { float at[3], across[2], half, tilt, pull; u32 colour; } gd_ribbon_row;
enum { GD_RIBBON_START = 1, GD_RIBBON_END = 2 };      /* these ends are soft too */
static struct { float camera[16], eye[3], most; } g_gd_ribbon;

/* Then gd_ribbon as often as wanted, and gd_soft_flush. */
static void gd_ribbon_begin(void *batch, float units)
{
    int known = gd_record_camera(g_gd_ribbon.camera);
    world_soft_begin(batch,known ? g_gd_ribbon.camera : 0);      /* no pull of its own, and white is white */
    gd_line_view(g_gd_soft_out.camera);
    if (!view_eye(g_gd_ribbon.eye,GetTickCount())) g_gd_ribbon.eye[0] = 2e9f;
    g_gd_ribbon.most = units*GD_LINE_PIXEL_MAX;
}

/* Both ends beyond the same side of the screen. */
static int gd_ribbon_unseen(const float *m, const float *a, const float *b)
{
    u32 out[2];
    for (u32 k = 0; k < 2; k++) {
        const float *p = k ? b : a;
        float x = p[0]*m[0]+p[1]*m[4]+p[2]*m[8]+m[12], y = p[0]*m[1]+p[1]*m[5]+p[2]*m[9]+m[13];
        float w = p[0]*m[3]+p[1]*m[7]+p[2]*m[11]+m[15], edge = w*GD_CULL_MARGIN;
        out[k] = (u32)(x > edge) | (u32)(x < -edge) << 1 | (u32)(y > edge) << 2 | (u32)(y < -edge) << 3 | (u32)(w <= 0) << 4;
    }
    return (out[0] & out[1]) != 0;
}

/* The row's points into the batch; clear: as the far side of a soft end, moved by dx, dy. */
static u32 gd_ribbon_points(const gd_ribbon_row *r, u32 points, int clear, float dx, float dy)
{
    u32 first = g_gd_soft_out.points, rgb = r->colour & 0xFFFFFF;
    gd_line_edge e = {r->half,r->half,1};
    if (points == 4) {
        float pixel = gd_line_pixel_across(r->at,r->across[0],r->across[1],g_gd_ribbon.most);
        if (r->half > 0) e = gd_line_edge_of(r->half,pixel);
        else { e.outer = pixel*.5f; e.inner = 0; }      /* an arrowhead's point */
    }
    u32 full = clear ? rgb : (u32)((float)(r->colour >> 24)*e.part+.5f) << 24 | rgb;
    for (u32 i = 0; i < points; i++) {
        float off = gd_line_off(&e,points,i);
        float v[3] = {r->at[0]+dx+r->across[0]*off,r->at[1]+dy+r->across[1]*off,r->at[2]+r->tilt*off+26};
        if (g_gd_ribbon.eye[0] < 1e9f) gd_pulled(v,g_gd_ribbon.eye,r->pull);
        world_soft_point(v[0],v[1],v[2]-26,gd_line_clear(points,i) ? rgb : full);
    }
    return first;
}

static int gd_ribbon(const gd_ribbon_row *r, u32 n, u32 caps)
{
    const float *m = g_gd_soft_out.camera;
    u32 points = m ? 4 : 2, last = 0, flushes = 0;
    int joined = 0;
    for (u32 i = 0; i+1 < n; i++) {
        if (m && gd_ribbon_unseen(m,r[i].at,r[i+1].at)) { joined = 0; continue; }
        if (!gd_soft_room(points*4,(points-1)*3)) return 0;
        if (flushes != g_gd_soft_out.flushes) joined = 0;
        u32 from = joined ? last : gd_ribbon_points(&r[i],points,0,0,0);
        float dx = r[i+1].at[0]-r[i].at[0], dy = r[i+1].at[1]-r[i].at[1], length = wg_sqrt(dx*dx+dy*dy);
        int start = m && !i && (caps & GD_RIBBON_START), end = m && i+2 == n && (caps & GD_RIBBON_END);
        if (!(length > 1e-3f)) start = end = 0; else { dx /= length; dy /= length; }
        if (start) {
            float pixel = gd_line_pixel_across(r[i].at,dx,dy,g_gd_ribbon.most);
            gd_line_quads(gd_ribbon_points(&r[i],points,1,-dx*pixel,-dy*pixel),from,points,0);
        }
        last = gd_ribbon_points(&r[i+1],points,0,0,0);
        gd_line_quads(from,last,points,0);
        if (end) {
            float pixel = gd_line_pixel_across(r[i+1].at,dx,dy,g_gd_ribbon.most);
            gd_line_quads(last,gd_ribbon_points(&r[i+1],points,1,dx*pixel,dy*pixel),points,0);
        }
        joined = 1; flushes = g_gd_soft_out.flushes;
    }
    return 1;
}

/* The row a pair of points stands for, left and right of the way. */
static void gd_ribbon_pair(gd_ribbon_row *r, const world_overlay_point *p, u32 colour, float pull)
{
    float x = p[1].position[0]-p[0].position[0], y = p[1].position[1]-p[0].position[1], width = wg_sqrt(x*x+y*y);
    for (u32 k = 0; k < 3; k++) r->at[k] = (p[0].position[k]+p[1].position[k])*.5f;
    r->across[0] = width > 0 ? x/width : 0; r->across[1] = width > 0 ? y/width : 0;
    r->tilt = width > 0 ? (p[1].position[2]-p[0].position[2])/width : 0;
    r->half = width*.5f; r->pull = pull; r->colour = colour;
}

#endif
