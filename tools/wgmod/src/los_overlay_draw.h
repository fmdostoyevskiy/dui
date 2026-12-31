/* Render-side consumer. Included after the validated Fire Pos. mesh helpers.
 * Only copied coordinates/classifications and live render-owned resources are used. */
static los_overlay_frame g_los_overlay_render;
static los_mesh_vertex g_los_overlay_vertices[64 * 4];
/* Held while this thread draws; the value is the owner's thread id (a registered lock word, fault_guard.h): a
 * guarded render block that faults releases the hold it took, and no other thread's. */
static volatile u32 g_los_overlay_render_busy;
typedef struct { u32 a,b,c,d; } los_overlay_quad;
static los_overlay_quad g_los_overlay_quads[LOS_OVERLAY_MAX_CELLS * LOS_OVERLAY_MAX_CELLS + LOS_OVERLAY_MAX_RINGS * LOS_OVERLAY_RING];
static u32 g_los_overlay_quad_count;
static u32 g_los_overlay_cache_sequence;

#include "los_record.h"
/* While set, pieces of grid lines are collected and joined (los_record.h) instead of drawn one by one. */
static int g_los_grid_joining;

/* Also ends a recording a fault left open (fault_guard.h): the next quads belong on screen. */
static int los_render_enter(void)
{
    if (!__sync_bool_compare_and_swap(&g_los_overlay_render_busy,0,GetCurrentThreadId())) return 0;
    g_los_record.on = g_los_grid_joining = 0;
    return 1;
}

static int los_overlay_flush(void *batch, u32 quads)
{
    long long start = los_profile_begin();
    u32 *vtable = (u32 *)(*(u32 *)batch);
    los_mesh_allocation allocation;
    memset(&allocation, 0, sizeof allocation);
    ((fn_los_mesh_allocate)vtable[0])(batch, &allocation, quads * 4, quads * 6, 0, 0);
    int valid = los_mesh_allocated(&allocation, quads);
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
                                const los_overlay_point *c, const los_overlay_point *d,
                                u32 ring_colour, u32 *quads)
{
    /* Hidden ground: a faint white wash under the white grid lines. */
    u32 colour = ring_colour ? ring_colour : ((g_los_overlay_opacity * 48 + 50) / 100) << 24 | 0x00FFFFFFu;
    if (g_los_record.on) return los_record_quad(a->position,b->position,c->position,d->position,colour);
    const los_overlay_point *points[4] = {a,b,c,d};
    for (u32 i = 0; i < 4; i++) {
        const float *p = points[i]->position;
        los_mesh_point(&g_los_overlay_vertices[*quads * 4 + i], p[0], p[1], p[2] + 26, colour);
    }
    return los_overlay_quad_added(batch, quads);
}

static int los_overlay_surface(const los_overlay_point *point)
{ return point->state == 1 || point->state == 2; }

#include "los_labels_draw.h"
#include "los_contour_draw.h"

static void los_overlay_cache_quad(u32 a, u32 b, u32 c, u32 d)
{
    los_overlay_quad *quad = &g_los_overlay_quads[g_los_overlay_quad_count++];
    quad->a = a; quad->b = b; quad->c = c; quad->d = d;
}

/* Merge only when EVERY fine sample agrees, and its height fits the two parent
 * triangles: at most 13 engine units above them (half the mesh's ground clearance),
 * so no ground shows through, or LOS_GRID_OVER below, a dip the wash then spans. A small
 * hidden island or a ridge inside four agreeing corners must survive reduction. */
static int los_overlay_uniform_patch(const los_overlay_frame *frame, u32 x, u32 y, u32 step, u32 state)
{
    u32 stride = frame->header.cells + 1, base = y * stride + x;
    float z00 = frame->points[base].position[2], z10 = frame->points[base+step].position[2];
    float z01 = frame->points[base+step*stride].position[2];
    float z11 = frame->points[base+step*stride+step].position[2];
    for (u32 j = 0; j <= step; j++) for (u32 i = 0; i <= step; i++) {
        const los_overlay_point *point = &frame->points[base + j*stride + i];
        if (point->state == 4) continue; /* Off the disk: clipped away anyway. */
        if (point->state != state) return 0;
        if (state == 1) continue;
        float u = (float)i / (float)step, v = (float)j / (float)step;
        float expected = i+j <= step ? z00 + (z10-z00)*u + (z01-z00)*v :
            z11 + (z01-z11)*(1-u) + (z10-z11)*(1-v);
        float above = point->position[2]-expected;
        if (!(above <= 13 && above >= -LOS_GRID_OVER)) return 0;
    }
    return 1;
}

