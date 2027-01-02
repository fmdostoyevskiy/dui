/* Binary triangle clipping: fill vertices all have the same wash alpha, so the
 * visibility edge is geometry, not a transparent-to-opaque gradient. Triangles
 * use the same diagonal as the existing terrain mesh and conservative reduction.
 * This preserves all classified interior islands, including saddle cells. */
#ifndef WGMOD_LOS_CONTOUR_DRAW_H
#define WGMOD_LOS_CONTOUR_DRAW_H

static void los_clip_lerp(const world_overlay_point *p, const world_overlay_point *q, float t,
                          world_overlay_point *out)
{
    for (u32 axis = 0; axis < 3; axis++)
        out->position[axis] = p->position[axis]+(q->position[axis]-p->position[axis])*t;
    out->state = 2;
}

static int los_contour_crossing(const los_overlay_frame *frame, u32 a, u32 b, world_overlay_point *out)
{
    if (a > b) { u32 swap = a; a = b; b = swap; }
    const world_overlay_point *pa = &frame->points[a], *pb = &frame->points[b];
    if (frame->header.field) {                                  /* where the depth passes 0, as los_soft_cross */
        float from = (float)frame->depth[a], to = (float)frame->depth[b];
        los_clip_lerp(pa,pb,from/(from-to),out);
        return 1;
    }
    u32 record = frame->edge_hash[los_contour_slot(frame,a,b)];
    const los_contour_edge *edge = record ? &frame->edges[record-1] : 0;
    if (edge && edge->fraction < 0) return 0;
    float fraction = edge ? edge->fraction : .5f;
    for (u32 axis = 0; axis < 3; axis++)
        out->position[axis] = pa->position[axis]+(pb->position[axis]-pa->position[axis])*fraction;
    if (edge) out->position[2] = edge->height;
    out->state = 2;
    return 1;
}

/* Within the map's border, where the frame knows it (world_edges_refresh). */
static void los_border_clamp(const los_overlay_header *h, float *p)
{
    if (h->bordered) for (u32 i = 0; i < 2; i++) {
        if (p[i] < h->border[0][i]) p[i] = h->border[0][i];
        if (p[i] > h->border[1][i]) p[i] = h->border[1][i];
    }
}

/* A flat strip from a to b, lifted above the fill and clipped to the disk and the map. */
static int los_contour_strip(los_layer *out, const los_overlay_frame *frame,
                             const world_overlay_point *a, const world_overlay_point *b,
                             float half_width, float lift, u32 colour)
{
    float dx = b->position[0]-a->position[0], dy = b->position[1]-a->position[1];
    float squared = dx*dx+dy*dy;
    if (!(squared > .0001f)) return 1;
    float length = wg_sqrt(squared);
    float nx = -dy*half_width/length, ny = dx*half_width/length;
    world_overlay_point points[4];
    for (u32 i = 0; i < 4; i++) {
        points[i] = *(i >= 2 ? b : a);
        points[i].position[0] += (i & 1 ? -nx : nx);
        points[i].position[1] += (i & 1 ? -ny : ny);
        /* Keep stroke width inside the detection disk. All other generated
         * vertices are convex combinations of already in-disk samples. */
        float x = points[i].position[0]-frame->header.origin[0];
        float y = points[i].position[1]-frame->header.origin[1];
        float radius = frame->header.radius;
        squared = x*x+y*y;
        if (radius > 0 && squared > radius*radius) {
            length = wg_sqrt(squared);
            points[i].position[0] = frame->header.origin[0]+x*(radius*.99999988f/length);
            points[i].position[1] = frame->header.origin[1]+y*(radius*.99999988f/length);
        }
        los_border_clamp(&frame->header,points[i].position);
        points[i].position[2] += lift; /* Above fill; no render-thread terrain calls. */
    }
    return los_layer_quad(out,&points[0],&points[1],&points[2],&points[3],colour);
}

/* The visibility boundary: opaque white, four tactical metres wide. */
static int los_contour_stroke(los_layer *out, const los_overlay_frame *frame,
                              const world_overlay_point *a, const world_overlay_point *b)
{
    return los_contour_strip(out,frame,a,b,frame->header.units_per_metre*2,13,0xFFFFFFFFu);
}

