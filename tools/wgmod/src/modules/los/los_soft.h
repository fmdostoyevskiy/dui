/* Hidden ground is a field instead of a shape, and once the view rests a finished mesh is cut from it (los_build.h): every lattice point has a depth, its distance to the
 * boundary in cells, above 0 when hidden and below when seen. The render thread lets the depths follow the newest mesh a
 * little in every frame and draws the boundary where they pass 0 (los_soft_draw.h). The lattice lies still in the world
 * however the unit moves, so the boundary slides over the ground instead of jumping from mesh to mesh, and it can lie
 * anywhere between two points.
 *
 * Here: what the worker threads prepare for it, values only, a phase after the other (los_mesh_job.h). Where the boundary
 * crosses between neighbours is traced; the points next to it get their distance from that, the others from theirs. */
#ifndef WGMOD_LOS_SOFT_H
#define WGMOD_LOS_SOFT_H

#define LOS_SOFT_SPREAD 3                /* phases that carry the distance one cell further each */
#define LOS_SOFT_DEEP (LOS_SOFT_SPREAD+1.0f)   /* no depth is more */
#define LOS_SOFT_UNIT 4096.0f
#define LOS_SOFT_FULL .7f                /* cells: what nowhere gets so deep (or so far into the open) is drawn fainter, at rest not at all if also small */
#define LOS_SOFT_SPECK 8                 /* lattice points: small */
/* The picture's disk is a little behind the newest mesh's, and sticks out beside both it and the one before by up to d*d/2R when
 * they are d apart. So that there is ground to draw there, a mesh also has the heights of a band around its disk, and the
 * picture a margin for what the newest mesh has left behind. Further apart than the margin, it does not follow. */
#define LOS_SOFT_NO_HEIGHT 1e9f
static u32 los_soft_margin(u32 cells) { return (cells+63)/64*LOS_SOFT_BLOCK; }        /* cells on each side, whole blocks */
static float los_soft_band(u32 cells) { return (float)((cells+63)/64)+1; }            /* cells; d at most the margin: an eighth of 2R */
static struct {
    /* Where the boundary crosses towards the next point of the row and of the column, in 256ths of a cell; 0: nowhere. */
    u8 right[LOS_OVERLAY_MAX_POINTS], up[LOS_OVERLAY_MAX_POINTS];
    float far[2][LOS_OVERLAY_MAX_POINTS];   /* distances, before they are given a sign; each phase reads one, writes the other */
} g_los_soft_work;

/* Cells up to now, for the last block of a row that is shorter. */
static u32 los_soft_blocks(u32 cells) { return (cells+LOS_SOFT_BLOCK-1)/LOS_SOFT_BLOCK; }

static int los_soft_known(const world_overlay_point *p) { return p->state == 1 || p->state == 2; }

/* The points of a row within the disk: beyond it everything is out of sight, and the rim would look like a boundary. */
static void los_soft_span(const los_overlay_header *h, u32 y, int *from, int *to)
{
    float half = (float)h->cells*.5f, dy = h->grid[1]+((float)y-half)*h->step-h->origin[1];
    float left = h->radius*h->radius-dy*dy, middle = half-(h->grid[0]-h->origin[0])/h->step;
    *from = 1; *to = 0;
    if (left <= 0) return;
    float reach = wg_sqrt(left)/h->step;
    *from = middle > reach ? (int)(middle-reach)+1 : 0; *to = (int)(middle+reach);
    if (*to > (int)h->cells) *to = (int)h->cells;
}

