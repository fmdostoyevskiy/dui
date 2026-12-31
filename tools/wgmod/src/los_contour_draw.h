/* Binary triangle clipping: fill vertices all have the same wash alpha, so the
 * visibility edge is geometry, not a transparent-to-opaque gradient. Triangles
 * use the same diagonal as the existing terrain mesh and conservative reduction.
 * This preserves all classified interior islands, including saddle cells. */
static int los_contour_crossing(const los_overlay_frame *frame, u32 a, u32 b, los_overlay_point *out)
{
    if (a > b) { u32 swap = a; a = b; b = swap; }
    const los_overlay_point *pa = &frame->points[a], *pb = &frame->points[b];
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

/* A flat strip from a to b, lifted above the fill and clipped to the disk. */
static int los_contour_strip(void *batch, const los_overlay_frame *frame,
                             const los_overlay_point *a, const los_overlay_point *b,
                             float half_width, float lift, u32 colour, u32 *quads)
{
    float dx = b->position[0]-a->position[0], dy = b->position[1]-a->position[1];
    float squared = dx*dx+dy*dy;
    if (!(squared > .0001f)) return 1;
    float length = wg_sqrt(squared);
    float nx = -dy*half_width/length, ny = dx*half_width/length;
    los_overlay_point points[4];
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
        points[i].position[2] += lift; /* Above fill; no render-thread terrain calls. */
    }
    return los_overlay_add_quad(batch,&points[0],&points[1],&points[2],&points[3],colour,quads);
}

/* The visibility boundary: opaque white, four tactical metres wide. */
static int los_contour_stroke(void *batch, const los_overlay_frame *frame,
                              const los_overlay_point *a, const los_overlay_point *b, u32 *quads)
{
    return los_contour_strip(batch,frame,a,b,frame->header.units_per_metre*2,13,0xFFFFFFFFu,quads);
}

/* Hidden ground carries a world-aligned white grid, like WARNO's grid material.
 * Lines sit at fixed world coordinates, so the pattern stays put while the unit
 * and its lattice move. Each convex hidden polygon contributes the part of every
 * grid line crossing it; collinear pieces from neighbouring polygons abut. */
static u32 los_contour_grid_colour(void)
{ return ((g_los_overlay_opacity*160+50)/100) << 24 | 0x00FFFFFFu; }

static float los_contour_grid_spacing(const los_overlay_frame *frame)
{ return frame->header.units_per_metre*(float)g_los_overlay_grid_metres; }

/* One stretch of the grid line at coordinate c of axis: {along, height} at both ends. */
static int los_contour_grid_line(void *batch, const los_overlay_frame *frame, u32 axis, float c, const float *from,
                                 const float *to, u32 *quads)
{
    los_overlay_point ends[2];
    for (u32 i = 0; i < 2; i++) {
        const float *at = i ? to : from;
        ends[i].position[axis] = c; ends[i].position[1-axis] = at[0]; ends[i].position[2] = at[1];
        ends[i].state = 2;
    }
    return los_contour_strip(batch,frame,&ends[0],&ends[1],frame->header.units_per_metre,6,los_contour_grid_colour(),quads);
}