static void los_overlay_cache_patch(const los_overlay_frame *frame, u32 x, u32 y, u32 step)
{
    u32 stride = frame->header.cells + 1, b = y*stride+x, a = b+step*stride;
    u32 d = b+step, c = a+step;
    int surface = los_overlay_surface(&frame->points[a]) && los_overlay_surface(&frame->points[b]) &&
        los_overlay_surface(&frame->points[c]) && los_overlay_surface(&frame->points[d]);
    if (step > 1) {
        u32 state = frame->points[b].state, half = step/2;
        if (surface && frame->points[a].state == state && frame->points[c].state == state &&
            frame->points[d].state == state && los_overlay_uniform_patch(frame,x,y,step,state)) {
            if (state == 2) los_overlay_cache_quad(a,b,c,d);
            return;
        }
        /* Dense sweeps change whole levels together. Adaptive moving sweeps
         * refine individual patches once all five shared midpoints are ready. */
        u32 finer_cells = frame->header.cells / half;
        int whole_level_ready = frame->header.next >= los_overlay_decoration_points(frame)+(finer_cells+1)*(finer_cells+1);
        if ((frame->header.adaptive || frame->header.incremental || whole_level_ready) &&
            frame->points[b+half].state && frame->points[a+half].state &&
            frame->points[b+half*stride].state && frame->points[d+half*stride].state &&
            frame->points[b+half*stride+half].state) {
            los_overlay_cache_patch(frame,x,y,half);
            los_overlay_cache_patch(frame,x+half,y,half);
            los_overlay_cache_patch(frame,x,y+half,half);
            los_overlay_cache_patch(frame,x+half,y+half,half);
            return;
        }
    }
    if (surface && step > 1) {
        /* An unfinished refinement may already contain a known missing surface.
         * Do not cover that hole with the still-available coarse parent face. */
        for (u32 j = 0; j <= step; j++) for (u32 i = 0; i <= step; i++)
            if (frame->points[b+j*stride+i].state == 3) return;
    }
    if (surface && (frame->points[a].state == 2 || frame->points[b].state == 2 ||
                   frame->points[c].state == 2 || frame->points[d].state == 2))
        los_overlay_cache_quad(a,b,c,d);
}

static void los_overlay_cache_mesh(const los_overlay_frame *frame)
{
    g_los_overlay_quad_count = 0;
    if (!frame->header.active) return;
    u32 step = los_overlay_frame_stride(frame), cells = frame->header.mesh ? frame->header.cells : 0;
    for (u32 y = 0; y < cells; y += step)
        for (u32 x = 0; x < cells; x += step)
            los_overlay_cache_patch(frame,x,y,step);
    u32 segments = los_overlay_ring_segments(frame);
    for (u32 ring = 0; ring < frame->header.detection.count; ring++)
    for (u32 i = 0; i < segments; i++) {
        u32 base = ring*segments*2;
        u32 a = base+i*2, c = base+((i+1)%segments)*2;
        if (los_overlay_surface(&frame->ring[a]) && los_overlay_surface(&frame->ring[a+1]) &&
            los_overlay_surface(&frame->ring[c]) && los_overlay_surface(&frame->ring[c+1]))
            los_overlay_cache_quad(LOS_OVERLAY_MAX_POINTS+a, LOS_OVERLAY_MAX_POINTS+a+1,
                                   LOS_OVERLAY_MAX_POINTS+c, LOS_OVERLAY_MAX_POINTS+c+1);
    }
}

static const los_overlay_point *los_overlay_mesh_point(const los_overlay_frame *frame, u32 index)
{
    return index >= LOS_OVERLAY_MAX_POINTS ? &frame->ring[index-LOS_OVERLAY_MAX_POINTS] : &frame->points[index];
}

/* Moving rings retain the cheap 60-angle terrain sampling, but draw the same
 * 360-piece circular outline as stationary rings. Normalize interpolated XY
 * back onto the circle; Z still interpolates the two real terrain heights.
 * Missing endpoints are rejected by cache_mesh(), never bridged here. */