/* Hidden ground: a faint white wash under the white grid lines. */
static u32 los_contour_fill_colour(u32 opacity) { return (opacity*48+50)/100 << 24 | 0x00FFFFFFu; }

/* Hidden ground carries a world-aligned white grid, like WARNO's grid material.
 * Lines sit at fixed world coordinates, so the pattern stays put while the unit
 * and its lattice move. Each convex hidden polygon contributes the part of every
 * grid line crossing it; collinear pieces from neighbouring polygons abut. */
static u32 los_contour_grid_colour(u32 opacity) { return (opacity*160+50)/100 << 24 | 0x00FFFFFFu; }

/* One stretch of the grid line at coordinate c of axis: {along, height} at both ends. */
static int los_contour_grid_line(los_layer *out, const los_overlay_frame *frame, u32 axis, float c, const float *from,
                                 const float *to)
{
    world_overlay_point ends[2];
    for (u32 i = 0; i < 2; i++) {
        const float *at = i ? to : from;
        ends[i].position[axis] = c; ends[i].position[1-axis] = at[0]; ends[i].position[2] = at[1];
        ends[i].state = 2;
    }
    return los_contour_strip(out,frame,&ends[0],&ends[1],frame->header.units_per_metre,6,los_contour_grid_colour(out->opacity));
}

static int los_contour_grid(los_layer *out, const los_overlay_frame *frame, const world_overlay_point *polygon, u32 count)
{
    float spacing = frame->header.units_per_metre*(float)out->metres;
    if (!(spacing > 0) || count < 3) return 1;
    for (u32 axis = 0; axis < 2; axis++) {
        float low = polygon[0].position[axis], high = low;
        for (u32 i = 1; i < count; i++) {
            float value = polygon[i].position[axis];
            if (value < low) low = value;
            if (value > high) high = value;
        }
        int line = (int)(low/spacing);
        if ((float)line*spacing < low) line++;
        for (u32 lines = 0; lines < 64 && (float)line*spacing <= high; lines++, line++) {
            float c = (float)line*spacing;
            world_overlay_point ends[2];
            u32 found = 0;
            /* Half-open side test: a line through a vertex or along an edge
             * yields exactly zero or two crossings of a convex polygon. */
            for (u32 i = 0; i < count && found < 2; i++) {
                const world_overlay_point *p = &polygon[i], *q = &polygon[(i+1)%count];
                if ((p->position[axis] < c) == (q->position[axis] < c)) continue;
                float t = (c-p->position[axis])/(q->position[axis]-p->position[axis]);
                for (u32 k = 0; k < 3; k++)
                    ends[found].position[k] = p->position[k]+(q->position[k]-p->position[k])*t;
                ends[found].position[axis] = c;
                ends[found++].state = 2;
            }
            if (found == 2 && out->grid) {
                /* A full buffer is put out and emptied; what the numbering cannot hold is put out on its own. */
                if (los_grid_add(out->grid,axis,line,&ends[0],&ends[1])) continue;
                if (out->grid->count == LOS_GRID_PIECES) {
                    if (!los_grid_flush(out->grid,out,frame,los_contour_grid_line)) return 0;
                    if (los_grid_add(out->grid,axis,line,&ends[0],&ends[1])) continue;
                }
            }
            if (found == 2 && !los_contour_strip(out,frame,&ends[0],&ends[1],
                    frame->header.units_per_metre,6,los_contour_grid_colour(out->opacity))) return 0;
        }
    }
    return 1;
}

/* Clipping to the disk. Guard-band lattice points sit at their real XY outside
 * the radius, so rim patches are whole terrain faces; cut them at the circle
 * here. The cut follows the arc in about one-degree pieces, like the rings. */
#define LOS_CLIP_ARC_PIECES 24
#define LOS_CLIP_MAX (4+8+4*LOS_CLIP_ARC_PIECES+4)   /* the last 4: the map's corners */
static int los_clip_inside(const los_overlay_frame *frame, const world_overlay_point *p)
{
    float x = p->position[0]-frame->header.origin[0], y = p->position[1]-frame->header.origin[1];
    /* No radius (bare test frames) means no disk to clip to, as in strip(). */
    return !(frame->header.radius > 0) || x*x+y*y <= frame->header.radius*frame->header.radius;
}