static int los_contour_grid(void *batch, const los_overlay_frame *frame,
                            const los_overlay_point *polygon, u32 count, u32 *quads)
{
    float spacing = los_contour_grid_spacing(frame);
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
            los_overlay_point ends[2];
            u32 found = 0;
            /* Half-open side test: a line through a vertex or along an edge
             * yields exactly zero or two crossings of a convex polygon. */
            for (u32 i = 0; i < count && found < 2; i++) {
                const los_overlay_point *p = &polygon[i], *q = &polygon[(i+1)%count];
                if ((p->position[axis] < c) == (q->position[axis] < c)) continue;
                float t = (c-p->position[axis])/(q->position[axis]-p->position[axis]);
                for (u32 k = 0; k < 3; k++)
                    ends[found].position[k] = p->position[k]+(q->position[k]-p->position[k])*t;
                ends[found].position[axis] = c;
                ends[found++].state = 2;
            }
            if (found == 2 && g_los_grid_joining) {
                /* A full buffer is drawn and emptied; what the numbering cannot hold is drawn on its own. */
                if (los_grid_add(axis,line,&ends[0],&ends[1])) continue;
                if (g_los_grid.count == LOS_GRID_PIECES) {
                    if (!los_grid_flush(batch,frame,los_contour_grid_line,quads)) return 0;
                    if (los_grid_add(axis,line,&ends[0],&ends[1])) continue;
                }
            }
            if (found == 2 && !los_contour_strip(batch,frame,&ends[0],&ends[1],
                    frame->header.units_per_metre,6,los_contour_grid_colour(),quads)) return 0;
        }
    }
    return 1;
}

enum { LOS_DRAW_FILL, LOS_DRAW_STROKE, LOS_DRAW_GRID };

/* Clipping to the disk. Guard-band lattice points sit at their real XY outside
 * the radius, so rim patches are whole terrain faces; cut them at the circle
 * here. The cut follows the arc in about one-degree pieces, like the rings. */
#define LOS_CLIP_ARC_PIECES 24
#define LOS_CLIP_MAX (4+8+4*LOS_CLIP_ARC_PIECES)
static int los_clip_inside(const los_overlay_frame *frame, const los_overlay_point *p)
{
    float x = p->position[0]-frame->header.origin[0], y = p->position[1]-frame->header.origin[1];
    /* No radius (bare test frames) means no disk to clip to, as in strip(). */
    return !(frame->header.radius > 0) || x*x+y*y <= frame->header.radius*frame->header.radius;
}

/* Parameters t0 <= t1 where segment p->q meets the circle; 0 if it misses. */
static int los_clip_roots(const los_overlay_frame *frame, const los_overlay_point *p,
                          const los_overlay_point *q, float *t0, float *t1)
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

static void los_clip_lerp(const los_overlay_point *p, const los_overlay_point *q, float t,
                          los_overlay_point *out)
{
    for (u32 axis = 0; axis < 3; axis++)
        out->position[axis] = p->position[axis]+(q->position[axis]-p->position[axis])*t;
    out->state = 2;
}

/* Height on the plane of the source lattice triangle, for arc points. */
static float los_clip_plane(const los_overlay_point *t, float x, float y)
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
static u32 los_clip_arc(const los_overlay_frame *frame, const los_overlay_point *plane,
                        const los_overlay_point *from, const los_overlay_point *to,
                        los_overlay_point *out)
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
        los_overlay_point *p = &out[count++];
        p->position[0] = ox+x*(r*.99999988f/length);
        p->position[1] = oy+y*(r*.99999988f/length);
        p->position[2] = los_clip_plane(plane,p->position[0],p->position[1]);
        p->state = 2;
    }
    return count;
}

/* Convex polygon AND disk, still convex and in the same winding. `plane` is
 * the source lattice triangle. Returns the clipped vertex count (0 = gone). */