/* The points next to a crossing: as from a straight line through the crossings in the row and in the column. */
static void los_soft_seed(const los_overlay_frame *frame, u32 y)
{
    u32 cells = frame->header.cells, width = cells+1;
    const u8 *right = &g_los_soft_work.right[y*width], *up = &g_los_soft_work.up[y*width];
    float *out = &g_los_soft_work.far[0][y*width];
    for (u32 x = 0; x < width; x++) {
        float in_row = 2, in_column = 2, t;
        if (right[x]) in_row = (float)right[x]/256;
        if (x && right[x-1] && (t = 1-(float)right[x-1]/256) < in_row) in_row = t;
        if (up[x]) in_column = (float)up[x]/256;
        if (y && up[(int)x-(int)width] && (t = 1-(float)up[(int)x-(int)width]/256) < in_column) in_column = t;
        if (in_row > 1 && in_column > 1) out[x] = LOS_SOFT_DEEP;
        else if (in_row > 1 || in_column > 1) out[x] = in_row < in_column ? in_row : in_column;
        else out[x] = in_row*in_column/wg_sqrt(in_row*in_row+in_column*in_column);
    }
}
static void los_soft_spread(const los_overlay_frame *frame, u32 round, u32 y)
{
    u32 cells = frame->header.cells, width = cells+1;
    const float *from = &g_los_soft_work.far[round & 1][y*width];
    const float *below = y ? from-width : from, *above = y < cells ? from+width : from;
    float *to = &g_los_soft_work.far[~round & 1][y*width];
    for (u32 x = 0; x < width; x++) {
        u32 l = x ? x-1 : x, r = x < cells ? x+1 : x;
        float side = from[l] < from[r] ? from[l] : from[r], low = below[l] < below[r] ? below[l] : below[r];
        float high = above[l] < above[r] ? above[l] : above[r], corner = low < high ? low : high, best = from[x];
        if (below[x] < side) side = below[x];
        if (above[x] < side) side = above[x];
        if (side+1 < best) best = side+1;
        if (corner+1.414214f < best) best = corner+1.414214f;
        to[x] = best;
    }
}
/* The depths: the distances with their sign, averaged with the points around. That leaves a straight boundary where it is,
 * rounds its corners, and drops patches smaller than a cell, which come and go with every step of the unit. Outside the
 * disk, where only the rim's last cell is drawn towards: as the points within it nearby. Further out in the band: as the
 * rim in that direction. */
static float los_soft_signed(const los_overlay_frame *frame, const float *far, u32 i)
{ return frame->points[i].state == 2 ? far[i] : -far[i]; }
static void los_soft_row(los_overlay_frame *frame, u32 y)
{
    u32 cells = frame->header.cells, width = cells+1;
    const float *far = g_los_soft_work.far[LOS_SOFT_SPREAD & 1];
    int from[5], to[5];
    for (u32 v = 0; v < 5; v++) {
        from[v] = 1; to[v] = 0;
        if (y+v >= 2 && y+v-2 <= cells) los_soft_span(&frame->header,y+v-2,&from[v],&to[v]);
    }
    for (u32 x = 0; x <= cells; x++) {
        u32 i = y*width+x;
        float depth = 0, all = 0;
        if ((int)x >= from[2] && (int)x <= to[2]) {
            float own = los_soft_signed(frame,far,i);
            for (u32 v = 1; v < 4; v++) for (int at = (int)x-1; at <= (int)x+1; at++) {
                /* A point that is missing counts as its opposite would, so that the sum stays even: as this one. */
                float weight = (v == 2 ? 2.0f : 1.0f)*(at == (int)x ? 2 : 1);
                int known = at >= from[v] && at <= to[v] && 2*(int)x-at >= from[4-v] && 2*(int)x-at <= to[4-v];
                depth += weight*(known ? los_soft_signed(frame,far,(y+v-2)*width+(u32)at) : own); all += weight;
            }
        } else if (los_soft_known(&frame->points[i])) {
            for (u32 v = 0; v < 5; v++) for (int at = (int)x-2; at <= (int)x+2; at++) {
                if (at < from[v] || at > to[v]) continue;
                depth += los_soft_signed(frame,far,(y+v-2)*width+(u32)at); all++;
            }
        }
        /* Too far out for that; a few points there have an answer of their own, for the engine's coarse patches. */
        if (!(all > 0) && frame->points[i].position[2] < LOS_SOFT_NO_HEIGHT) {
            const los_overlay_header *h = &frame->header;
            float half = (float)cells*.5f, mx = half-(h->grid[0]-h->origin[0])/h->step, my = half-(h->grid[1]-h->origin[1])/h->step;
            float dx = (float)x-mx, dy = (float)y-my, out = wg_sqrt(dx*dx+dy*dy), part = out > 0 ? (h->radius/h->step-1)/out : 0;
            int px = (int)(mx+dx*part+.5f), py = (int)(my+dy*part+.5f);
            if (part > 0 && part < 1 && px >= 0 && py >= 0 && px <= (int)cells && py <= (int)cells &&
                los_soft_known(&frame->points[(u32)py*width+(u32)px])) {
                depth = los_soft_signed(frame,far,(u32)py*width+(u32)px); all = 1;
            }
        }
        if (!(all > 0)) { depth = -LOS_SOFT_DEEP; all = 1; }
        frame->depth[i] = (short)(depth/all*LOS_SOFT_UNIT);
    }
}

/* For the finished mesh, which has one strength only: small areas that are nowhere deep, hidden ones first, go over to
 * what is around them. Else a gap narrower than a cell ends in a row of specks. What hangs together with more stays whole. */