/* Parameters t0 <= t1 where segment p->q meets the circle; 0 if it misses. */
static int los_clip_roots(const los_overlay_frame *frame, const world_overlay_point *p,
                          const world_overlay_point *q, float *t0, float *t1)
{
    float fx = p->position[0]-frame->header.origin[0], fy = p->position[1]-frame->header.origin[1];
    float dx = q->position[0]-p->position[0], dy = q->position[1]-p->position[1];
    float a = dx*dx+dy*dy, b = fx*dx+fy*dy, r = frame->header.radius;
    float c = fx*fx+fy*fy-r*r, disc = b*b-a*c;
    if (!(a > 0) || !(disc > 0)) return 0;
    float root = wg_sqrt(disc);
    *t0 = (-b-root)/a; *t1 = (-b+root)/a;
    if (*t0 < 0) *t0 = 0;
    if (*t1 > 1) *t1 = 1;
    return *t0 < *t1;
}

/* Height on the plane of the source lattice triangle, for arc points. */
static float los_clip_plane(const world_overlay_point *t, float x, float y)
{
    float ax = t[1].position[0]-t[0].position[0], ay = t[1].position[1]-t[0].position[1];
    float bx = t[2].position[0]-t[0].position[0], by = t[2].position[1]-t[0].position[1];
    float det = ax*by-ay*bx, px = x-t[0].position[0], py = y-t[0].position[1];
    if (!(det > 1e-6f || det < -1e-6f)) return t[0].position[2];
    float u = (px*by-py*bx)/det, v = (ax*py-ay*px)/det;
    return t[0].position[2]+(t[1].position[2]-t[0].position[2])*u+(t[2].position[2]-t[0].position[2])*v;
}

/* Interior arc points from exit to entry, both already on the circle. Rim
 * polygons are small against the radius, so the arc between them is minor. */
static u32 los_clip_arc(const los_overlay_frame *frame, const world_overlay_point *plane,
                        const world_overlay_point *from, const world_overlay_point *to,
                        world_overlay_point *out)
{
    float r = frame->header.radius, ox = frame->header.origin[0], oy = frame->header.origin[1];
    float ax = from->position[0]-ox, ay = from->position[1]-oy;
    float bx = to->position[0]-ox, by = to->position[1]-oy;
    float dx = bx-ax, dy = by-ay, length = wg_sqrt(dx*dx+dy*dy);
    /* One piece per degree of arc (chord/r radians for a minor arc). */
    u32 pieces = (u32)(length/r*57.29578f)+1, count = 0;
    if (pieces > LOS_CLIP_ARC_PIECES) pieces = LOS_CLIP_ARC_PIECES;
    for (u32 k = 1; k < pieces; k++) {
        float t = (float)k/(float)pieces, x = ax+dx*t, y = ay+dy*t, squared = x*x+y*y;
        if (!(squared > 0)) continue;
        length = wg_sqrt(squared);
        world_overlay_point *p = &out[count++];
        p->position[0] = ox+x*(r*.99999988f/length);
        p->position[1] = oy+y*(r*.99999988f/length);
        p->position[2] = los_clip_plane(plane,p->position[0],p->position[1]);
        p->state = 2;
    }
    return count;
}

/* Convex polygon AND disk, still convex and in the same winding. `plane` is
 * the source lattice triangle. Returns the clipped vertex count (0 = gone). */
static u32 los_clip_polygon(const los_overlay_frame *frame, const world_overlay_point *plane,
                            const world_overlay_point *in, u32 count, world_overlay_point *out)
{
    u32 inside = 0;
    for (u32 i = 0; i < count; i++) inside += los_clip_inside(frame,&in[i]);
    if (inside == count) {
        for (u32 i = 0; i < count; i++) out[i] = in[i];
        return count;
    }
    /* Boundary walk: kept vertices plus each crossing, tagged entry or exit. */
    world_overlay_point walk[12];
    u8 kind[12]; /* 0 vertex, 1 entry, 2 exit */
    u32 n = 0;
    for (u32 i = 0; i < count; i++) {
        const world_overlay_point *p = &in[i], *q = &in[(i+1)%count];
        int pin = los_clip_inside(frame,p), qin = los_clip_inside(frame,q);
        if (pin) { walk[n] = *p; kind[n++] = 0; }
        if (pin && qin) continue;
        float t0, t1;
        if (!los_clip_roots(frame,p,q,&t0,&t1)) continue;
        if (!pin) { los_clip_lerp(p,q,t0,&walk[n]); kind[n++] = 1; }
        if (!qin) { los_clip_lerp(p,q,t1,&walk[n]); kind[n++] = 2; }
    }
    if (n < 2) return 0;
    u32 total = 0;
    for (u32 i = 0; i < n; i++) {
        out[total++] = walk[i];
        if (kind[i] == 2 && kind[(i+1)%n] == 1)
            total += los_clip_arc(frame,plane,&walk[i],&walk[(i+1)%n],&out[total]);
    }
    return total >= 3 ? total : 0;
}