static u32 los_clip_polygon(const los_overlay_frame *frame, const los_overlay_point *plane,
                            const los_overlay_point *in, u32 count, los_overlay_point *out)
{
    u32 inside = 0;
    for (u32 i = 0; i < count; i++) inside += los_clip_inside(frame,&in[i]);
    if (inside == count) {
        for (u32 i = 0; i < count; i++) out[i] = in[i];
        return count;
    }
    /* Boundary walk: kept vertices plus each crossing, tagged entry or exit. */
    los_overlay_point walk[12];
    u8 kind[12]; /* 0 vertex, 1 entry, 2 exit */
    u32 n = 0;
    for (u32 i = 0; i < count; i++) {
        const los_overlay_point *p = &in[i], *q = &in[(i+1)%count];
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

/* A fan over a convex polygon, two triangles per batch quad. */
static int los_clip_fan(void *batch, const los_overlay_point *polygon, u32 count, u32 *quads)
{
    for (u32 i = 1; i+1 < count; i += 2) {
        /* Map to the batch's 0,3,1 / 0,2,3 winding: (0,i,i+1) and (0,i+1,i+2). */
        const los_overlay_point *last = &polygon[i+2 < count ? i+2 : i+1];
        if (!los_overlay_add_quad(batch,&polygon[0],last,&polygon[i],&polygon[i+1],0,quads)) return 0;
    }
    return 1;
}

static int los_contour_triangle(void *batch, const los_overlay_frame *frame,
                                u32 a, u32 b, u32 c, int pass, u32 *quads)
{
    u32 indices[3] = {a,b,c}, count = 0, crossings = 0;
    los_overlay_point polygon[4], cross[2], clipped[LOS_CLIP_MAX];
    for (u32 i = 0; i < 3; i++) {
        u32 previous = indices[(i+2)%3], current = indices[i];
        const los_overlay_point *p = &frame->points[previous], *q = &frame->points[current];
        if (!los_overlay_surface(p) || !los_overlay_surface(q)) return 1;
        if (p->state != q->state) {
            if (!los_contour_crossing(frame,previous,current,&polygon[count])) return 1;
            cross[crossings++] = polygon[count++];
        }
        if (q->state == 2) polygon[count++] = *q;
    }
    if (pass == LOS_DRAW_STROKE) {
        if (crossings != 2) return 1;
        int in0 = los_clip_inside(frame,&cross[0]), in1 = los_clip_inside(frame,&cross[1]);
        if (!in0 || !in1) {
            float t0, t1;
            if (!los_clip_roots(frame,&cross[0],&cross[1],&t0,&t1)) return 1;
            los_overlay_point ends[2];
            los_clip_lerp(&cross[0],&cross[1],in0 ? 0 : t0,&ends[0]);
            los_clip_lerp(&cross[0],&cross[1],in1 ? 1 : t1,&ends[1]);
            cross[0] = ends[0]; cross[1] = ends[1];
        }
        return los_contour_stroke(batch,frame,&cross[0],&cross[1],quads);
    }
    if (count < 3) return 1;
    const los_overlay_point plane[3] = {frame->points[a],frame->points[b],frame->points[c]};
    count = los_clip_polygon(frame,plane,polygon,count,clipped);
    if (pass == LOS_DRAW_GRID) return los_contour_grid(batch,frame,clipped,count,quads);
    return los_clip_fan(batch,clipped,count,quads);
}

static int los_contour_draw_patch(void *batch, const los_overlay_frame *frame,
                                  const los_overlay_quad *q, int pass, u32 *quads)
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
    const los_overlay_point *a = &frame->points[q->a], *b = &frame->points[q->b];
    const los_overlay_point *c = &frame->points[q->c], *d = &frame->points[q->d];
    /* Whole hidden faces inside the disk; rim faces take the clipped path. */
    if (a->state == 2 && b->state == 2 && c->state == 2 && d->state == 2 &&
        los_clip_inside(frame,a) && los_clip_inside(frame,b) &&
        los_clip_inside(frame,c) && los_clip_inside(frame,d)) {
        if (pass == LOS_DRAW_STROKE) return 1;
        if (pass == LOS_DRAW_FILL) return los_overlay_add_quad(batch,a,b,c,d,0,quads);
        /* Follow the mesh's own a-d diagonal so lines stay on its two planes. */
        const los_overlay_point first[3] = {*a,*d,*b}, second[3] = {*a,*c,*d};
        return los_contour_grid(batch,frame,first,3,quads) && los_contour_grid(batch,frame,second,3,quads);
    }
    return los_contour_triangle(batch,frame,q->a,q->d,q->b,pass,quads) &&
           los_contour_triangle(batch,frame,q->a,q->c,q->d,pass,quads);
}
