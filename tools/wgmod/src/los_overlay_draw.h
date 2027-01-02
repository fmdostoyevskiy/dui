/* Render-side consumer. Included after the validated Fire Pos. mesh helpers.
 * Only copied coordinates/classifications and live render-owned resources are used. */
#ifndef WGMOD_LOS_OVERLAY_DRAW_H
#define WGMOD_LOS_OVERLAY_DRAW_H

static los_overlay_frame g_los_overlay_render;
static los_mesh_vertex g_los_overlay_vertices[64 * 4];
/* Held while this thread draws; the value is the owner's thread id (a registered lock word, fault_guard.h): a
 * guarded render block that faults releases the hold it took, and no other thread's. */
static volatile u32 g_los_overlay_render_busy;

static int los_render_enter(void) { return __sync_bool_compare_and_swap(&g_los_overlay_render_busy,0,GetCurrentThreadId()); }

static int los_overlay_flush(void *batch, u32 quads)
{
    long long start = los_profile_begin();
    u32 *vtable = (u32 *)(*(u32 *)batch);
    los_mesh_allocation allocation;
    memset(&allocation, 0, sizeof allocation);
    ((fn_los_mesh_allocate)vtable[0])(batch, &allocation, quads * 4, quads * 6, 0, 0);
    int valid = los_mesh_allocated(&allocation, quads * 4);
    if (valid) {
        memcpy((void *)allocation.vertices, g_los_overlay_vertices, quads * 4 * sizeof(los_mesh_vertex));
        for (u32 i = 0; i < quads; i++) los_mesh_quad_indices(&allocation, i);
    }
    ((fn_los_mesh_commit)vtable[2])(batch, allocation.handle);
    los_profile_end(start,&g_los_profile_render.submit_us,0);
    los_log_once(valid ? LOS_DIAG_SUBMITTED : LOS_DIAG_ALLOCATION,valid ?
        "dui: LOS mesh geometry submitted\n" : "dui: LOS waiting: mesh allocation missing buffers or index space\n");
    return valid;
}

/* Counts the quad just written to the vertex buffer, and sends the buffer when it is full. */
static int los_overlay_quad_added(void *batch, u32 *quads)
{
    (*quads)++;
    if (*quads < 64) return 1;
    *quads = 0;
    return los_overlay_flush(batch, 64);
}

static int los_overlay_add_quad(void *batch, const los_overlay_point *a, const los_overlay_point *b,
                                const los_overlay_point *c, const los_overlay_point *d, u32 colour, u32 *quads)
{
    const los_overlay_point *points[4] = {a,b,c,d};
    for (u32 i = 0; i < 4; i++) {
        const float *p = points[i]->position;
        los_mesh_point(&g_los_overlay_vertices[*quads * 4 + i], p[0], p[1], p[2] + 26, colour);
    }
    return los_overlay_quad_added(batch, quads);
}

#include "los_labels_draw.h"

/* ---- replaying the layers ---- */

/* The camera the UI thread last wrote (view.h); it can be a frame old, so chunks count as visible up to a third past the
 * screen's edge. Without a fresh one everything is drawn. */
#define LOS_CULL_MARGIN 1.35f
#define LOS_CULL_FRESH_MS 100
static int los_record_camera(float *m)
{
    if (!g_view_eye_set || GetTickCount()-g_view_eye_tick > LOS_CULL_FRESH_MS) return 0;
    for (u32 i = 0; i < 16; i++) m[i] = g_view_clip[i];
    return 1;
}

static int los_record_visible(const float *m, float box[2][3])
{
    u32 out[5] = {0,0,0,0,0};
    for (u32 i = 0; i < 8; i++) {
        float p[3] = {box[i & 1][0],box[i >> 1 & 1][1],box[i >> 2][2]+26};
        float x = p[0]*m[0]+p[1]*m[4]+p[2]*m[8]+m[12], y = p[0]*m[1]+p[1]*m[5]+p[2]*m[9]+m[13];
        float w = p[0]*m[3]+p[1]*m[7]+p[2]*m[11]+m[15], edge = w*LOS_CULL_MARGIN;
        out[0] += x > edge; out[1] += x < -edge; out[2] += y > edge; out[3] += y < -edge; out[4] += w <= 0;
    }
    for (u32 i = 0; i < 5; i++) if (out[i] == 8) return 0;   /* the whole box on the far side of one plane */
    return 1;
}