/* ---- the map's border: there is no ground beyond it, whatever height the lattice has there ---- */

/* Convex polygon AND map, one side of the map after the other. */
static u32 los_border_polygon(const los_overlay_header *h, world_overlay_point *polygon, u32 count)
{
    world_overlay_point kept[LOS_CLIP_MAX];
    for (u32 side = 0; side < 4 && count >= 3; side++) {
        u32 axis = side & 1, n = 0;
        float at = h->border[side >> 1][axis], sign = side >> 1 ? -1.0f : 1.0f;
        for (u32 i = 0; i < count; i++) {
            const world_overlay_point *p = &polygon[i], *q = &polygon[(i+1)%count];
            float from = (p->position[axis]-at)*sign, to = (q->position[axis]-at)*sign;
            if (from >= 0 && n < LOS_CLIP_MAX) kept[n++] = *p;
            if ((from > 0 && to < 0) || (from < 0 && to > 0)) {
                if (n == LOS_CLIP_MAX) return 0;
                los_clip_lerp(p,q,from/(from-to),&kept[n]);
                kept[n++].position[axis] = at;
            }
        }
        count = n;
        for (u32 i = 0; i < n; i++) polygon[i] = kept[i];
    }
    return count >= 3 ? count : 0;
}
/* The part of a segment on the map, in place; 0 when none is. */
static int los_border_segment(const los_overlay_header *h, world_overlay_point *ends)
{
    float t0 = 0, t1 = 1;
    for (u32 side = 0; side < 4; side++) {
        u32 axis = side & 1;
        float at = h->border[side >> 1][axis], sign = side >> 1 ? -1.0f : 1.0f;
        float from = (ends[0].position[axis]-at)*sign, to = (ends[1].position[axis]-at)*sign;
        if (from < 0 && to < 0) return 0;
        if (from < 0 && from/(from-to) > t0) t0 = from/(from-to);
        if (to < 0 && from/(from-to) < t1) t1 = from/(from-to);
    }
    if (!(t0 < t1)) return 0;
    world_overlay_point cut[2];
    los_clip_lerp(&ends[0],&ends[1],t0,&cut[0]); los_clip_lerp(&ends[0],&ends[1],t1,&cut[1]);
    ends[0] = cut[0]; ends[1] = cut[1];
    return 1;
}

/* A fan over a convex polygon, two triangles per batch quad. */
static int los_clip_fan(los_layer *out, const world_overlay_point *polygon, u32 count)
{
    for (u32 i = 1; i+1 < count; i += 2) {
        /* Map to the batch's 0,3,1 / 0,2,3 winding: (0,i,i+1) and (0,i+1,i+2). */
        const world_overlay_point *last = &polygon[i+2 < count ? i+2 : i+1];
        if (!los_layer_quad(out,&polygon[0],last,&polygon[i],&polygon[i+1],los_contour_fill_colour(out->opacity))) return 0;
    }
    return 1;
}