static void los_soft_specks(los_overlay_frame *frame)
{
    u32 cells = frame->header.cells, width = cells+1, count = width*width;
    const short full = (short)(LOS_SOFT_FULL*LOS_SOFT_UNIT);
    u8 *met = g_los_soft_work.right;                            /* both are free again by now */
    u32 *area = (u32 *)g_los_soft_work.far[0];
    short *depth = frame->depth;
    memset(met,0,count);
    for (int hidden = 1; hidden >= 0; hidden--) for (u32 first = 0; first < count; first++) {
        #define SHALLOW(i) (hidden ? depth[i] > 0 && depth[i] < full : depth[i] <= 0 && depth[i] > -full)
        if (met[first] == 1+hidden || !SHALLOW(first)) continue;
        u32 size = 1;
        int keep = 0;
        area[0] = first; met[first] = (u8)(1+hidden);
        for (u32 n = 0; n < size; n++) {
            /* The neighbours it is drawn joined to: along the row, the column and the cells' diagonal. */
            u32 i = area[n], x = i%width, y = i/width, next[6], ways = 0;
            if (x) next[ways++] = i-1;
            if (x < cells) next[ways++] = i+1;
            if (y) next[ways++] = i-width;
            if (y < cells) next[ways++] = i+width;
            if (y && x < cells) next[ways++] = i-cells;
            if (y < cells && x) next[ways++] = i+cells;
            for (u32 k = 0; k < ways; k++) {
                u32 j = next[k];
                if ((depth[j] > 0) != hidden) continue;
                if (!SHALLOW(j)) { keep = 1; continue; }
                if (met[j] == 1+hidden) continue;
                met[j] = (u8)(1+hidden); area[size++] = j;
            }
        }
        if (!keep && size < LOS_SOFT_SPECK) for (u32 n = 0; n < size; n++) {
            short *d = &depth[area[n]];
            *d = (short)(*d ? -*d : 1);
        }
        #undef SHALLOW
    }
}

/* How coarsely a block's ground can be drawn: in squares of so many cells, no corner further from the ground than the
 * finished mesh's own patches may be (los_build.h). 0: it is not all there. Also the heights it lies between. */
static void los_soft_block(los_overlay_frame *frame, u32 bx, u32 by)
{
    u32 cells = frame->header.cells, width = cells+1, x0 = bx*LOS_SOFT_BLOCK, y0 = by*LOS_SOFT_BLOCK;
    los_soft_ground *g = &frame->ground[by*los_soft_blocks(cells)+bx];
    int whole = x0+LOS_SOFT_BLOCK <= cells && y0+LOS_SOFT_BLOCK <= cells;
    const world_overlay_point *p = &frame->points[y0*width+x0];
    g->low = 1e9f; g->high = -1e9f;
    for (u32 y = 0; y <= LOS_SOFT_BLOCK && y0+y <= cells; y++) for (u32 x = 0; x <= LOS_SOFT_BLOCK && x0+x <= cells; x++) {
        const world_overlay_point *q = &p[y*width+x];
        if (!(q->position[2] < LOS_SOFT_NO_HEIGHT)) { whole = 0; continue; }
        if (q->position[2] < g->low) g->low = q->position[2];
        if (q->position[2] > g->high) g->high = q->position[2];
    }
    g->stride = (u32)whole;
    for (u32 s = 2; whole && s <= LOS_SOFT_BLOCK; s *= 2) {
        for (u32 y = 0; y <= LOS_SOFT_BLOCK; y++) for (u32 x = 0; x <= LOS_SOFT_BLOCK; x++) {
            u32 cx = x/s*s, cy = y/s*s;
            if (cx == LOS_SOFT_BLOCK) cx -= s;
            if (cy == LOS_SOFT_BLOCK) cy -= s;
            float u = (float)(x-cx)/(float)s, v = (float)(y-cy)/(float)s;
            float b = p[cy*width+cx].position[2], d = p[cy*width+cx+s].position[2];
            float a = p[(cy+s)*width+cx].position[2], c = p[(cy+s)*width+cx+s].position[2];
            float plane = u+v <= 1 ? b+(d-b)*u+(a-b)*v : c+(a-c)*(1-u)+(d-c)*(1-v);   /* cut from a to d, as it is drawn */
            float above = p[y*width+x].position[2]-plane;
            if (above > 13 || above < -LOS_GRID_OVER) whole = 0;
        }
        if (whole) g->stride = s;
    }
}
#endif
