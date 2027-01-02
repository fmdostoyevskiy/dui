/* From a frame's points to the layers of los_record.h: patches of hidden ground, as large as the terrain allows, then
 * their fill, grid and boundary. Values only, no engine calls: the worker threads build our own mesh (los_mesh_job.h) and
 * the render thread everything else, each with a los_build of its own. */
#ifndef WGMOD_LOS_BUILD_H
#define WGMOD_LOS_BUILD_H

typedef struct { u32 a,b,c,d; } los_overlay_quad;      /* b: its lowest corner, d and a: next to it along x and y */
typedef struct {
    u32 patches, sequence;                             /* sequence: of the frame they belong to */
    los_overlay_quad patch[LOS_OVERLAY_MAX_CELLS*LOS_OVERLAY_MAX_CELLS];
    los_grid grid;
} los_build;

static int los_overlay_surface(const los_overlay_point *point)
{ return point->state == 1 || point->state == 2; }
/* A point as it is drawn. Our own mesh goes by its depth (los_soft.h), at rest as on the move: the answers alone make steps of
 * an uneven boundary, and a row of little squares of a gap narrower than a cell. The engine's sweep has only the answers. */
static u32 los_overlay_drawn(const los_overlay_frame *frame, u32 index)
{
    u32 state = frame->points[index].state;
    return frame->header.field && (state == 1 || state == 2) ? (frame->depth[index] > 0 ? 2 : 1) : state;
}

#include "los_contour_draw.h"

static void los_overlay_cache_quad(los_build *build, u32 a, u32 b, u32 c, u32 d)
{
    los_overlay_quad *quad = &build->patch[build->patches++];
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
        if (los_overlay_drawn(frame,base + j*stride + i) != state) return 0;
        if (state == 1) continue;
        float u = (float)i / (float)step, v = (float)j / (float)step;
        float expected = i+j <= step ? z00 + (z10-z00)*u + (z01-z00)*v :
            z11 + (z01-z11)*(1-u) + (z10-z11)*(1-v);
        float above = point->position[2]-expected;
        if (!(above <= 13 && above >= -LOS_GRID_OVER)) return 0;
    }
    return 1;
}

static void los_overlay_cache_patch(los_build *build, const los_overlay_frame *frame, u32 x, u32 y, u32 step)
{
    u32 stride = frame->header.cells + 1, b = y*stride+x, a = b+step*stride;
    u32 d = b+step, c = a+step;
    u32 drawn[4] = {los_overlay_drawn(frame,a),los_overlay_drawn(frame,b),los_overlay_drawn(frame,c),los_overlay_drawn(frame,d)};
    int surface = los_overlay_surface(&frame->points[a]) && los_overlay_surface(&frame->points[b]) &&
        los_overlay_surface(&frame->points[c]) && los_overlay_surface(&frame->points[d]);
    if (step > 1) {
        u32 state = drawn[1], half = step/2;
        if (surface && drawn[0] == state && drawn[2] == state && drawn[3] == state &&
            los_overlay_uniform_patch(frame,x,y,step,state)) {
            if (state == 2) los_overlay_cache_quad(build,a,b,c,d);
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
            los_overlay_cache_patch(build,frame,x,y,half);
            los_overlay_cache_patch(build,frame,x+half,y,half);
            los_overlay_cache_patch(build,frame,x,y+half,half);
            los_overlay_cache_patch(build,frame,x+half,y+half,half);
            return;
        }
    }
    if (surface && step > 1) {
        /* An unfinished refinement may already contain a known missing surface.
         * Do not cover that hole with the still-available coarse parent face. */
        for (u32 j = 0; j <= step; j++) for (u32 i = 0; i <= step; i++)
            if (frame->points[b+j*stride+i].state == 3) return;
    }
    if (surface && (drawn[0] == 2 || drawn[1] == 2 || drawn[2] == 2 || drawn[3] == 2))
        los_overlay_cache_quad(build,a,b,c,d);
}

static void los_overlay_cache_mesh(los_build *build, const los_overlay_frame *frame)
{
    build->patches = build->sequence = 0;
    u32 step = los_overlay_frame_stride(frame), cells = frame->header.active && frame->header.mesh ? frame->header.cells : 0;
    for (u32 y = 0; y < cells; y += step)
        for (u32 x = 0; x < cells; x += step)
            los_overlay_cache_patch(build,frame,x,y,step);
    build->sequence = frame->header.sequence;
}

/* One layer of the mesh, from the patches cached of the same frame. 0 when it did not fit, or a full batch was refused. */
static int los_build_layer(los_build *build, const los_overlay_frame *frame, int pass, const los_record_key *key,
                           los_layer *to, void *stream)
{
    int grid = pass == LOS_DRAW_GRID, whole = 1;
    los_layer_empty(to);
    to->overflow = 0; to->pass = (u32)pass; to->stream = stream; to->opacity = key->opacity; to->metres = key->metres;
    to->grid = grid ? &build->grid : 0;
    if (grid) los_grid_begin(&build->grid,&frame->header,frame->header.units_per_metre*(float)to->metres);
    for (u32 i = 0; whole && i < build->patches; i++) whole = los_contour_draw_patch(to,frame,&build->patch[i],pass);
    if (grid && whole) whole = los_grid_flush(&build->grid,to,frame,los_contour_grid_line);
    to->grid = 0;
    return whole;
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

/* The piece of a ring from one sampled angle to the next, when the ground is known at both. */
static int los_overlay_draw_ring(los_layer *out, const los_overlay_frame *frame, u32 ring, u32 angle, u32 colour)
{
    u32 segments = los_overlay_ring_segments(frame), base = ring*segments*2;
    const los_overlay_point *a = &frame->ring[base+angle*2], *c = &frame->ring[base+(angle+1)%segments*2];
    if (!los_overlay_surface(a) || !los_overlay_surface(a+1) || !los_overlay_surface(c) || !los_overlay_surface(c+1)) return 1;
    u32 pieces = LOS_OVERLAY_RING/segments;
    los_overlay_point left = a[0], right = a[1];
    for (u32 i = 1; i <= pieces; i++) {
        los_overlay_point next_left, next_right;
        los_overlay_ring_between(frame,&a[0],&c[0],(float)i/pieces,&next_left);
        los_overlay_ring_between(frame,&a[1],&c[1],(float)i/pieces,&next_right);
        if (!los_layer_quad(out,&left,&right,&next_left,&next_right,colour)) return 0;
        left = next_left; right = next_right;
    }
    return 1;
}
static void los_build_rings(const los_overlay_frame *frame, los_layer *to)
{
    los_layer_empty(to);
    for (u32 ring = 0; ring < frame->header.detection.count; ring++)
        for (u32 i = 0; i < los_overlay_ring_segments(frame); i++)
            los_overlay_draw_ring(to,frame,ring,i,los_detection_colour(frame->header.detection.mode,ring));
}
#endif
