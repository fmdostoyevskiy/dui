/* The moving picture (los_soft.h), on the render thread: its depths follow the newest mesh in every frame, and fill,
 * grid and boundary are made from them there and then, cut where the depth passes 0. When the view has come to rest the finished mesh
 * (los_build.h), cut at the same depths, takes its place, and nothing is made any more. */
#ifndef WGMOD_LOS_SOFT_DRAW_H
#define WGMOD_LOS_SOFT_DRAW_H

#define LOS_SOFT_DELAY_MS 120.0f         /* how far the picture is behind, until the meshes' own pace is known */
#define LOS_SOFT_DELAY_LEAST 70.0f
#define LOS_SOFT_SPARE_MS 30.0f
#define LOS_SOFT_DELAY_MOST 300.0f
#define LOS_SOFT_SLEW .1f                /* the most its clock runs fast or slow to change that */
#define LOS_SOFT_REST_MS 180.0f          /* the finished mesh comes in */
#define LOS_SOFT_LEAVE_MS 90.0f          /* and goes */
#define LOS_SOFT_POINTS 256
#define LOS_STROKE 2.0f                  /* metres each side of the boundary, to the middle of the line's soft edges */
#define LOS_STROKE_SOFT 1.4f             /* how wide those are at least; else a pixel */
enum { LOS_SOFT_OPEN, LOS_SOFT_HIDDEN, LOS_SOFT_SOLID, LOS_SOFT_BOTH };   /* a block: solid is hidden at full strength */
#define LOS_SOFT_SIDE_BLOCKS (LOS_SOFT_BLOCKS+2*(LOS_OVERLAY_MAX_CELLS/64))
#define LOS_SOFT_SIDE (LOS_SOFT_SIDE_BLOCKS*LOS_SOFT_BLOCK+1)
static struct {
    int on;                              /* of the frame being drawn; 0: a mesh without a field */
    u32 sequence, settled;               /* settled: the sequence whose values have all arrived */
    /* The newest mesh's, but for cells: the picture is los_soft_margin wider on each side. What the mesh does not reach stays as
     * it was, ground and all, until the disk on screen has left it too: without its ground it was drawn in columns. */
    los_overlay_header header;
    float centre[2], radius;             /* of the disk, following too */
    u32 now;                             /* which of the two holds the picture; the other is for moving it */
    float value[2][LOS_SOFT_SIDE*LOS_SOFT_SIDE], target[LOS_SOFT_SIDE*LOS_SOFT_SIDE];
    float ground[2][LOS_SOFT_SIDE*LOS_SOFT_SIDE];   /* heights, or LOS_SOFT_NO_HEIGHT: nothing is drawn there */
    los_soft_ground block[LOS_SOFT_SIDE_BLOCKS*LOS_SOFT_SIDE_BLOCKS];
    float rest;                          /* 0: only the field, 1: only the finished mesh */
    long long last;
    /* The clock the picture is played by. It goes evenly, delay behind the real one, and shows at each moment what was seen
     * then: on the straight line from what is on screen to the newest mesh, which belongs to the moment seen. Always being
     * pulled towards the newest mesh instead, fast at first and ever slower, the view of a helicopter went in surges. */
    long long seen; float delay, wanted;
    u8 kind[LOS_SOFT_SIDE_BLOCKS*LOS_SOFT_SIDE_BLOCKS];   /* this frame's, per block */
} g_los_soft;
/* On its way into the batch. */
static struct {
    void *batch; const float *camera;
    float eye[3], pull;                  /* los_pull */
    u32 white;                           /* what white stands for: los_layer_white */
    u32 points, quads, flushes;
    float at[LOS_SOFT_POINTS][3]; u32 colour[LOS_SOFT_POINTS];
    u8 quad[LOS_BATCH_QUADS][4];
} g_los_soft_out;

static int los_soft_flush(void)
{
    u32 points = g_los_soft_out.points, quads = g_los_soft_out.quads;
    g_los_soft_out.points = g_los_soft_out.quads = 0; g_los_soft_out.flushes++;
    if (!quads) return 1;
    long long start = los_profile_begin();
    void *batch = g_los_soft_out.batch;
    u32 *vtable = (u32 *)(*(u32 *)batch);
    los_mesh_allocation allocation;
    memset(&allocation,0,sizeof allocation);
    ((fn_los_mesh_allocate)vtable[0])(batch,&allocation,points,quads*6,0,0);
    int valid = los_mesh_allocated(&allocation,points);
    if (valid) {
        los_mesh_vertex *v = (los_mesh_vertex *)allocation.vertices;
        for (u32 i = 0; i < points; i++) {
            float p[3] = {g_los_soft_out.at[i][0],g_los_soft_out.at[i][1],g_los_soft_out.at[i][2]+26};
            los_pulled(p,g_los_soft_out.eye,g_los_soft_out.pull);
            los_mesh_point(v++,p[0],p[1],p[2],los_layer_tint(g_los_soft_out.colour[i],g_los_soft_out.white));
        }
        for (u32 i = 0; i < quads; i++) los_mesh_quad_corners(&allocation,i,g_los_soft_out.quad[i]);
    }
    ((fn_los_mesh_commit)vtable[2])(batch,allocation.handle);
    los_profile_end(start,&g_los_profile_render.submit_us,&g_los_profile_render.batches);
    if (g_los_profile) g_los_profile_render.corners += points;
    return valid;
}
static int los_soft_room(u32 points, u32 quads)
{ return g_los_soft_out.points+points <= LOS_SOFT_POINTS && g_los_soft_out.quads+quads <= LOS_BATCH_QUADS ? 1 : los_soft_flush(); }

static void los_soft_begin(void *batch, const float *camera, int pass)
{
    g_los_soft_out.batch = batch; g_los_soft_out.points = g_los_soft_out.quads = 0; g_los_soft_out.camera = camera;
    g_los_soft_out.pull = los_pull(pass,g_los_soft_out.eye); g_los_soft_out.white = los_layer_white((u32)pass);
}

static u32 los_soft_colour(float alpha) { return (u32)(alpha*255+.5f) << 24 | 0xFFFFFF; }
/* h: where the map's border can run through the cell, to stay within; else 0. */
static u32 los_soft_point(const los_overlay_header *h, float x, float y, float z, u32 colour)
{
    u32 i = g_los_soft_out.points++;
    float *p = g_los_soft_out.at[i];
    p[0] = x; p[1] = y; p[2] = z;
    if (h) los_border_clamp(h,p);
    g_los_soft_out.colour[i] = colour;
    return i;
}
static void los_soft_quad(u32 a, u32 b, u32 c, u32 d)
{
    u8 *q = g_los_soft_out.quad[g_los_soft_out.quads++];
    q[0] = (u8)a; q[1] = (u8)b; q[2] = (u8)c; q[3] = (u8)d;
}

/* ---- following ---- */