static void los_overlay_ring_between(const los_overlay_frame *frame, const los_overlay_point *a,
                                      const los_overlay_point *b, float t, los_overlay_point *out)
{
    if (t == 0) { *out = *a; return; }
    if (t == 1) { *out = *b; return; }
    *out = *a;
    for (u32 axis = 0; axis < 3; axis++)
        out->position[axis] += (b->position[axis]-a->position[axis])*t;
    float ax = a->position[0]-frame->header.origin[0], ay = a->position[1]-frame->header.origin[1];
    float x = out->position[0]-frame->header.origin[0], y = out->position[1]-frame->header.origin[1];
    float squared = x*x+y*y;
    if (!(squared > 0)) return;
    float scale = wg_sqrt((ax*ax+ay*ay)/squared);
    out->position[0] = frame->header.origin[0]+x*scale;
    out->position[1] = frame->header.origin[1]+y*scale;
}

static int los_overlay_draw_ring(void *batch, const los_overlay_frame *frame,
                                 const los_overlay_quad *q, u32 colour, u32 *quads)
{
    const los_overlay_point *a = los_overlay_mesh_point(frame,q->a), *b = los_overlay_mesh_point(frame,q->b);
    const los_overlay_point *c = los_overlay_mesh_point(frame,q->c), *d = los_overlay_mesh_point(frame,q->d);
    u32 pieces = LOS_OVERLAY_RING/los_overlay_ring_segments(frame);
    los_overlay_point left = *a, right = *b;
    for (u32 i = 1; i <= pieces; i++) {
        los_overlay_point next_left, next_right;
        los_overlay_ring_between(frame,a,c,(float)i/pieces,&next_left);
        los_overlay_ring_between(frame,b,d,(float)i/pieces,&next_right);
        if (!los_overlay_add_quad(batch,&left,&right,&next_left,&next_right,colour,quads)) return 0;
        left = next_left; right = next_right;
    }
    return 1;
}

/* Detached (cursor) observer: a small white dot with a dark rim at the shown
 * sweep's centre. While the mouse moves, the last finished sweep stays on
 * screen, so the cursor alone does not say where that sweep looks from. */
static int los_overlay_draw_marker(void *batch, const los_overlay_frame *frame, u32 *quads)
{
    const los_overlay_header *h = &frame->header;
    if (h->shooter_id != LOS_CURSOR_ID || h->marker[0].state != 1) return 1;
    static const float bands[3] = {0,LOS_MARKER_FILL,1};
    for (u32 band = 0; band < 2; band++) {
        u32 colour = band ? GP_ARGB(GP_BLOCK_4) : GP_ARGB(GP_TEXT_15);
        for (u32 i = 0; i < LOS_MARKER_SEGMENTS; i++) {
            /* Ring order: inner/outer at this angle, then at the next one. */
            los_overlay_point p[4];
            for (u32 k = 0; k < 4; k++) {
                const los_overlay_point *rim = &h->marker[(i+k/2)%LOS_MARKER_SEGMENTS];
                float t = bands[band+(k & 1)];
                for (u32 axis = 0; axis < 3; axis++)
                    p[k].position[axis] = h->origin[axis]+(rim->position[axis]-h->origin[axis])*t;
                p[k].position[2] += 26; /* above the fill, like the ring captions */
                p[k].state = 1;
            }
            if (!los_overlay_add_quad(batch,&p[0],&p[1],&p[2],&p[3],colour,quads)) return 0;
        }
    }
    return 1;
}

/* Fill and rings, then grid, then stroke, so adjacent hidden faces cannot paint over the lines. */
static int los_overlay_draw_layers(void *batch, const los_overlay_frame *frame, int mesh, int rings, u32 *quads)
{
    for (u32 i = 0; i < g_los_overlay_quad_count; i++) {
        const los_overlay_quad *q = &g_los_overlay_quads[i];
        if (q->a < LOS_OVERLAY_MAX_POINTS) {
            if (mesh && !los_contour_draw_patch(batch,frame,q,LOS_DRAW_FILL,quads)) return 0;
            continue;
        }
        if (rings && !los_overlay_draw_ring(batch,frame,q,los_detection_colour(frame->header.detection.mode,
                                      (q->a-LOS_OVERLAY_MAX_POINTS)/(los_overlay_ring_segments(frame)*2)), quads)) return 0;
    }
    if (!mesh) return 1;
    for (int pass = LOS_DRAW_GRID; pass >= LOS_DRAW_STROKE; pass--) {
        g_los_grid_joining = pass == LOS_DRAW_GRID;
        if (g_los_grid_joining) los_grid_begin(&frame->header,los_contour_grid_spacing(frame));
        for (u32 i = 0; i < g_los_overlay_quad_count; i++) {
            const los_overlay_quad *q = &g_los_overlay_quads[i];
            if (q->a < LOS_OVERLAY_MAX_POINTS && !los_contour_draw_patch(batch,frame,q,pass,quads)) {
                g_los_grid_joining = 0; return 0;
            }
        }
        if (g_los_grid_joining && !los_grid_flush(batch,frame,los_contour_grid_line,quads)) { g_los_grid_joining = 0; return 0; }
    }
    return 1;
}