/* The card works out depth from 32-bit positions, off by more at a distance than the lines lie above the fill. So grid and
 * boundary are drawn a thousandth of the way nearer to the camera, and twice that: where they show stays the same. */
#define LOS_PULL .001f
static float los_pull(u32 pass, float *eye)
{
    if (pass == LOS_DRAW_FILL || !view_eye(eye,GetTickCount())) return 0;
    return pass == LOS_DRAW_GRID ? LOS_PULL : 2*LOS_PULL;
}
static void los_pulled(float *p, const float *eye, float pull)
{ if (pull > 0) for (u32 k = 0; k < 3; k++) p[k] += (eye[k]-p[k])*pull; }

static int los_line_replay(const los_layer *layer, void *batch, float part, int leaving);

/* part below 1: in the middle of a fade (los_fade_colour). */
static int los_layer_replay_faded(los_layer *layer, void *batch, float part, int leaving)
{
    if (layer->pass != LOS_DRAW_FILL) return los_line_replay(layer,batch,part,leaving);
    float camera[16], eye[3], pull = los_pull(layer->pass,eye);
    int cull = los_record_camera(camera);
    u32 white = los_layer_white(layer->pass);
    for (u32 at = 0; at < layer->chunks; at++) {
        los_record_chunk *c = &layer->chunk[at];
        if (cull && !los_record_visible(camera,c->box)) continue;
        u32 colour = part < 1 ? los_fade_colour(c->colour,part,leaving) : c->colour;
        if (!(colour >> 24)) continue;
        colour = los_layer_tint(colour,white);
        long long start = los_profile_begin();
        u32 *vtable = (u32 *)(*(u32 *)batch);
        los_mesh_allocation allocation;
        memset(&allocation,0,sizeof allocation);
        ((fn_los_mesh_allocate)vtable[0])(batch,&allocation,c->points,c->quads*6,0,0);
        int valid = los_mesh_allocated(&allocation,c->points);
        if (valid) {
            los_mesh_vertex *v = (los_mesh_vertex *)allocation.vertices;
            for (const los_record_point *p = &layer->point[c->point], *end = p+c->points; p < end; p++) {
                float at3[3] = {p->p[0],p->p[1],p->p[2]+26};
                los_pulled(at3,eye,pull);
                los_mesh_point(v++,at3[0],at3[1],at3[2],colour);
            }
            for (u32 i = 0; i < c->quads; i++) los_mesh_quad_corners(&allocation,i,layer->quad[c->quad+i]);
        }
        ((fn_los_mesh_commit)vtable[2])(batch,allocation.handle);
        los_profile_end(start,&g_los_profile_render.submit_us,&g_los_profile_render.batches);
        if (g_los_profile) g_los_profile_render.corners += c->points;
        los_log_once(valid ? LOS_DIAG_SUBMITTED : LOS_DIAG_ALLOCATION,valid ?
            "dui: LOS mesh geometry submitted\n" : "dui: LOS waiting: mesh allocation missing buffers or index space\n");
        if (!valid) return 0;
    }
    return 1;
}

static int los_layer_replay(los_layer *layer, void *batch) { return los_layer_replay_faded(layer,batch,1,0); }

#include "los_soft_draw.h"
#include "los_ribbon.h"

/* ---- what lies around the unit ---- */

/* Rings and the cursor's dot come with a new position only now and then. Between that they go along with what they lie around:
 * the moving picture's centre, or without one the unit's own way. */