/* From one reading of the performance counter to a later one. */
static float los_soft_ms(long long from, long long to) { return to > from ? (float)los_elapsed_us(from,to)/1000 : 0; }

/* Where the picture so far has point (x,y) of a lattice h: its depth there, in h's cells, and its ground; 0: nowhere. */
static int los_soft_before(const los_overlay_header *h, u32 x, u32 y, float *depth, float *ground)
{
    const los_overlay_header *was = &g_los_soft.header;
    const float *value = g_los_soft.value[g_los_soft.now], *z = g_los_soft.ground[g_los_soft.now];
    u32 width = was->cells+1;
    float half = (float)h->cells*.5f, scale = was->step/h->step, at[2];
    u32 first[2];
    for (u32 i = 0; i < 2; i++) {
        at[i] = (h->grid[i]+((float)(i ? y : x)-half)*h->step-was->grid[i])/was->step+(float)was->cells*.5f;
        if (!(at[i] >= 0 && at[i] < (float)was->cells)) return 0;
        first[i] = (u32)at[i]; at[i] -= (float)first[i];
    }
    u32 i = first[1]*width+first[0];
    float a = at[0], b = at[1];
    if (!(z[i] < LOS_SOFT_NO_HEIGHT && z[i+1] < LOS_SOFT_NO_HEIGHT && z[i+width] < LOS_SOFT_NO_HEIGHT && z[i+width+1] < LOS_SOFT_NO_HEIGHT)) return 0;
    float d = ((value[i]*(1-a)+value[i+1]*a)*(1-b)+(value[i+width]*(1-a)+value[i+width+1]*a)*b)*scale;
    *depth = d > LOS_SOFT_DEEP ? LOS_SOFT_DEEP : d < -LOS_SOFT_DEEP ? -LOS_SOFT_DEEP : d;
    *ground = (z[i]*(1-a)+z[i+1]*a)*(1-b)+(z[i+width]*(1-a)+z[i+width+1]*a)*b;
    return 1;
}

/* The picture on the newest mesh's lattice. What it has already stays and then follows; what has come into reach starts as
 * it is; what the mesh does not reach stays. kept: there is a picture to go on with. */
static void los_soft_move(const los_overlay_frame *frame, int kept)
{
    const los_overlay_header *h = &frame->header, *was = &g_los_soft.header;
    static los_overlay_header next;
    u32 margin = los_soft_margin(h->cells), width = h->cells+1, from = g_los_soft.now, to = from^1;
    next = *h; next.cells = h->cells+2*margin;
    int side = (int)next.cells+1, same = kept && was->step == h->step && was->cells == next.cells;
    /* On a lattice of the same width only the numbers are others; on another (los_mesh_reach) the picture lies between its points. */
    float mx = same ? (h->grid[0]-was->grid[0])/h->step : 0, my = same ? (h->grid[1]-was->grid[1])/h->step : 0;
    int dx = (int)(mx+(mx < 0 ? -.5f : .5f)), dy = (int)(my+(my < 0 ? -.5f : .5f));
    for (int y = 0; y < side; y++) {
        float *value = &g_los_soft.value[to][y*side], *ground = &g_los_soft.ground[to][y*side], *target = &g_los_soft.target[y*side];
        int oy = y+dy, inside = y >= (int)margin && y < side-(int)margin, before = same && oy >= 0 && oy < side;
        u32 row = inside ? ((u32)y-margin)*width : 0;
        for (int x = 0; x < side; x++) {
            float depth = -LOS_SOFT_DEEP, z = LOS_SOFT_NO_HEIGHT;
            int ox = x+dx;
            if (before && ox >= 0 && ox < side) { depth = g_los_soft.value[from][oy*side+ox]; z = g_los_soft.ground[from][oy*side+ox]; }
            else if (kept && !same) los_soft_before(&next,(u32)x,(u32)y,&depth,&z);
            int known = z < LOS_SOFT_NO_HEIGHT;
            target[x] = depth;
            if (inside && x >= (int)margin && x < side-(int)margin) {
                u32 i = row+(u32)x-margin;
                float here = frame->points[i].position[2];
                if (here < LOS_SOFT_NO_HEIGHT) {
                    target[x] = (float)frame->depth[i]*(1/LOS_SOFT_UNIT);
                    if (!known) depth = target[x];
                    z = here;
                }
            }
            value[x] = depth; ground[x] = z;
        }
    }
    g_los_soft.header = next; g_los_soft.now = to;
    /* The blocks: as the mesh has them where it has all of one. */
    u32 blocks = los_soft_blocks(next.cells), own = los_soft_blocks(h->cells), skip = margin/LOS_SOFT_BLOCK;
    for (u32 by = 0; by < blocks; by++) for (u32 bx = 0; bx < blocks; bx++) {
        los_soft_ground *g = &g_los_soft.block[by*blocks+bx];
        if (bx >= skip && by >= skip && bx-skip < own && by-skip < own && frame->ground[(by-skip)*own+bx-skip].stride) {
            *g = frame->ground[(by-skip)*own+bx-skip];
            continue;
        }
        g->low = 1e9f; g->high = -1e9f; g->stride = 1;
        for (u32 y = by*LOS_SOFT_BLOCK; y <= (by+1)*LOS_SOFT_BLOCK && y <= next.cells; y++)
            for (u32 x = bx*LOS_SOFT_BLOCK; x <= (bx+1)*LOS_SOFT_BLOCK && x <= next.cells; x++) {
                float z = g_los_soft.ground[to][y*(u32)side+x];
                if (!(z < LOS_SOFT_NO_HEIGHT)) { g->stride = 0; continue; }
                if (z < g->low) g->low = z;
                if (z > g->high) g->high = z;
            }
    }
}

/* A new mesh is on the render thread. follows: it continues the picture on screen. */
static void los_soft_take(const los_overlay_frame *frame, int follows)
{
    const los_overlay_header *h = &frame->header;
    if (!h->active || !h->field) { g_los_soft.on = 0; return; }
    /* On arrival the picture should just have got to the mesh before this one: then it never has to wait. A little further
     * behind it does not quite get there, and what shows in a single mesh only stays faint. */
    long long now;
    QueryPerformanceCounter(&now);
    if (!g_los_soft.on || !(g_los_soft.delay > 0)) g_los_soft.delay = g_los_soft.wanted = LOS_SOFT_DELAY_MS;
    else if (follows && los_soft_ms(g_los_soft.seen,h->seen) < LOS_SOFT_DELAY_MOST) {
        float need = los_soft_ms(g_los_soft.seen,now)+LOS_SOFT_SPARE_MS;
        g_los_soft.wanted = need > g_los_soft.wanted ? need : g_los_soft.wanted+(need-g_los_soft.wanted)*.05f;
        if (g_los_soft.wanted < LOS_SOFT_DELAY_LEAST) g_los_soft.wanted = LOS_SOFT_DELAY_LEAST;
        if (g_los_soft.wanted > LOS_SOFT_DELAY_MOST) g_los_soft.wanted = LOS_SOFT_DELAY_MOST;
    }
    g_los_soft.seen = h->seen;
    /* Too far off, and there would be no ground for some of the way. */
    float dx = h->origin[0]-g_los_soft.centre[0], dy = h->origin[1]-g_los_soft.centre[1], most = (float)los_soft_margin(h->cells)*h->step;
    int kept = follows && g_los_soft.on && g_los_soft.header.cells == h->cells+2*los_soft_margin(h->cells) && dx*dx+dy*dy < most*most;
    los_soft_move(frame,kept);
    if (!kept) {
        g_los_soft.centre[0] = h->origin[0]; g_los_soft.centre[1] = h->origin[1]; g_los_soft.radius = h->radius;
        g_los_soft.rest = h->soft ? 0 : 1;
    }
    g_los_soft.on = 1; g_los_soft.sequence = h->sequence;
}