/* cut: the map's border may cross it. */
static int los_contour_triangle(los_layer *out, const los_overlay_frame *frame, u32 a, u32 b, u32 c, int pass, int cut)
{
    u32 indices[3] = {a,b,c}, count = 0, crossings = 0;
    world_overlay_point polygon[4], cross[2], clipped[LOS_CLIP_MAX];
    for (u32 i = 0; i < 3; i++) {
        u32 previous = indices[(i+2)%3], current = indices[i];
        const world_overlay_point *p = &frame->points[previous], *q = &frame->points[current];
        if (!gd_overlay_surface(p) || !gd_overlay_surface(q)) return 1;
        u32 side = los_overlay_drawn(frame,current);
        if (los_overlay_drawn(frame,previous) != side) {
            if (!los_contour_crossing(frame,previous,current,&polygon[count])) return 1;
            cross[crossings++] = polygon[count++];
        }
        if (side == 2) polygon[count++] = *q;
    }
    if (pass == LOS_DRAW_STROKE) {
        if (crossings != 2) return 1;
        int in0 = los_clip_inside(frame,&cross[0]), in1 = los_clip_inside(frame,&cross[1]);
        if (!in0 || !in1) {
            float t0, t1;
            if (!los_clip_roots(frame,&cross[0],&cross[1],&t0,&t1)) return 1;
            world_overlay_point ends[2];
            los_clip_lerp(&cross[0],&cross[1],in0 ? 0 : t0,&ends[0]);
            los_clip_lerp(&cross[0],&cross[1],in1 ? 1 : t1,&ends[1]);
            cross[0] = ends[0]; cross[1] = ends[1];
        }
        if (cut && !los_border_segment(&frame->header,cross)) return 1;
        return los_contour_stroke(out,frame,&cross[0],&cross[1]);
    }
    if (count < 3) return 1;
    const world_overlay_point plane[3] = {frame->points[a],frame->points[b],frame->points[c]};
    count = los_clip_polygon(frame,plane,polygon,count,clipped);
    if (cut) count = los_border_polygon(&frame->header,clipped,count);
    if (pass == LOS_DRAW_GRID) return los_contour_grid(out,frame,clipped,count);
    return los_clip_fan(out,clipped,count);
}

static int los_contour_draw_patch(los_layer *out, const los_overlay_frame *frame, const los_overlay_quad *q, int pass)
{
    if (frame->header.cells) {
        /* Guard-band vertices outside a cell can all project onto the same
         * circle arc, folding a face that was wholly outside the disk. Reject
         * patches whose original lattice rectangle never touched the disk. */
        u32 stride = frame->header.cells+1;
        float x0, y0, x1, y1;
        los_overlay_lattice(frame,q->b%stride,q->b/stride,&x0,&y0);
        los_overlay_lattice(frame,q->c%stride,q->c/stride,&x1,&y1);
        float dx = x0 > 0 ? x0 : x1 < 0 ? -x1 : 0, dy = y0 > 0 ? y0 : y1 < 0 ? -y1 : 0;
        if (dx*dx+dy*dy > frame->header.radius*frame->header.radius) return 1;
    }
    const world_overlay_point *a = &frame->points[q->a], *b = &frame->points[q->b];
    const world_overlay_point *c = &frame->points[q->c], *d = &frame->points[q->d];
    int cut = 0;
    if (frame->header.bordered) for (u32 i = 0; i < 2; i++) {     /* b is its lowest corner, c its highest */
        float low = frame->header.border[0][i], high = frame->header.border[1][i];
        if (c->position[i] <= low || b->position[i] >= high) return 1;
        cut |= b->position[i] < low || c->position[i] > high;
    }
    /* Whole hidden faces inside the disk; rim faces take the clipped path. */
    if (!cut && los_overlay_drawn(frame,q->a) == 2 && los_overlay_drawn(frame,q->b) == 2 &&
        los_overlay_drawn(frame,q->c) == 2 && los_overlay_drawn(frame,q->d) == 2 &&
        los_clip_inside(frame,a) && los_clip_inside(frame,b) &&
        los_clip_inside(frame,c) && los_clip_inside(frame,d)) {
        if (pass == LOS_DRAW_STROKE) return 1;
        if (pass == LOS_DRAW_FILL) return los_layer_quad(out,a,b,c,d,los_contour_fill_colour(out->opacity));
        /* Follow the mesh's own a-d diagonal so lines stay on its two planes. */
        const world_overlay_point first[3] = {*a,*d,*b}, second[3] = {*a,*c,*d};
        return los_contour_grid(out,frame,first,3) && los_contour_grid(out,frame,second,3);
    }
    return los_contour_triangle(out,frame,q->a,q->d,q->b,pass,cut) &&
           los_contour_triangle(out,frame,q->a,q->c,q->d,pass,cut);
}

#endif