static u32 g_los_way_id = 0xFFFFFFFFu;
static wg_glide g_los_way;
static void los_way_take(void)
{
    if (!__sync_bool_compare_and_swap(&g_los_way_exchange,0,1)) return;
    g_los_way_id = g_los_way_work.id; g_los_way = g_los_way_published;
    __sync_lock_release(&g_los_way_exchange);
}
static int los_way_near(const float *a, const float *b, float units)
{ float x = a[0]-b[0], y = a[1]-b[1]; return x*x+y*y <= units*units*GLIDE_JUMP*GLIDE_JUMP; }
/* centre: of what was worked out around unit id. Where that is shown instead, x and y; a far jump waits for the new ground. */
static void los_way_centre(u32 id, float units, float *centre)
{
    float at[3];
    long long now;
    if (id != g_los_way_id) return;
    QueryPerformanceCounter(&now);
    glide_at(&g_los_way,now,at);
    if (los_way_near(at,centre,units)) { centre[0] = at[0]; centre[1] = at[1]; }
}
static void los_overlay_centre(const los_overlay_frame *frame, float *centre)
{
    centre[0] = frame->header.origin[0]; centre[1] = frame->header.origin[1];
    if (g_los_soft.on) { centre[0] = g_los_soft.centre[0]; centre[1] = g_los_soft.centre[1]; }
    else if (!frame->header.mesh) { los_way_take(); los_way_centre(frame->header.shooter_id,frame->header.units_per_metre,centre); }
}

/* Heights, and radii that change, follow in about this time. */
#define LOS_EASE_MS 80.0f
static float los_ease_part(long long *last)
{
    long long now;
    QueryPerformanceCounter(&now);
    float part = (float)los_elapsed_us(*last,now)/1000/LOS_EASE_MS;
    *last = now;
    return part < 1 ? part : 1;
}

/* The ground at a place as the picture has it, or without one the frame, and how it slopes there. An engine sweep that is
 * not finished has only the points of larger cells. */
static int los_edge_ground(const los_overlay_frame *frame, float x, float y, float *z, float *slope)
{
    const los_overlay_header *h = g_los_soft.on ? &g_los_soft.header : &frame->header;
    const float *ground = g_los_soft.ground[g_los_soft.now];
    u32 width = h->cells+1, most = g_los_soft.on ? 1 : los_overlay_frame_stride(frame);
    float u = (x-h->grid[0])/h->step+(float)h->cells*.5f, v = (y-h->grid[1])/h->step+(float)h->cells*.5f;
    if (!(u >= 0 && v >= 0 && u < (float)h->cells && v < (float)h->cells)) return 0;
    for (u32 s = 1; s <= most; s *= 2) {
        u32 cx = (u32)u/s*s, cy = (u32)v/s*s, corner[4] = {cy*width+cx,cy*width+cx+s,(cy+s)*width+cx+s,(cy+s)*width+cx}, known = 0;
        float at[4], a = (u-(float)cx)/(float)s, b = (v-(float)cy)/(float)s;
        if (cx+s > h->cells || cy+s > h->cells) return 0;
        for (u32 i = 0; i < 4; i++) {
            at[i] = g_los_soft.on ? ground[corner[i]] : frame->points[corner[i]].position[2];
            known += g_los_soft.on ? at[i] < LOS_SOFT_NO_HEIGHT : los_overlay_surface(&frame->points[corner[i]]);
        }
        if (known < 4) continue;
        /* On the cell's two triangles, as the fill is drawn. */
        int first = a+b <= 1;
        float dx = first ? at[1]-at[0] : at[2]-at[3], dy = first ? at[3]-at[0] : at[2]-at[1];
        *z = first ? at[0]+dx*a+dy*b : at[2]-dx*(1-a)-dy*(1-b);
        slope[0] = dx/((float)s*h->step); slope[1] = dy/((float)s*h->step);
        return 1;
    }
    return 0;
}

/* Detached (cursor) observer: a small white dot with a dark rim at the shown
 * sweep's centre. While the mouse moves, the last finished sweep stays on
 * screen, so the cursor alone does not say where that sweep looks from. */