static void los_soft_step(const los_overlay_frame *frame)
{
    long long now;
    QueryPerformanceCounter(&now);
    float ms = (float)los_elapsed_us(g_los_soft.last,now)/1000;
    g_los_soft.last = now;
    if (!g_los_soft.on) return;
    if (ms > 100) ms = 100;
    /* This frame's share of what is left of the way. */
    float slew = ms*LOS_SOFT_SLEW, off = g_los_soft.wanted-g_los_soft.delay, left = g_los_soft.delay-los_soft_ms(g_los_soft.seen,now);
    off = off > slew ? slew : off < -slew ? -slew : off;
    g_los_soft.delay += off;
    if (left < LOS_SOFT_SPARE_MS) left = LOS_SOFT_SPARE_MS;      /* a mesh that came too late is not jumped to */
    float step = ms-off, part = step/(left+step), *value = g_los_soft.value[g_los_soft.now];
    const float *target = g_los_soft.target;
    u32 count = (g_los_soft.header.cells+1)*(g_los_soft.header.cells+1);
    if (frame->header.soft) {
        g_los_soft.rest -= ms/LOS_SOFT_LEAVE_MS;
        if (g_los_soft.rest < 0) g_los_soft.rest = 0;
    } else {
        g_los_soft.rest += ms/LOS_SOFT_REST_MS;
        if (g_los_soft.rest > 1) g_los_soft.rest = 1;
        if (g_los_soft.rest == 1) part = 1;      /* not seen now: ready for the next move */
    }
    if (part < 1) for (u32 i = 0; i < count; i++) value[i] += (target[i]-value[i])*part;
    else if (g_los_soft.settled != g_los_soft.sequence) {
        memcpy(value,target,count*sizeof value[0]);
        g_los_soft.settled = g_los_soft.sequence;
    }
    for (u32 i = 0; i < 2; i++) g_los_soft.centre[i] += (frame->header.origin[i]-g_los_soft.centre[i])*part;
    g_los_soft.radius += (frame->header.radius-g_los_soft.radius)*part;
}

/* ---- drawing ---- */

/* How far within the disk's rim a place lies; below 0: beyond it. Along a cell's edge as good as even. */
static float los_soft_within(float x, float y)
{
    float dx = x-g_los_soft.centre[0], dy = y-g_los_soft.centre[1];
    return g_los_soft.radius-wg_sqrt(dx*dx+dy*dy);
}

/* Whether a cell from this corner on lies beyond the rim with all four. */
static int los_soft_beyond(const los_overlay_header *h, float x, float y)
{
    float half = h->step*.5f, dx = x+half-g_los_soft.centre[0], dy = y+half-g_los_soft.centre[1];
    dx = (dx < 0 ? -dx : dx)-half; dy = (dy < 0 ? -dy : dy)-half;
    return dx*dx+dy*dy >= g_los_soft.radius*g_los_soft.radius;
}

typedef struct {
    u32 x, y, stride, width; const float *ground, *value; float at[2], low;
    u8 rim, solid, holes;                /* rim: the disk ends here; holes: some of the ground is missing */
    const los_overlay_header *cut;       /* the header when the map ends here, for los_soft_point */
} los_soft_part;

/* Whether the ground of the cell at a point is all there. */
static int los_soft_whole(const los_soft_part *b, u32 at)
{
    const float *z = &b->ground[at];
    return !b->holes || (z[0] < LOS_SOFT_NO_HEIGHT && z[1] < LOS_SOFT_NO_HEIGHT && z[b->width] < LOS_SOFT_NO_HEIGHT && z[b->width+1] < LOS_SOFT_NO_HEIGHT);
}

/* Block n of the picture, when anything of it can show. */
static int los_soft_open(u32 n, los_soft_part *out)
{
    const los_overlay_header *h = &g_los_soft.header;
    u32 blocks = los_soft_blocks(h->cells);
    const los_soft_ground *g = &g_los_soft.block[n];
    if (g_los_soft.kind[n] == LOS_SOFT_OPEN || g->low > g->high) return 0;
    out->x = n%blocks*LOS_SOFT_BLOCK; out->y = n/blocks*LOS_SOFT_BLOCK; out->width = h->cells+1;
    out->ground = &g_los_soft.ground[g_los_soft.now][out->y*out->width+out->x];
    out->value = &g_los_soft.value[g_los_soft.now][out->y*out->width+out->x];
    float half = (float)h->cells*.5f, size = h->step*LOS_SOFT_BLOCK;
    out->at[0] = h->grid[0]+((float)out->x-half)*h->step; out->at[1] = h->grid[1]+((float)out->y-half)*h->step;
    float box[2][3] = {{out->at[0],out->at[1],g->low},{out->at[0]+size,out->at[1]+size,g->high}};
    if (h->bordered) for (u32 i = 0; i < 2; i++) if (box[1][i] <= h->border[0][i] || box[0][i] >= h->border[1][i]) return 0;
    if (g_los_soft_out.camera && !los_record_visible(g_los_soft_out.camera,box)) return 0;
    float far = 0;
    for (u32 i = 0; i < 2; i++) {
        float low = box[0][i]-g_los_soft.centre[i], high = box[1][i]-g_los_soft.centre[i];
        far += low*low > high*high ? low*low : high*high;
    }
    out->low = g->low;
    out->rim = far > g_los_soft.radius*g_los_soft.radius;
    out->holes = !g->stride;
    out->solid = !out->rim && !out->holes && g_los_soft.kind[n] == LOS_SOFT_SOLID;
    out->cut = 0;
    if (h->bordered) for (u32 i = 0; i < 2; i++)
        if (box[0][i] < h->border[0][i]+h->step || box[1][i] > h->border[1][i]-h->step) out->cut = h;
    out->stride = out->solid ? g->stride : 1;
    return 1;
}
static u32 los_soft_side(const los_overlay_header *h, u32 from)
{ return h->cells-from < LOS_SOFT_BLOCK ? h->cells-from : LOS_SOFT_BLOCK; }

