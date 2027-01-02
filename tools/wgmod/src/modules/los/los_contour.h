/* Producer-owned bisection jobs, using the same frozen sight context and budget
 * as the lattice. Shared edges are queried once and copied as values to render.
 * No nearest-blocker silhouette: every sampled visible/hidden island survives. */
#ifndef WGMOD_LOS_CONTOUR_H
#define WGMOD_LOS_CONTOUR_H

static float g_los_contour_bounds[LOS_CONTOUR_MAX_EDGES][2];
static u8 g_los_contour_rounds[LOS_CONTOUR_MAX_EDGES];

static u32 los_contour_slot(const los_overlay_frame *frame, u32 a, u32 b)
{
    u32 slot = ((a * 0x9E3779B1u) ^ (b * 0x85EBCA77u)) & (LOS_CONTOUR_HASH_SIZE-1);
    while (frame->edge_hash[slot]) {
        const los_contour_edge *edge = &frame->edges[frame->edge_hash[slot]-1];
        if (edge->a == a && edge->b == b) break;
        slot = (slot+1) & (LOS_CONTOUR_HASH_SIZE-1);
    }
    return slot;
}

/* Both ends more than a lattice step beyond the same side of the map: nothing of the edge can show. */
static int los_contour_off_map(const los_overlay_header *h, const float *p, const float *q)
{
    if (h->bordered) for (u32 i = 0; i < 2; i++) {
        float low = h->border[0][i]-h->step, high = h->border[1][i]+h->step;
        if ((p[i] < low && q[i] < low) || (p[i] > high && q[i] > high)) return 1;
    }
    return 0;
}

/* Enters the edge between two neighbours when the boundary crosses it: its index, or LOS_CONTOUR_MAX_EDGES for none. */
static u32 los_contour_enter(los_overlay_frame *frame, u32 a, u32 b)
{
    if (a > b) { u32 swap = a; a = b; b = swap; }
    const world_overlay_point *pa = &frame->points[a], *pb = &frame->points[b];
    if (!((pa->state == 1 && pb->state == 2) || (pa->state == 2 && pb->state == 1))) return LOS_CONTOUR_MAX_EDGES;
    /* Guard-band edges wholly outside the disk are clipped away: spend no
     * probes on them. A chord through the rim keeps its midpoint crossing. */
    float radius = frame->header.radius*frame->header.radius, outside = 0;
    for (u32 i = 0; i < 2; i++) {
        const world_overlay_point *p = i ? pb : pa;
        float x = p->position[0]-frame->header.origin[0], y = p->position[1]-frame->header.origin[1];
        outside += x*x+y*y > radius;
    }
    if (outside == 2 && frame->header.radius > 0) return LOS_CONTOUR_MAX_EDGES;
    if (los_contour_off_map(&frame->header,pa->position,pb->position)) return LOS_CONTOUR_MAX_EDGES;
    u32 slot = los_contour_slot(frame,a,b);
    if (frame->edge_hash[slot]) return LOS_CONTOUR_MAX_EDGES;
    if (frame->header.edge_count == LOS_CONTOUR_MAX_EDGES) {
        frame->header.edge_overflow = 1; return LOS_CONTOUR_MAX_EDGES;
    }
    u32 index = frame->header.edge_count++;
    frame->edges[index] = (los_contour_edge){a,b,.5f,(pa->position[2]+pb->position[2])*.5f};
    frame->edge_hash[slot] = index+1;
    return index;
}

static void los_contour_track_edge(los_overlay_frame *frame, u32 a, u32 b)
{
    u32 index = los_contour_enter(frame,a,b);
    if (index == LOS_CONTOUR_MAX_EDGES) return;
    g_los_contour_bounds[index][0] = 0;
    g_los_contour_bounds[index][1] = 1;
    g_los_contour_rounds[index] = 0;
}

static void los_contour_track(los_overlay_frame *frame, u32 index)
{
    u32 stride = frame->header.cells+1, x = index%stride, y = index/stride;
    /* Track the edges the mesh can actually display at EVERY lattice level.
     * Moving sweeps usually expire before finest-grid neighbours exist; those
     * coarse boundaries need real queries too, rather than midpoint crossings.
     * The mesh uses the top-left to bottom-right diagonal. Check both ends as
     * progressive/adaptive enumeration can visit them in either order. */
    u32 maximum = los_overlay_frame_stride(frame);
    for (u32 step = 1; step <= maximum && x%step == 0 && y%step == 0; step *= 2) {
        if (x >= step) los_contour_track_edge(frame,index-step,index);
        if (x+step < stride) los_contour_track_edge(frame,index,index+step);
        if (y >= step) los_contour_track_edge(frame,index-step*stride,index);
        if (y+step < stride) los_contour_track_edge(frame,index,index+step*stride);
        if (x >= step && y+step < stride) los_contour_track_edge(frame,index,index+step*(stride-1));
        if (y >= step && x+step < stride) los_contour_track_edge(frame,index-step*(stride-1),index);
    }
}

/* One job slot classifies one terrain point (all garrison origins if needed). Termination tolerance
 * is one tactical metre or eight probes, whichever comes first. Bisection finds
 * one bracketed transition; sub-grid alternating features still need grid probes. */
static void los_contour_sample(los_overlay_frame *frame, const los_ground_context *ground)
{
    if (frame->header.edge_next == frame->header.edge_count) return;
    u32 index = frame->header.edge_next;
    los_contour_edge *edge = &frame->edges[index];
    const world_overlay_point *a = &frame->points[edge->a], *b = &frame->points[edge->b];
    float *bounds = g_los_contour_bounds[index], fraction = (bounds[0]+bounds[1])*.5f;
    world_overlay_point point;
    for (u32 axis = 0; axis < 3; axis++)
        point.position[axis] = a->position[axis]+(b->position[axis]-a->position[axis])*fraction;
    los_overlay_classify_disk(&frame->header,&point,ground,0);
    if (point.state == 3) {
        edge->fraction = -1; /* A known terrain hole must not be filled over. */
        frame->header.edge_next++; return;
    }
    edge->fraction = fraction;
    edge->height = point.position[2];
    bounds[point.state == a->state ? 0 : 1] = fraction;
    float dx = b->position[0]-a->position[0], dy = b->position[1]-a->position[1];
    float span = bounds[1]-bounds[0], tolerance = frame->header.units_per_metre;
    if (++g_los_contour_rounds[index] == 8 || span*span*(dx*dx+dy*dy) <= tolerance*tolerance)
        frame->header.edge_next++;
}

#endif