static int los_overlay_draw_marker(void *batch, const los_overlay_frame *frame, const float *shift, u32 *quads)
{
    const los_overlay_header *h = &frame->header;
    if (h->shooter_id != LOS_CURSOR_ID || h->marker[0].state != 1) return 1;
    static los_ribbon_row rim[LOS_MARKER_SEGMENTS+1];
    float middle = (1+LOS_MARKER_FILL)*.5f, radius = h->units_per_metre*LOS_MARKER_RADIUS;
    for (u32 i = 0; i < LOS_MARKER_SEGMENTS; i++) {
        /* Ring order: inner/outer at this angle, then at the next one. */
        los_overlay_point p[4];
        float slope[2];
        for (u32 k = 0; k < 4; k++) {
            const los_overlay_point *at = &h->marker[(i+k/2)%LOS_MARKER_SEGMENTS];
            float t = k & 1 ? middle : 0;      /* to under the middle of the rim */
            for (u32 axis = 0; axis < 3; axis++)
                p[k].position[axis] = h->origin[axis]+(at->position[axis]-h->origin[axis])*t+(axis < 2 ? shift[axis] : 0);
            /* Where it is shown, not where the newest sweep looked from: on a slope it sank into the ground. */
            if (g_los_soft.on) los_edge_ground(frame,p[k].position[0],p[k].position[1],&p[k].position[2],slope);
            p[k].position[2] += 26; /* above the fill, like the ring captions */
            p[k].state = 1;
        }
        if (!los_overlay_add_quad(batch,&p[0],&p[1],&p[2],&p[3],GP_ARGB(GP_TEXT_15),quads)) return 0;
    }
    if (*quads && !los_overlay_flush(batch,*quads)) return 0;
    *quads = 0;
    for (u32 i = 0; i <= LOS_MARKER_SEGMENTS; i++) {
        const float *at = h->marker[i%LOS_MARKER_SEGMENTS].position;
        los_ribbon_row *r = &rim[i];
        for (u32 axis = 0; axis < 3; axis++) r->at[axis] = h->origin[axis]+(at[axis]-h->origin[axis])*middle+(axis < 2 ? shift[axis] : 0);
        float slope[2];
        r->across[0] = (at[0]-h->origin[0])/radius; r->across[1] = (at[1]-h->origin[1])/radius;
        r->half = radius*(1-LOS_MARKER_FILL)*.5f; r->tilt = (at[2]-h->origin[2])/radius;
        if (g_los_soft.on && los_edge_ground(frame,r->at[0],r->at[1],&r->at[2],slope)) r->tilt = r->across[0]*slope[0]+r->across[1]*slope[1];
        r->at[2] += 26;
        r->pull = 0; r->colour = GP_ARGB(GP_BLOCK_4);
    }
    los_ribbon_begin(batch,h->units_per_metre);
    return los_ribbon(rim,LOS_MARKER_SEGMENTS+1,0) && los_soft_flush();
}

/* ---- where the sight range ends ---- */

/* A white line around all that was looked at, as wide as the boundary's: beyond it nothing is said about the ground. */
#define LOS_EDGE_PIECES 1440
static int los_overlay_draw_edge(void *batch, const los_overlay_frame *frame)
{
    static los_ribbon_row row[LOS_EDGE_PIECES+1];
    static float way[LOS_EDGE_PIECES+1][2];      /* this thread's own: los_overlay_ring_direction fills its table as it goes */
    if (!(way[0][0] > 0)) {
        float x = 1, y = 0;
        for (u32 i = 0; i < LOS_EDGE_PIECES; i++) {
            way[i][0] = x; way[i][1] = y;
            float to = x*.99999048f-y*.0043633093f, up = y*.99999048f+x*.0043633093f, scale = 1/wg_sqrt(to*to+up*up);   /* a quarter of a degree */
            x = to*scale; y = up*scale;
        }
        way[LOS_EDGE_PIECES][0] = 1;
    }
    const los_overlay_header *h = &frame->header;
    float radius = g_los_soft.on ? g_los_soft.radius : h->radius, centre[2];
    u32 n = 0, colour = 0xFF000000u | los_layer_white(LOS_DRAW_STROKE);
    if (!(radius > 0)) return 1;
    los_overlay_centre(frame,centre);
    los_ribbon_begin(batch,h->units_per_metre);
    for (u32 i = 0; i <= LOS_EDGE_PIECES; i++) {
        los_ribbon_row *r = &row[n];
        float z, slope[2];
        int shown = 1;
        for (u32 k = 0; k < 2; k++) {
            r->across[k] = way[i][k]; r->at[k] = centre[k]+r->across[k]*radius;
            if (h->bordered && (r->at[k] < h->border[0][k] || r->at[k] > h->border[1][k])) shown = 0;
        }
        if (shown && los_edge_ground(frame,r->at[0],r->at[1],&z,slope)) {
            r->at[2] = z+13; r->tilt = r->across[0]*slope[0]+r->across[1]*slope[1];
            r->half = LOS_STROKE*h->units_per_metre; r->pull = 2*LOS_PULL; r->colour = colour;
            n++;
            if (i < LOS_EDGE_PIECES) continue;
        }
        if (n > 1 && !los_ribbon(row,n,0)) return 0;
        n = 0;
    }
    return los_soft_flush();
}