/* How much of the full colour a point gets. side 1: as hidden ground, -1: as open ground. An area that is just coming up or
 * going is nowhere deep and shows faintly, its boundary with it; next to any other, even the boundary is at full strength. */
static float los_soft_strength(const los_soft_part *b, const los_overlay_header *h, u32 x, u32 y, float side)
{
    u32 cells = h->cells, gx = b->x+x, gy = b->y+y;
    const float *v = &b->value[y*b->width+x];
    float most = *v*side;
    if (most >= LOS_SOFT_FULL) return 1;
    int w = (int)b->width, left = gx ? -1 : 0, right = gx < cells, below = gy ? -w : 0, above = gy < cells ? w : 0;
    int around[8] = {left,right,below,above,below+left,above+right,below+right,above+left};
    for (u32 i = 0; i < 8; i++) {
        float n = v[around[i]]*side;
        if (n >= LOS_SOFT_FULL) return 1;
        if (n > most) most = n;
    }
    return most <= 0 ? 0 : most/LOS_SOFT_FULL;
}

/* A cell's corners, and the two triangles it is drawn as. */
static const u8 g_los_soft_corner[4][2] = {{0,0},{1,0},{1,1},{0,1}}, g_los_soft_triangle[2][3] = {{0,1,3},{2,3,1}};
/* What of a block is in the batch already, as its number there and 1 more: corners, and the boundary's crossings of the
 * lines to the next point of the row and of the column and of the cells' diagonals. */
#define LOS_SOFT_ROW (LOS_SOFT_BLOCK+1)
typedef struct { u32 flushes; short corner[LOS_SOFT_ROW*LOS_SOFT_ROW], crossing[3][LOS_SOFT_ROW*LOS_SOFT_ROW]; } los_soft_seen;
static int los_soft_cell_room(los_soft_seen *seen, u32 points, u32 quads)
{
    if (!los_soft_room(points,quads)) return 0;
    if (seen->flushes != g_los_soft_out.flushes) { memset(seen,0,sizeof *seen); seen->flushes = g_los_soft_out.flushes; }
    return 1;
}
static short *los_soft_crossing_seen(los_soft_seen *seen, u32 cell, u32 i, u32 j)
{
    if (i+j == 4) return &seen->crossing[2][cell];              /* 1 and 3 */
    if (i+j == 1) return &seen->crossing[0][cell];
    if (i+j == 5) return &seen->crossing[0][cell+LOS_SOFT_ROW];
    return &seen->crossing[1][i == 1 || j == 1 ? cell+1 : cell];   /* 1 and 2, or 0 and 3 */
}

/* The boundary on the line between two points of a cell, the same for every cell that has them, and worked out once a frame:
 * the fill, which comes first, leaves it for the line. uphill: the way into hidden ground. */
typedef struct { u32 key; float at[3], uphill[2], hidden, open; } los_soft_crossing;
#define LOS_SOFT_CROSSINGS 32768         /* more are worked out again each time */
static struct {
    u32 count;
    u32 place[3][LOS_SOFT_SIDE*LOS_SOFT_SIDE];    /* where in list, if its key says so too: never cleared */
    los_soft_crossing list[LOS_SOFT_CROSSINGS+1];
} g_los_soft_crossings;

static const los_soft_crossing *los_soft_cross(const los_soft_part *b, const los_overlay_header *h, u32 x, u32 y, u32 i, u32 j)
{
    /* Of the two the one in the lower row, or first in its row; way: to the next of the row or the column, or across the cell. */
    if (g_los_soft_corner[j][1] < g_los_soft_corner[i][1] || (g_los_soft_corner[j][1] == g_los_soft_corner[i][1] && g_los_soft_corner[j][0] < g_los_soft_corner[i][0])) {
        u32 swap = i; i = j; j = swap;
    }
    u32 p[2][2] = {{x+g_los_soft_corner[i][0],y+g_los_soft_corner[i][1]},{x+g_los_soft_corner[j][0],y+g_los_soft_corner[j][1]}};
    u32 way = p[0][1] == p[1][1] ? 0 : p[0][0] == p[1][0] ? 1 : 2;
    u32 at[2] = {p[0][1]*b->width+p[0][0],p[1][1]*b->width+p[1][0]};
    u32 point = b->y*b->width+b->x+at[0], key = way*(LOS_SOFT_SIDE*LOS_SOFT_SIDE)+point, n = g_los_soft_crossings.place[way][point];
    los_soft_crossing *out = &g_los_soft_crossings.list[n < g_los_soft_crossings.count ? n : LOS_SOFT_CROSSINGS];
    if (n < g_los_soft_crossings.count && out->key == key) return out;
    if (g_los_soft_crossings.count < LOS_SOFT_CROSSINGS) {
        g_los_soft_crossings.place[way][point] = g_los_soft_crossings.count;
        out = &g_los_soft_crossings.list[g_los_soft_crossings.count++];
    } else out = &g_los_soft_crossings.list[LOS_SOFT_CROSSINGS];
    out->key = key;
    float v0 = b->value[at[0]], v1 = b->value[at[1]], t = v0/(v0-v1);
    u32 dark = v0 > 0 ? 0 : 1;
    for (u32 k = 0; k < 2; k++) out->at[k] = b->at[k]+((float)p[0][k]+((float)p[1][k]-(float)p[0][k])*t)*h->step;
    float z = b->ground[at[0]];
    out->at[2] = z+(b->ground[at[1]]-z)*t;
    out->hidden = los_soft_strength(b,h,p[dark][0],p[dark][1],1);
    out->open = los_soft_strength(b,h,p[!dark][0],p[!dark][1],-1);
    float slope[2][2];
    for (u32 k = 0; k < 2; k++) {
        const float *v = &b->value[at[k]];
        u32 gx = b->x+p[k][0], gy = b->y+p[k][1];
        slope[k][0] = (gx < h->cells ? v[1] : *v)-(gx ? v[-1] : *v);
        slope[k][1] = (gy < h->cells ? v[b->width] : *v)-(gy ? v[-(int)b->width] : *v);
    }
    for (u32 k = 0; k < 2; k++) out->uphill[k] = slope[0][k]+(slope[1][k]-slope[0][k])*t;
    return out;
}

/* A cell at the disk's rim: of its hidden part only what lies within. Cut straight across, which over a cell is the circle
 * itself; the corners are sent once it is known that they are left. number: as in los_soft_seen, or null. */