/* Records the frame's layers unless the recording already is of them. A sweep that refines publishes ten times a second:
 * while a rebuild is slow (large, hilly, closely gridded views), the last one is shown a little longer, so rebuilding
 * never takes more than about an eighth of the time. Another unit, mode or setting, and the finished sweep, never wait. */
static void los_record_update(const los_overlay_frame *frame, u32 mode, int mesh, int rings)
{
    los_record_key key;
    memset(&key,0,sizeof key);
    key.shooter = frame->header.shooter_id; key.mode = mode; key.mesh = (u32)mesh; key.rings = (u32)rings;
    key.opacity = g_los_overlay_opacity; key.grid = g_los_overlay_grid_metres; key.sequence = frame->header.sequence;
    u32 now = GetTickCount();
    los_record_key same = g_los_record.key;
    int newer = same.sequence != key.sequence;
    same.sequence = key.sequence;
    if (g_los_record.valid && !memcmp(&same,&key,sizeof key) && (!newer ||
        (!g_los_record.overflow && !frame->header.complete && now-g_los_record.tick < g_los_record.cost_ms*8))) return;
    long long start, end;
    QueryPerformanceCounter(&start);
    if (g_los_overlay_cache_sequence != frame->header.sequence) {
        long long mesh_start = los_profile_begin();
        los_overlay_cache_mesh(frame);
        los_profile_end(mesh_start,&g_los_profile_render.mesh_us,0);
        g_los_overlay_cache_sequence = frame->header.sequence;
    }
    g_los_record.key = key; g_los_record.count = 0; g_los_record.overflow = 0;
    g_los_record.valid = 0; g_los_record.on = 1;
    u32 none = 0;
    los_overlay_draw_layers(0,frame,mesh,rings,&none);
    g_los_record.on = 0; g_los_record.valid = 1; g_los_record.tick = now;
    QueryPerformanceCounter(&end);
    g_los_record.cost_ms = los_elapsed_us(start,end)/1000;
}

static void los_render_overlay(void *batch)
{
    if (!los_render_enter()) return;
    /* Never wait on simulation work or hold the exchange lock while submitting meshes.
     * A busy exchange (the producer copying a new sweep in, several MB at 512
     * cells, about ten times a second while moving) keeps this thread's own
     * previous copy: skipping the draw instead blinked the rings off. Stale or
     * foreign copies are still rejected below by observer, mode and age. */
    if (__sync_bool_compare_and_swap(&g_los_overlay_exchange, 0, 1)) {
        long long copy_start = los_profile_begin();
        if (g_los_overlay_render.header.sequence != g_los_overlay_published.header.sequence)
            los_overlay_copy_frame(&g_los_overlay_render,&g_los_overlay_published);
        else g_los_overlay_render.header.tick = g_los_overlay_published.header.tick;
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
    los_record_update(frame,mode,mesh,rings);
    if (!g_los_overlay_quad_count && frame->header.next >= los_overlay_ring_points(frame))
        los_log_once(LOS_DIAG_EMPTY,"dui: LOS waiting: sampled mesh contains no drawable surfaces\n");
    if (g_los_record.overflow) {
        if (!los_overlay_draw_layers(batch,frame,mesh,rings,&quads)) goto done;
        if (quads && !los_overlay_flush(batch, quads)) goto done;
    } else if (!los_record_replay(batch)) goto done;
    quads = 0;
    if (rings && !los_overlay_draw_labels(batch,frame,&quads)) goto done;
    if (!los_overlay_draw_marker(batch,frame,&quads)) goto done;
    if (quads) los_overlay_flush(batch,quads);
    u32 draw_us = los_profile_end(draw_start,0,&g_los_profile_render.chunks);
    u32 submit_us = g_los_profile_render.submit_us-submit_before;
    if (draw_us >= submit_us) g_los_profile_render.mesh_us += draw_us-submit_us;
    if (g_los_profile && GetTickCount()-g_los_profile_render_log_tick >= 1000) {
        los_profile_report("render",&g_los_profile_render,GetTickCount()-frame->header.started_tick,
                           &g_los_profile_render_log_tick);
        memset(&g_los_profile_render,0,sizeof g_los_profile_render);
    }
done:
    __sync_lock_release(&g_los_overlay_render_busy);
}