/* ---- the render thread's own building ---- */

static los_build g_los_render_build;
#define LOS_RING_QUADS (LOS_OVERLAY_MAX_RINGS*LOS_OVERLAY_RING)
static los_record_point g_los_ring_point[LOS_RING_QUADS*4];
static u8 g_los_ring_quad[LOS_RING_QUADS][4];
static los_record_chunk g_los_ring_chunk[LOS_RING_QUADS/LOS_BATCH_QUADS+LOS_OVERLAY_MAX_RINGS];
static los_layer g_los_ring_layer = {g_los_ring_point,g_los_ring_quad,g_los_ring_chunk,LOS_RING_QUADS*4,LOS_RING_QUADS,
                                     sizeof g_los_ring_chunk/sizeof g_los_ring_chunk[0],0,0,0,0,0,LOS_DRAW_STROKE,0,0,0,{0}};   /* soft edges, as the boundary */
static u32 g_los_ring_sequence;

/* The ring layer's corners from the centre, as they should be and as they are shown. */
static struct { u32 points, rings, mode, id; long long last; float origin[2]; float target[LOS_RING_QUADS*4][3], shown[LOS_RING_QUADS*4][3]; } g_los_ring_ease;
static void los_rings_take(const los_overlay_frame *frame)
{
    const los_overlay_header *h = &frame->header;
    u32 n = g_los_ring_layer.points;
    int same = n == g_los_ring_ease.points && h->detection.count == g_los_ring_ease.rings && h->detection.mode == g_los_ring_ease.mode &&
        h->shooter_id == g_los_ring_ease.id && los_way_near(h->origin,g_los_ring_ease.origin,h->units_per_metre);
    memcpy(g_los_ring_ease.origin,h->origin,sizeof g_los_ring_ease.origin);
    g_los_ring_ease.points = n; g_los_ring_ease.rings = h->detection.count; g_los_ring_ease.mode = h->detection.mode; g_los_ring_ease.id = h->shooter_id;
    for (u32 i = 0; i < n; i++) for (u32 k = 0; k < 3; k++)
        g_los_ring_ease.target[i][k] = g_los_ring_point[i].p[k]-(k < 2 ? h->origin[k] : 0);
    if (!same) memcpy(g_los_ring_ease.shown,g_los_ring_ease.target,n*sizeof g_los_ring_ease.shown[0]);
}
static void los_rings_step(const float *centre)
{
    float part = los_ease_part(&g_los_ring_ease.last);
    for (u32 i = 0; i < g_los_ring_ease.points; i++) for (u32 k = 0; k < 3; k++) {
        float *at = &g_los_ring_ease.shown[i][k];
        *at += (g_los_ring_ease.target[i][k]-*at)*part;
        g_los_ring_point[i].p[k] = *at+(k < 2 ? centre[k] : 0);
    }
}

/* Builds the frame's layers unless the front set already is of them: with our own mesh the workers did. An engine sweep
 * that refines publishes ten times a second: while building is slow (large, hilly, closely gridded views), the last one is
 * shown a little longer, so it never takes more than about an eighth of the time. Another unit, mode or setting, and the
 * finished sweep, never wait. */