typedef struct { float at[3], part, within; short *number; } los_soft_end;
static void los_soft_fill_rim(const los_soft_part *b, los_soft_seen *seen, u32 x, u32 y, const float *v, float alpha)
{
    const los_overlay_header *h = &g_los_soft.header;
    u32 cell = y*LOS_SOFT_ROW+x;
    for (u32 k = 0; k < 2; k++) {
        los_soft_end shape[4], kept[5];
        u32 sides = 0, n = 0;
        for (u32 i = 0; i < 3; i++) {
            u32 from = g_los_soft_triangle[k][i], to = g_los_soft_triangle[k][(i+1)%3];
            if (v[from] > 0) {
                u32 px = x+g_los_soft_corner[from][0], py = y+g_los_soft_corner[from][1];
                shape[sides++] = (los_soft_end){{b->at[0]+(float)px*h->step,b->at[1]+(float)py*h->step,b->ground[py*b->width+px]},
                                                los_soft_strength(b,h,px,py,1),0,&seen->corner[py*LOS_SOFT_ROW+px]};
            }
            if ((v[from] > 0) == (v[to] > 0)) continue;
            const los_soft_crossing *c = los_soft_cross(b,h,x,y,from,to);
            shape[sides++] = (los_soft_end){{c->at[0],c->at[1],c->at[2]},c->hidden,0,los_soft_crossing_seen(seen,cell,from,to)};
        }
        for (u32 i = 0; i < sides; i++) shape[i].within = los_soft_within(shape[i].at[0],shape[i].at[1]);
        for (u32 i = 0; i < sides && n < 4; i++) {
            const los_soft_end *p = &shape[i], *q = &shape[(i+1)%sides];
            if (p->within >= 0) kept[n++] = *p;
            if ((p->within >= 0) == (q->within >= 0)) continue;
            if (p->within < 0) { const los_soft_end *swap = p; p = q; q = swap; }      /* always from within: a neighbour gets the same */
            float t = p->within/(p->within-q->within);
            los_soft_end *e = &kept[n++];
            for (u32 a = 0; a < 3; a++) e->at[a] = p->at[a]+(q->at[a]-p->at[a])*t;
            e->part = p->part+(q->part-p->part)*t; e->number = 0;
        }
        if (n < 3) continue;
        u32 number[5];
        for (u32 i = 0; i < n; i++) {
            short *known = kept[i].number;
            if (known && *known) { number[i] = (u32)*known-1; continue; }
            number[i] = los_soft_point(b->cut,kept[i].at[0],kept[i].at[1],kept[i].at[2],los_soft_colour(kept[i].part*alpha));
            if (known) *known = (short)(1+number[i]);
        }
        los_soft_quad(number[n > 3 ? 3 : 2],number[0],number[2],number[1]);
        if (n > 4) los_soft_quad(number[4],number[0],number[4],number[3]);
    }
}

static int los_soft_fill(const los_soft_part *b, float alpha)
{
    const los_overlay_header *h = &g_los_soft.header;
    u32 s = b->stride, nx = los_soft_side(h,b->x)/s, ny = los_soft_side(h,b->y)/s;
    if (b->solid) {
        if (!los_soft_room((nx+1)*(ny+1),nx*ny)) return 0;
        u32 first = g_los_soft_out.points, colour = los_soft_colour(alpha);
        for (u32 y = 0; y <= ny; y++) for (u32 x = 0; x <= nx; x++)
            los_soft_point(b->cut,b->at[0]+(float)(x*s)*h->step,b->at[1]+(float)(y*s)*h->step,b->ground[y*s*b->width+x*s],colour);
        for (u32 y = 0; y < ny; y++) for (u32 x = 0; x < nx; x++) {
            u32 n = first+y*(nx+1)+x;
            los_soft_quad(n+nx+1,n,n+nx+2,n+1);
        }
        return 1;
    }
    los_soft_seen seen;
    seen.flushes = g_los_soft_out.flushes-1;
    for (u32 y = 0; y < ny; y++) for (u32 x = 0; x < nx; x++) {
        const float *row = &b->value[y*b->width+x];
        float v[4] = {row[0],row[1],row[b->width+1],row[b->width]};
        u32 hidden = (v[0] > 0)+(v[1] > 0)+(v[2] > 0)+(v[3] > 0), number[4], cell = y*LOS_SOFT_ROW+x;
        if (!hidden || (b->rim && los_soft_beyond(h,b->at[0]+(float)x*h->step,b->at[1]+(float)y*h->step)) || !los_soft_whole(b,y*b->width+x)) continue;
        if (!los_soft_cell_room(&seen,13,4)) return 0;
        if (b->rim) { los_soft_fill_rim(b,&seen,x,y,v,alpha); continue; }
        for (u32 i = 0; i < 4; i++) {
            u32 px = x+g_los_soft_corner[i][0], py = y+g_los_soft_corner[i][1];
            short *n = &seen.corner[py*LOS_SOFT_ROW+px];
            if (!(v[i] > 0)) continue;
            if (!*n) {
                float part = los_soft_strength(b,h,px,py,1), cx = b->at[0]+(float)px*h->step, cy = b->at[1]+(float)py*h->step;
                *n = (short)(1+los_soft_point(b->cut,cx,cy,b->ground[py*b->width+px],los_soft_colour(part*alpha)));
            }
            number[i] = (u32)*n-1;
        }
        if (hidden == 4) { los_soft_quad(number[3],number[0],number[2],number[1]); continue; }
        for (u32 k = 0; k < 2; k++) {
            u32 shape[4], sides = 0;
            for (u32 i = 0; i < 3; i++) {
                u32 from = g_los_soft_triangle[k][i], to = g_los_soft_triangle[k][(i+1)%3];
                if (v[from] > 0) shape[sides++] = number[from];
                if ((v[from] > 0) == (v[to] > 0)) continue;
                short *n = los_soft_crossing_seen(&seen,cell,from,to);
                if (!*n) {
                    const los_soft_crossing *c = los_soft_cross(b,h,x,y,from,to);
                    *n = (short)(1+los_soft_point(b->cut,c->at[0],c->at[1],c->at[2],los_soft_colour(c->hidden*alpha)));
                }
                shape[sides++] = (u32)*n-1;
            }
            if (sides) los_soft_quad(shape[sides-1],shape[0],shape[2],shape[1]);
        }
    }
    return 1;
}

/* ---- lines ---- */

/* A grid line is two metres wide and the boundary four, often less than a pixel. With hard edges it then shows only where it happens to meet a
 * pixel's middle, and while the camera moves it breaks up and flickers. So its edges are soft, a pixel of this screen wide
 * in all, and a line thinner than that is as much fainter: it looks the same wherever between the pixels it runs. */
#define LOS_LINE_FAINTEST .5f
#define LOS_LINE_PIXEL_MAX 40.0f         /* metres; a pixel is more only for lines seen along the ground */
static struct { const float *m; float half[2]; } g_los_line_view;
static void los_line_view(const float *camera)
{
    float w = g_view_screen[0], h = g_view_screen[1];
    g_los_line_view.m = camera;
    g_los_line_view.half[0] = w > 0 && h > 0 ? w*.5f : 960; g_los_line_view.half[1] = w > 0 && h > 0 ? h*.5f : 540;
}
/* How far on the ground a pixel reaches across a line, at p; nx, ny: straight across it, of length 1. 0: not known, or
 * behind the camera. */
static float los_line_pixel_across(const float *p, float nx, float ny, float most)
{
    const float *m = g_los_line_view.m;
    if (!m) return 0;
    float c[4], d[2][2];
    for (u32 i = 0; i < 4; i++) c[i] = p[0]*m[i]+p[1]*m[4+i]+p[2]*m[8+i]+m[12+i];
    if (!(c[3] > 1e-6f)) return 0;
    for (u32 k = 0; k < 2; k++) for (u32 i = 0; i < 2; i++)
        d[k][i] = (m[k*4+i]-c[i]/c[3]*m[k*4+3])/c[3]*g_los_line_view.half[i];
    float across[2], along[2];
    for (u32 i = 0; i < 2; i++) { across[i] = d[0][i]*nx+d[1][i]*ny; along[i] = d[1][i]*nx-d[0][i]*ny; }
    float area = across[0]*along[1]-across[1]*along[0], length = wg_sqrt(along[0]*along[0]+along[1]*along[1]);
    if (area < 0) area = -area;
    return area*most > length ? length/area : most;
}
/* The same across a line of constant coordinate axis. */
static float los_line_pixel(const float *p, u32 axis, float most) { return los_line_pixel_across(p,axis ? 0 : 1,axis ? 1 : 0,most); }
/* The points across a line: how far off its middle the outer, clear ones and the inner ones are, and how strong those. */
typedef struct { float outer, inner, part; } los_line_edge;
static los_line_edge los_line_edge_of(float half, float pixel)
{
    los_line_edge e = {half+pixel*.5f,half-pixel*.5f,1};
    if (e.inner > 0) return e;
    e.outer = pixel; e.inner = 0; e.part = 2*half/pixel;
    if (e.part < LOS_LINE_FAINTEST) e.part = LOS_LINE_FAINTEST;
    return e;
}
/* How many points that makes: three with the middle one shared, or four. Two, a plain ribbon, when the camera is not known. */
static u32 los_line_points(const float *pixel, float half0, float half1)
{ return !(pixel[0] > 0) && !(pixel[1] > 0) ? 2 : pixel[0] >= 2*half0 && pixel[1] >= 2*half1 ? 3 : 4; }
static float los_line_off(const los_line_edge *e, u32 points, u32 i)
{ return i == 0 ? -e->outer : i+1 == points ? e->outer : i == 1 ? -e->inner : e->inner; }
static int los_line_clear(u32 points, u32 i) { return points > 2 && (i == 0 || i+1 == points); }
/* Strips between two rows of them. axis: see los_line_pixel. */
static void los_line_quads(u32 from, u32 to, u32 points, u32 axis)
{
    for (u32 i = 0; i+1 < points; i++) {
        if (axis) los_soft_quad(to+i+1,from+i+1,to+i,from+i); else los_soft_quad(to+i,from+i,to+i+1,from+i+1);
    }
}

/* The finished mesh's grid or boundary, or the detection rings (as the boundary): its pieces, recorded as plain ribbons, drawn with such edges. */
static int los_line_replay(const los_layer *layer, void *batch, float part, int leaving)
{
    /* In halves of a piece's own width. */
    int stroke = layer->pass == LOS_DRAW_STROKE;
    float camera[16], least = stroke ? LOS_STROKE_SOFT/LOS_STROKE : 0, most = stroke ? LOS_LINE_PIXEL_MAX/LOS_STROKE : LOS_LINE_PIXEL_MAX;
    int cull = los_record_camera(camera);
    los_soft_begin(batch,cull ? camera : 0,(int)layer->pass);
    los_line_view(cull ? camera : 0);
    for (u32 n = 0; n < layer->chunks; n++) {
        los_record_chunk *c = &layer->chunk[n];
        if (cull && !los_record_visible(camera,c->box)) continue;
        float alpha = (float)((part < 1 ? los_fade_colour(c->colour,part,leaving) : c->colour) >> 24)/255;
        if (!(alpha > 0)) continue;
        for (u32 i = 0; i < c->quads; i++) {
            const u8 *q = layer->quad[c->quad+i];
            const los_record_point *corner = &layer->point[c->point];
            float end[2][3], half[2] = {0,0}, tilt[2], pixel[2];
            for (u32 e = 0; e < 2; e++) for (u32 k = 0; k < 3; k++)
                end[e][k] = (corner[q[e*2]].p[k]+corner[q[e*2+1]].p[k])*.5f;
            float dx = end[1][0]-end[0][0], dy = end[1][1]-end[0][1], length = wg_sqrt(dx*dx+dy*dy);
            if (!(length > 1e-3f)) continue;
            float nx = dy/length, ny = -dx/length;          /* to the right of the way from one end to the other */
            for (u32 e = 0; e < 2; e++) {
                const float *one = corner[q[e*2]].p, *two = corner[q[e*2+1]].p;
                half[e] = ((one[0]-two[0])*nx+(one[1]-two[1])*ny)*.5f;
                tilt[e] = half[e] > 0 || half[e] < 0 ? (one[2]-two[2])*.5f/half[e] : 0;
                if (half[e] < 0) half[e] = -half[e];
                pixel[e] = los_line_pixel_across(end[e],nx,ny,half[e]*most);
                if (cull && pixel[e] < half[e]*least) pixel[e] = half[e]*least;
            }
            u32 points = los_line_points(pixel,half[0],half[1]), row[2];
            if (!los_soft_room(points*2,points-1)) return 0;
            for (u32 e = 0; e < 2; e++) {
                los_line_edge edge = los_line_edge_of(half[e],pixel[e]);
                row[e] = g_los_soft_out.points;
                for (u32 k = 0; k < points; k++) {
                    float off = los_line_off(&edge,points,k);
                    los_soft_point(0,end[e][0]+nx*off,end[e][1]+ny*off,end[e][2]+tilt[e]*off,(los_soft_colour(los_line_clear(points,k) ? 0 : edge.part*alpha) & 0xFF000000u) | (c->colour & 0xFFFFFF));
                }
            }
            los_line_quads(row[0],row[1],points,0);
        }
    }
    return los_soft_flush();
}