static void los_record_update(const los_overlay_frame *frame)
{
    los_record_set *set = &g_los_sets[g_los_set.front];
    los_record_key key = los_record_key_of(&frame->header,g_los_overlay_opacity,g_los_overlay_grid_metres), same = set->key;
    u32 now = GetTickCount();
    int overflow = 0, newer = same.sequence != key.sequence;
    u32 built = frame->header.geometry;
    for (u32 i = 0; i < LOS_LAYERS; i++) overflow |= set->layer[i].overflow;
    same.sequence = key.sequence;
    if (frame->header.soft) newer = 0;           /* there is nothing finished to build; the last finished mesh fades out */
    else if (!set->valid || memcmp(&same,&key,sizeof key) ||
        (newer && (overflow || frame->header.complete || now-set->tick >= set->cost_ms*8))) {
        long long start, end;
        QueryPerformanceCounter(&start);
        set->valid = 0;
        if (g_los_render_build.sequence != frame->header.sequence) los_overlay_cache_mesh(&g_los_render_build,frame);
        for (int pass = 0; pass < LOS_LAYERS; pass++) los_build_layer(&g_los_render_build,frame,pass,&key,&set->layer[pass],0);
        QueryPerformanceCounter(&end);
        set->key = key; set->tick = now; set->cost_ms = los_elapsed_us(start,end)/1000; set->valid = 1;
    }
    if (g_los_ring_sequence != built && (frame->header.soft || set->key.sequence == built)) {
        los_build_rings(frame,&g_los_ring_layer);
        los_rings_take(frame);
        g_los_ring_sequence = frame->header.geometry;
    }
}

static int los_render_layer(void *batch, const los_overlay_frame *frame, int pass)
{
    los_record_set *set = &g_los_sets[g_los_set.front];
    los_layer *layer = &set->layer[pass];
    /* The moving picture, or both while they change places. */
    float rest = g_los_soft.on ? g_los_soft.rest : 1;
    if (frame->header.soft && (layer->overflow || !set->valid)) rest = 0;
    if (rest < 1) {
        u32 one = pass == LOS_DRAW_STROKE ? 0xFF000000u : pass == LOS_DRAW_FILL ? los_contour_fill_colour(g_los_overlay_opacity) :
                  los_contour_grid_colour(g_los_overlay_opacity);
        float left = (float)(los_fade_colour(one,rest,1) >> 24)/(float)(one >> 24 ? one >> 24 : 1);
        return los_soft_draw(batch,pass,left) && (!(rest > 0) || layer->overflow || los_layer_replay_faded(layer,batch,rest,0));
    }
    if (!layer->overflow) return los_layer_replay(layer,batch);
    if (g_los_render_build.sequence != frame->header.sequence) los_overlay_cache_mesh(&g_los_render_build,frame);
    int drawn = los_build_layer(&g_los_render_build,frame,pass,&set->key,layer,batch) && los_layer_replay(layer,batch);
    layer->overflow = 1; layer->stream = 0;
    return drawn;
}