/* The grid lines through a block, each as a ribbon over its hidden ground. */
static int los_soft_grid(const los_soft_part *b, float spacing, float alpha)
{
    const los_overlay_header *h = &g_los_soft.header;
    u32 s = b->stride, side[2] = {los_soft_side(h,b->x),los_soft_side(h,b->y)};
    for (u32 axis = 0; axis < 2; axis++) {
        u32 across = axis ? b->width : 1, along = axis ? 1 : b->width, n = side[1-axis]/s;
        int line = (int)(b->at[axis]/spacing);
        while ((float)line*spacing >= b->at[axis]) line--;
        while ((float)line*spacing < b->at[axis]) line++;
        for (;; line++) {
            float c = (float)line*spacing, cell = (c-b->at[axis])/h->step;
            if (cell >= (float)side[axis]) break;
            if (h->bordered && (c < h->border[0][axis] || c > h->border[1][axis])) continue;
            /* From where to where it runs within the disk, in stretches from the block's edge on. */
            float disk[2] = {0,(float)n};
            if (b->rim) {
                float off = c-g_los_soft.centre[axis], squared = g_los_soft.radius*g_los_soft.radius-off*off, reach;
                if (!(squared > 0)) continue;
                reach = wg_sqrt(squared);
                for (u32 e = 0; e < 2; e++) disk[e] = (g_los_soft.centre[1-axis]+(e ? reach : -reach)-b->at[1-axis])/((float)s*h->step);
            }
            u32 k = (u32)cell, last = LOS_SOFT_POINTS;
            float t = cell-(float)k, half = h->units_per_metre, v[LOS_SOFT_ROW], part[LOS_SOFT_ROW];
            for (u32 j = 0; j <= n; j++) {
                u32 at = j*s*along+k*across, x = axis ? j*s : k, y = axis ? k : j*s;
                v[j] = part[j] = 1;
                if (b->solid) continue;
                part[j] = 0; v[j] = b->value[at]+(b->value[at+across]-b->value[at])*t;
                if (!(v[j] > 0)) continue;
                float one = los_soft_strength(b,h,x,y,1), two = los_soft_strength(b,h,axis ? x : x+1,axis ? y+1 : y,1);
                part[j] = one+(two-one)*t;
            }
            float pixel[2];
            for (u32 e = 0; e < 2; e++) {
                float p[3];
                p[axis] = c; p[1-axis] = b->at[1-axis]+(float)(e*n*s)*h->step; p[2] = b->ground[e*n*s*along+k*across];
                if (!(p[2] < LOS_SOFT_NO_HEIGHT)) p[2] = b->low;
                pixel[e] = los_line_pixel(p,axis,half*LOS_LINE_PIXEL_MAX);
            }
            u32 points = los_line_points(pixel,half,half);
            if (!los_soft_room(n*2*points,n*(points-1))) return 0;
            for (u32 j = 0; j < n; j++) {
                if ((!(v[j] > 0) && !(v[j+1] > 0)) || !(part[j]+part[j+1] > 0)) { last = LOS_SOFT_POINTS; continue; }
                u32 end[2];
                float cut = v[j]/(v[j]-v[j+1]), stretch[2];
                for (u32 e = 0; e < 2; e++) stretch[e] = v[j+e] > 0 ? (float)e : cut;
                if (disk[0]-(float)j > stretch[0]) stretch[0] = disk[0]-(float)j;
                if (disk[1]-(float)j < stretch[1]) stretch[1] = disk[1]-(float)j;
                if (!(stretch[0] < stretch[1]) || !los_soft_whole(b,j*s*along+k*across)) { last = LOS_SOFT_POINTS; continue; }
                for (u32 e = 0; e < 2; e++) {
                    int whole = v[j+e] > 0;
                    float q = stretch[e];
                    if (!e && !(q > 0) && last != LOS_SOFT_POINTS) { end[0] = last; continue; }
                    u32 at = j*s*along+k*across, next = at+s*along;
                    float low = b->ground[at], rise = b->ground[at+across]-low;
                    float far = b->ground[next], climb = b->ground[next+across]-far;
                    los_line_edge edge = los_line_edge_of(half,pixel[0]+(pixel[1]-pixel[0])*((float)j+q)/(float)n);
                    u32 colour = los_soft_colour(part[whole ? j+e : j+1-e]*edge.part*alpha);
                    end[e] = g_los_soft_out.points;
                    for (u32 i = 0; i < points; i++) {
                        float p[2], off = los_line_off(&edge,points,i), a = t+off/h->step;
                        a = a < -.5f ? -.5f : a > 1.5f ? 1.5f : a;
                        p[axis] = c+off; p[1-axis] = b->at[1-axis]+((float)j+q)*(float)s*h->step;
                        los_soft_point(b->cut,p[0],p[1],(low+rise*a)+((far+climb*a)-(low+rise*a))*q+6,los_line_clear(points,i) ? 0xFFFFFF : colour);
                    }
                }
                los_line_quads(end[0],end[1],points,axis);
                last = stretch[1] >= 1 ? end[1] : LOS_SOFT_POINTS;
            }
        }
    }
    return 1;
}

/* A crossing as points of the line across it, from open to hidden ground, the outer ones clear. Every stretch that ends here
 * uses the same, and the line has no gaps in its bends. nx, ny: uphill, of length 1; slope: of the ground here; points: 3
 * where the line is less than a pixel wide all over the block, else 4. */