static void los_render_overlay(void *batch)
{
    if (!los_render_enter()) return;
    /* Never wait on simulation work or hold the exchange lock while submitting meshes.
     * A busy exchange (the producer copying a new sweep in, several MB at 512
     * cells, up to twenty times a second while moving) keeps this thread's own
     * previous copy: skipping the draw instead blinked the rings off. Stale or
     * foreign copies are still rejected below by observer, mode and age. */
    if (__sync_bool_compare_and_swap(&g_los_overlay_exchange, 0, 1)) {
        long long copy_start = los_profile_begin();
        const los_overlay_header *next = &g_los_overlay_published.header, *shown = &g_los_overlay_render.header;
        int newer = shown->sequence != next->sequence;
        if (newer) {
            int follows = next->active && shown->active && next->shooter_id == shown->shooter_id &&
                next->mesh == shown->mesh && next->detection.mode == shown->detection.mode;
            los_overlay_copy_frame(&g_los_overlay_render,&g_los_overlay_published);
            los_sets_take(&g_los_overlay_render.header);
            los_soft_take(&g_los_overlay_render,follows);
        } else g_los_overlay_render.header.tick = g_los_overlay_published.header.tick;
        /* Captions turn with the camera inside one sequence (los_overlay_follow_view). */
        if (g_los_overlay_render.header.active)
            memcpy(g_los_overlay_render.labels, g_los_overlay_published.labels, sizeof g_los_overlay_render.labels);
        __sync_lock_release(&g_los_overlay_exchange);
        los_profile_end(copy_start,&g_los_profile_render.copy_us,0);
    }
    const los_overlay_frame *frame = &g_los_overlay_render;
    u32 mode = los_input_mode();
    /* The cursor observer always sweeps in spotting mode (mesh only). */
    if (mode && frame->header.shooter_id == LOS_CURSOR_ID) mode = LOS_MODE_SPOTTING;
    if (!frame->header.active || frame->header.shooter_id != g_los_authorized_id ||
        frame->header.detection.mode != mode || GetTickCount() - frame->header.tick > 2000) goto done;
    u32 controls = los_controls_state();
    int mesh = (controls & LOS_CONTROL_MESH) && frame->header.mesh;
    int rings = (controls & (LOS_CONTROL_OPTICS | LOS_CONTROL_STEALTH)) != 0;
    los_log_once(LOS_DIAG_FRAME,"dui: LOS render received active frame\n");
    /* Rebuild outside the exchange lock. The quads kept are values of our own copied frame; no game resources or
     * pointers survive the render callback. */
    long long draw_start = los_profile_begin();
    u32 submit_before = g_los_profile_render.submit_us;
    u32 quads = 0;
    los_soft_step(frame);
    los_record_update(frame);
    if (mesh && g_los_soft.on && g_los_soft.rest < 1) {
        los_soft_survey();
        if (g_los_profile) g_los_profile_render.soft++;
    }
    if (!g_los_sets[g_los_set.front].layer[LOS_DRAW_FILL].quads && !g_los_ring_layer.quads &&
        frame->header.next >= los_overlay_ring_points(frame))
        los_log_once(LOS_DIAG_EMPTY,"dui: LOS waiting: sampled mesh contains no drawable surfaces\n");
    float centre[2], shift[2];
    los_overlay_centre(frame,centre);
    for (u32 i = 0; i < 2; i++) shift[i] = centre[i]-frame->header.origin[i];
    if (rings) los_rings_step(centre);
    /* Fill and rings, then grid, then stroke, so adjacent hidden faces cannot paint over the lines. */
    if (mesh && !los_render_layer(batch,frame,LOS_DRAW_FILL)) goto done;
    if (rings && !los_layer_replay(&g_los_ring_layer,batch)) goto done;
    if (mesh && (!los_render_layer(batch,frame,LOS_DRAW_GRID) || !los_render_layer(batch,frame,LOS_DRAW_STROKE))) goto done;
    /* The widest ring runs there too, in its own colour. */
    if (mesh && !(rings && frame->header.detection.count) && !los_overlay_draw_edge(batch,frame)) goto done;
    if (rings && !los_overlay_draw_labels(batch,frame,shift,&quads)) goto done;
    if (!los_overlay_draw_marker(batch,frame,shift,&quads)) goto done;
    if (quads) los_overlay_flush(batch,quads);
    u32 draw_us = los_profile_end(draw_start,0,&g_los_profile_render.chunks);
    u32 submit_us = g_los_profile_render.submit_us-submit_before;
    if (draw_us > g_los_profile_render.max_chunk_us) g_los_profile_render.max_chunk_us = draw_us;
    if (draw_us >= submit_us) g_los_profile_render.mesh_us += draw_us-submit_us;
    if (g_los_profile && GetTickCount()-g_los_profile_render_log_tick >= 1000) {
        los_profile_report("render",&g_los_profile_render,GetTickCount()-frame->header.started_tick,
                           &g_los_profile_render_log_tick);
        memset(&g_los_profile_render,0,sizeof g_los_profile_render);
    }
done:
    __sync_lock_release(&g_los_overlay_render_busy);
}

#endif