static u32 los_soft_line_end(const los_soft_part *b, const los_overlay_header *h, const los_soft_crossing *c, float nx, float ny,
                             const float *slope, u32 points, float alpha)
{
    float metre = h->units_per_metre, half = LOS_STROKE*metre, part = c->open < c->hidden ? c->open : c->hidden;
    float pixel = los_line_pixel_across(c->at,nx,ny,LOS_LINE_PIXEL_MAX*metre), least = points == 3 ? 2*half : LOS_STROKE_SOFT*metre;
    los_line_edge edge = los_line_edge_of(half,pixel > least ? pixel : least);
    u32 first = g_los_soft_out.points, colour = los_soft_colour(part*edge.part*alpha);
    float rise = nx*slope[0]+ny*slope[1];
    for (u32 i = 0; i < points; i++) {
        float off = los_line_off(&edge,points,i), climb = off > h->step*.5f ? h->step*.5f : off < -h->step*.5f ? -h->step*.5f : off;
        los_soft_point(b->cut,c->at[0]+nx*off,c->at[1]+ny*off,c->at[2]+rise*climb+13,los_line_clear(points,i) ? 0xFFFFFF : colour);
    }
    return first;
}
/* How many points that takes in this block. */
static u32 los_soft_line_points(const los_soft_part *b, const los_overlay_header *h)
{
    float half = h->step*LOS_SOFT_BLOCK*.5f, at[3] = {b->at[0]+half,b->at[1]+half,b->low}, wide = 2*LOS_STROKE*h->units_per_metre;
    return los_line_pixel(at,0,2*wide) >= wide && los_line_pixel(at,1,2*wide) >= wide ? 3 : 4;
}
static int los_soft_line(const los_soft_part *b, float alpha)
{
    const los_overlay_header *h = &g_los_soft.header;
    u32 nx = los_soft_side(h,b->x), ny = los_soft_side(h,b->y), points = los_soft_line_points(b,h), strips = points-1;
    los_soft_seen seen;
    seen.flushes = g_los_soft_out.flushes-1;
    for (u32 y = 0; y < ny; y++) for (u32 x = 0; x < nx; x++) {
        const float *row = &b->value[y*b->width+x];
        float v[4] = {row[0],row[1],row[b->width+1],row[b->width]};
        u32 hidden = (v[0] > 0)+(v[1] > 0)+(v[2] > 0)+(v[3] > 0), cell = y*LOS_SOFT_ROW+x;
        if (!hidden || hidden == 4 || !los_soft_whole(b,y*b->width+x)) continue;
        if (!los_soft_cell_room(&seen,(strips+1)*8,strips*2)) return 0;
        float height[4];
        for (u32 i = 0; i < 4; i++) height[i] = b->ground[(y+g_los_soft_corner[i][1])*b->width+x+g_los_soft_corner[i][0]];
        float slope[2] = {(height[1]-height[0]+height[2]-height[3])*.5f/h->step,(height[3]-height[0]+height[2]-height[1])*.5f/h->step};
        for (u32 k = 0; k < 2; k++) {
            /* The stretch through this triangle, with the hidden side to its left. */
            los_soft_crossing c[2];
            u32 ends = 0;
            short *number[2] = {0,0};
            for (u32 i = 0; i < 3; i++) {
                u32 from = g_los_soft_triangle[k][i], to = g_los_soft_triangle[k][(i+1)%3], e = v[from] > 0 ? 0 : 1;
                if ((v[from] > 0) == (v[to] > 0)) continue;
                number[e] = los_soft_crossing_seen(&seen,cell,from,to);
                c[e] = *los_soft_cross(b,h,x,y,from,to);
                ends++;
            }
            if (ends < 2) continue;
            short own = 0;                                      /* an end moved to the disk's rim is this stretch's alone */
            if (b->rim) {
                float within[2] = {los_soft_within(c[0].at[0],c[0].at[1]),los_soft_within(c[1].at[0],c[1].at[1])};
                if (within[0] < 0 && within[1] < 0) continue;
                if (within[0] < 0 || within[1] < 0) {
                    u32 in = within[0] < 0 ? 1 : 0;
                    float t = within[in]/(within[in]-within[1-in]);
                    for (u32 i = 0; i < 3; i++) c[1-in].at[i] = c[in].at[i]+(c[1-in].at[i]-c[in].at[i])*t;
                    number[1-in] = &own;
                }
            }
            if (h->bordered) {
                float mx = (c[0].at[0]+c[1].at[0])*.5f, my = (c[0].at[1]+c[1].at[1])*.5f;
                if (mx <= h->border[0][0] || my <= h->border[0][1] || mx >= h->border[1][0] || my >= h->border[1][1]) continue;
            }
            if (!(c[0].hidden > 0 && c[0].open > 0) && !(c[1].hidden > 0 && c[1].open > 0)) continue;
            float dx = c[1].at[0]-c[0].at[0], dy = c[1].at[1]-c[0].at[1], squared = dx*dx+dy*dy;
            if (!(squared > 1)) continue;
            u32 end[2];
            for (u32 e = 0; e < 2; e++) {
                float ux = c[e].uphill[0], uy = c[e].uphill[1], along = uy*dx-ux*dy, size = ux*ux+uy*uy;
                if (!(along > 0 && along*along > .16f*size*squared)) {      /* too sharp a bend to share */
                    float scale = 1/wg_sqrt(squared);
                    end[e] = los_soft_line_end(b,h,&c[e],-dy*scale,dx*scale,slope,points,alpha);
                    continue;
                }
                if (!*number[e]) {
                    float scale = 1/wg_sqrt(size);
                    *number[e] = (short)(1+los_soft_line_end(b,h,&c[e],ux*scale,uy*scale,slope,points,alpha));
                }
                end[e] = (u32)*number[e]-1;
            }
            for (u32 i = 0; i < strips; i++) los_soft_quad(end[0]+i+1,end[0]+i,end[1]+i+1,end[1]+i);
        }
    }
    return 1;
}

/* What every block holds in this frame; all that lies beyond the disk counts as open. */
static void los_soft_survey(void)
{
    const los_overlay_header *h = &g_los_soft.header;
    u32 width = h->cells+1, blocks = los_soft_blocks(h->cells);
    const float *value = g_los_soft.value[g_los_soft.now];
    float half = (float)h->cells*.5f, size = h->step*LOS_SOFT_BLOCK;
    g_los_soft_crossings.count = 0;
    for (u32 n = 0; n < blocks*blocks; n++) {
        u32 x0 = n%blocks*LOS_SOFT_BLOCK, y0 = n/blocks*LOS_SOFT_BLOCK, nx = los_soft_side(h,x0), ny = los_soft_side(h,y0);
        float near = 0;
        for (u32 i = 0; i < 2; i++) {
            float from = h->grid[i]+((float)(i ? y0 : x0)-half)*h->step-g_los_soft.centre[i], to = from+size;
            near += from > 0 ? from*from : to < 0 ? to*to : 0;
        }
        g_los_soft.kind[n] = LOS_SOFT_OPEN;
        if (near >= g_los_soft.radius*g_los_soft.radius) continue;
        float low = 1e9f, high = -1e9f;
        for (u32 y = 0; y <= ny; y++) {
            const float *v = &value[(y0+y)*width+x0];
            for (u32 x = 0; x <= nx; x++) { low = v[x] < low ? v[x] : low; high = v[x] > high ? v[x] : high; }
        }
        g_los_soft.kind[n] = high <= 0 ? LOS_SOFT_OPEN : low <= 0 ? LOS_SOFT_BOTH : low >= LOS_SOFT_FULL ? LOS_SOFT_SOLID : LOS_SOFT_HIDDEN;
    }
}

/* One pass of the picture (LOS_DRAW_...), as strong as the finished mesh leaves it. */
static int los_soft_draw(void *batch, int pass, float strength)
{
    const los_overlay_header *h = &g_los_soft.header;
    float camera[16], spacing = h->units_per_metre*(float)g_los_overlay_grid_metres;
    u32 colour = pass == LOS_DRAW_FILL ? los_contour_fill_colour(g_los_overlay_opacity) :
                 pass == LOS_DRAW_GRID ? los_contour_grid_colour(g_los_overlay_opacity) : 0xFFFFFFFFu;
    float alpha = (float)(colour >> 24)/255*strength;
    u32 blocks = los_soft_blocks(h->cells);
    if (pass == LOS_DRAW_GRID && !(spacing > 0)) return 1;
    los_soft_begin(batch,los_record_camera(camera) ? camera : 0,pass);
    los_line_view(g_los_soft_out.camera);
    for (u32 n = 0; n < blocks*blocks; n++) {
        los_soft_part part;
        if (pass == LOS_DRAW_STROKE && g_los_soft.kind[n] != LOS_SOFT_BOTH) continue;
        if (!los_soft_open(n,&part)) continue;
        if (!(pass == LOS_DRAW_FILL ? los_soft_fill(&part,alpha) :
              pass == LOS_DRAW_GRID ? los_soft_grid(&part,spacing,alpha) : los_soft_line(&part,alpha))) return 0;
    }
    return los_soft_flush();
}
#endif
