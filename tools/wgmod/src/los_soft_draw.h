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
static struct {
    int on;                              /* of the frame being drawn; 0: a mesh without a field */
    u32 cells, sequence, settled;        /* settled: the sequence whose values have all arrived */
    float grid[2], step, centre[2], radius;   /* centre and radius: of the disk, following too */
    u32 now;                             /* which of the two holds the values; the other is for moving them */
    float value[2][LOS_OVERLAY_MAX_POINTS], target[LOS_OVERLAY_MAX_POINTS];
    float rest;                          /* 0: only the field, 1: only the finished mesh */
    long long last;
    /* The clock the picture is played by. It goes evenly, delay behind the real one, and shows at each moment what was seen
     * then: on the straight line from what is on screen to the newest mesh, which belongs to the moment seen. Always being
     * pulled towards the newest mesh instead, fast at first and ever slower, the view of a helicopter went in surges. */
    long long seen; float delay, wanted;
    u8 kind[LOS_SOFT_BLOCKS*LOS_SOFT_BLOCKS];   /* this frame's, per block */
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

/* The picture on screen on a lattice of another width (los_mesh_reach), its depths in the new cells. */
static void los_soft_resample(const los_overlay_header *h)
{
    u32 width = h->cells+1;
    const float *from = g_los_soft.value[g_los_soft.now];
    float *to = g_los_soft.value[g_los_soft.now ^= 1];
    float half = (float)h->cells*.5f, scale = g_los_soft.step/h->step, pace = h->step/g_los_soft.step;
    float first[2];
    for (u32 i = 0; i < 2; i++) first[i] = (h->grid[i]-g_los_soft.grid[i])/g_los_soft.step+half-half*pace;
    for (u32 y = 0; y < width; y++) {
        float v = first[1]+(float)y*pace;
        int row = v >= 0 && v < (float)h->cells;
        for (u32 x = 0; x < width; x++) {
            u32 i = y*width+x;
            float u = first[0]+(float)x*pace;
            if (!row || !(u >= 0 && u < (float)h->cells)) { to[i] = g_los_soft.target[i]; continue; }
            u32 left = (u32)u, low = (u32)v;
            float a = u-(float)left, b = v-(float)low;
            const float *p = &from[low*width+left], *q = p+width;
            float depth = ((p[0]*(1-a)+p[1]*a)*(1-b)+(q[0]*(1-a)+q[1]*a)*b)*scale;
            to[i] = depth > LOS_SOFT_DEEP ? LOS_SOFT_DEEP : depth < -LOS_SOFT_DEEP ? -LOS_SOFT_DEEP : depth;
        }
    }
}

/* A new mesh is on the render thread. follows: it continues the picture on screen. */
static void los_soft_take(const los_overlay_frame *frame, int follows)
{
    const los_overlay_header *h = &frame->header;
    u32 width = h->cells+1, count = width*width;
    if (!h->active || !h->field) { g_los_soft.on = 0; return; }
    for (u32 i = 0; i < count; i++) g_los_soft.target[i] = (float)frame->depth[i]*(1/LOS_SOFT_UNIT);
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
    if (!follows || !g_los_soft.on || g_los_soft.cells != h->cells) {
        memcpy(g_los_soft.value[g_los_soft.now],g_los_soft.target,count*sizeof g_los_soft.target[0]);
        g_los_soft.centre[0] = h->origin[0]; g_los_soft.centre[1] = h->origin[1]; g_los_soft.radius = h->radius;
        g_los_soft.rest = h->soft ? 0 : 1;
    } else if (g_los_soft.step != h->step) los_soft_resample(h);
    else {
        /* The same ground has other numbers now; what has come into reach starts as it is. */
        float mx = (h->grid[0]-g_los_soft.grid[0])/h->step, my = (h->grid[1]-g_los_soft.grid[1])/h->step;
        int dx = (int)(mx+(mx < 0 ? -.5f : .5f)), dy = (int)(my+(my < 0 ? -.5f : .5f)), side = (int)width;
        if (dx || dy) {
            const float *from = g_los_soft.value[g_los_soft.now];
            float *to = g_los_soft.value[g_los_soft.now ^= 1];
            memcpy(to,g_los_soft.target,count*sizeof to[0]);
            int x0 = dx < 0 ? -dx : 0, x1 = dx > 0 ? side-dx : side;
            if (x0 < x1) for (int y = 0; y < side; y++) if (y+dy >= 0 && y+dy < side)
                memcpy(&to[y*side+x0],&from[(y+dy)*side+x0+dx],(u32)(x1-x0)*sizeof to[0]);
        }
    }
    g_los_soft.on = 1; g_los_soft.cells = h->cells; g_los_soft.step = h->step; g_los_soft.sequence = h->sequence;
    g_los_soft.grid[0] = h->grid[0]; g_los_soft.grid[1] = h->grid[1];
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
    u32 count = (g_los_soft.cells+1)*(g_los_soft.cells+1);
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

/* The disk's rim: nothing from there on, over one cell. */
static float los_soft_rim(const los_overlay_header *h, float x, float y)
{
    float dx = x-g_los_soft.centre[0], dy = y-g_los_soft.centre[1], squared = dx*dx+dy*dy, inner = g_los_soft.radius-h->step;
    if (squared <= inner*inner) return 1;
    if (squared >= g_los_soft.radius*g_los_soft.radius) return 0;
    return (g_los_soft.radius-wg_sqrt(squared))/h->step;
}

/* Whether a cell from this corner on lies beyond the rim with all four. */
static int los_soft_beyond(const los_overlay_header *h, float x, float y)
{
    float half = h->step*.5f, dx = x+half-g_los_soft.centre[0], dy = y+half-g_los_soft.centre[1];
    dx = (dx < 0 ? -dx : dx)-half; dy = (dy < 0 ? -dy : dy)-half;
    return dx*dx+dy*dy >= g_los_soft.radius*g_los_soft.radius;
}

typedef struct {
    u32 x, y, stride, width; const los_overlay_point *point; const float *value; float at[2], low;
    u8 rim, solid;
    const los_overlay_header *cut;       /* the header when the map ends here, for los_soft_point */
} los_soft_part;

/* Outside the disk some points have no ground; what is drawn there is transparent, but must not hang far off. */
static float los_soft_height(const los_soft_part *b, u32 at)
{ return los_soft_known(&b->point[at]) ? b->point[at].position[2] : b->low; }

/* Block n of the frame, when anything of it can show. */
static int los_soft_open(const los_overlay_frame *frame, u32 n, los_soft_part *out)
{
    const los_overlay_header *h = &frame->header;
    u32 blocks = los_soft_blocks(h->cells);
    const los_soft_ground *g = &frame->ground[n];
    if (g_los_soft.kind[n] == LOS_SOFT_OPEN) return 0;
    out->x = n%blocks*LOS_SOFT_BLOCK; out->y = n/blocks*LOS_SOFT_BLOCK; out->width = h->cells+1;
    out->point = &frame->points[out->y*out->width+out->x];
    out->value = &g_los_soft.value[g_los_soft.now][out->y*out->width+out->x];
    float half = (float)h->cells*.5f, size = h->step*LOS_SOFT_BLOCK;
    out->at[0] = h->grid[0]+((float)out->x-half)*h->step; out->at[1] = h->grid[1]+((float)out->y-half)*h->step;
    float box[2][3] = {{out->at[0],out->at[1],g->low},{out->at[0]+size,out->at[1]+size,g->high}};
    if (h->bordered) for (u32 i = 0; i < 2; i++) if (box[1][i] <= h->border[0][i] || box[0][i] >= h->border[1][i]) return 0;
    if (g_los_soft_out.camera && !los_record_visible(g_los_soft_out.camera,box)) return 0;
    float near = 0, far = 0;
    for (u32 i = 0; i < 2; i++) {
        float low = box[0][i]-g_los_soft.centre[i], high = box[1][i]-g_los_soft.centre[i];
        float a = low*low, b = high*high;
        far += a > b ? a : b;
        if (low > 0) near += a;
        else if (high < 0) near += b;
    }
    if (near >= g_los_soft.radius*g_los_soft.radius) return 0;
    out->low = g->low;
    out->rim = far > (g_los_soft.radius-h->step)*(g_los_soft.radius-h->step);
    out->solid = !out->rim && g_los_soft.kind[n] == LOS_SOFT_SOLID;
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
    u32 place[3][LOS_OVERLAY_MAX_POINTS];    /* where in list, if its key says so too: never cleared */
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
    u32 point = b->y*b->width+b->x+at[0], key = way*LOS_OVERLAY_MAX_POINTS+point, n = g_los_soft_crossings.place[way][point];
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
    float z = los_soft_height(b,at[0]);
    out->at[2] = z+(los_soft_height(b,at[1])-z)*t;
    out->hidden = los_soft_strength(b,h,p[dark][0],p[dark][1],1);
    if (b->rim) out->hidden *= los_soft_rim(h,out->at[0],out->at[1]);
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

static int los_soft_fill(const los_overlay_frame *frame, const los_soft_part *b, float alpha)
{
    const los_overlay_header *h = &frame->header;
    u32 s = b->stride, nx = los_soft_side(h,b->x)/s, ny = los_soft_side(h,b->y)/s;
    if (b->solid) {
        if (!los_soft_room((nx+1)*(ny+1),nx*ny)) return 0;
        u32 first = g_los_soft_out.points, colour = los_soft_colour(alpha);
        for (u32 y = 0; y <= ny; y++) for (u32 x = 0; x <= nx; x++)
            los_soft_point(b->cut,b->at[0]+(float)(x*s)*h->step,b->at[1]+(float)(y*s)*h->step,b->point[y*s*b->width+x*s].position[2],colour);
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
        if (!hidden || (b->rim && los_soft_beyond(h,b->at[0]+(float)x*h->step,b->at[1]+(float)y*h->step))) continue;
        if (!los_soft_cell_room(&seen,9,2)) return 0;
        for (u32 i = 0; i < 4; i++) {
            u32 px = x+g_los_soft_corner[i][0], py = y+g_los_soft_corner[i][1];
            short *n = &seen.corner[py*LOS_SOFT_ROW+px];
            if (!(v[i] > 0)) continue;
            if (!*n) {
                float part = los_soft_strength(b,h,px,py,1), cx = b->at[0]+(float)px*h->step, cy = b->at[1]+(float)py*h->step;
                if (b->rim) part *= los_soft_rim(h,cx,cy);
                *n = (short)(1+los_soft_point(b->cut,cx,cy,los_soft_height(b,py*b->width+px),los_soft_colour(part*alpha)));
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
static int los_soft_grid(const los_overlay_frame *frame, const los_soft_part *b, float spacing, float alpha)
{
    const los_overlay_header *h = &frame->header;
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
                if (b->rim) part[j] *= axis ? los_soft_rim(h,b->at[0]+(float)(j*s)*h->step,c) : los_soft_rim(h,c,b->at[1]+(float)(j*s)*h->step);
            }
            float pixel[2];
            for (u32 e = 0; e < 2; e++) {
                float p[3];
                p[axis] = c; p[1-axis] = b->at[1-axis]+(float)(e*n*s)*h->step; p[2] = los_soft_height(b,e*n*s*along+k*across);
                pixel[e] = los_line_pixel(p,axis,half*LOS_LINE_PIXEL_MAX);
            }
            u32 points = los_line_points(pixel,half,half);
            if (!los_soft_room(n*2*points,n*(points-1))) return 0;
            for (u32 j = 0; j < n; j++) {
                if ((!(v[j] > 0) && !(v[j+1] > 0)) || !(part[j]+part[j+1] > 0)) { last = LOS_SOFT_POINTS; continue; }
                u32 end[2];
                float cut = v[j]/(v[j]-v[j+1]);
                for (u32 e = 0; e < 2; e++) {
                    int whole = v[j+e] > 0;
                    if (!e && whole && last != LOS_SOFT_POINTS) { end[0] = last; continue; }
                    float q = whole ? (float)e : cut;
                    u32 at = j*s*along+k*across, next = at+s*along;
                    float low = los_soft_height(b,at), rise = los_soft_height(b,at+across)-low;
                    float far = los_soft_height(b,next), climb = los_soft_height(b,next+across)-far;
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
                last = v[j+1] > 0 ? end[1] : LOS_SOFT_POINTS;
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
static int los_soft_line(const los_overlay_frame *frame, const los_soft_part *b, float alpha)
{
    const los_overlay_header *h = &frame->header;
    u32 nx = los_soft_side(h,b->x), ny = los_soft_side(h,b->y), points = los_soft_line_points(b,h), strips = points-1;
    los_soft_seen seen;
    seen.flushes = g_los_soft_out.flushes-1;
    for (u32 y = 0; y < ny; y++) for (u32 x = 0; x < nx; x++) {
        const float *row = &b->value[y*b->width+x];
        float v[4] = {row[0],row[1],row[b->width+1],row[b->width]};
        u32 hidden = (v[0] > 0)+(v[1] > 0)+(v[2] > 0)+(v[3] > 0), cell = y*LOS_SOFT_ROW+x;
        if (!hidden || hidden == 4) continue;
        if (!los_soft_cell_room(&seen,(strips+1)*8,strips*2)) return 0;
        float height[4];
        for (u32 i = 0; i < 4; i++) height[i] = los_soft_height(b,(y+g_los_soft_corner[i][1])*b->width+x+g_los_soft_corner[i][0]);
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

/* What every block holds in this frame. */
static void los_soft_survey(const los_overlay_frame *frame)
{
    u32 cells = frame->header.cells, width = cells+1, blocks = los_soft_blocks(cells);
    const float *value = g_los_soft.value[g_los_soft.now];
    g_los_soft_crossings.count = 0;
    for (u32 n = 0; n < blocks*blocks; n++) {
        u32 x0 = n%blocks*LOS_SOFT_BLOCK, y0 = n/blocks*LOS_SOFT_BLOCK, nx = los_soft_side(&frame->header,x0), ny = los_soft_side(&frame->header,y0);
        float low = 1e9f, high = -1e9f;
        for (u32 y = 0; y <= ny; y++) {
            const float *v = &value[(y0+y)*width+x0];
            for (u32 x = 0; x <= nx; x++) { low = v[x] < low ? v[x] : low; high = v[x] > high ? v[x] : high; }
        }
        g_los_soft.kind[n] = high <= 0 ? LOS_SOFT_OPEN : low <= 0 ? LOS_SOFT_BOTH : low >= LOS_SOFT_FULL ? LOS_SOFT_SOLID : LOS_SOFT_HIDDEN;
    }
}

/* One pass of the picture (LOS_DRAW_...), as strong as the finished mesh leaves it. */
static int los_soft_draw(void *batch, const los_overlay_frame *frame, int pass, float strength)
{
    float camera[16], spacing = frame->header.units_per_metre*(float)g_los_overlay_grid_metres;
    u32 colour = pass == LOS_DRAW_FILL ? los_contour_fill_colour(g_los_overlay_opacity) :
                 pass == LOS_DRAW_GRID ? los_contour_grid_colour(g_los_overlay_opacity) : 0xFFFFFFFFu;
    float alpha = (float)(colour >> 24)/255*strength;
    u32 blocks = los_soft_blocks(frame->header.cells);
    if (pass == LOS_DRAW_GRID && !(spacing > 0)) return 1;
    los_soft_begin(batch,los_record_camera(camera) ? camera : 0,pass);
    los_line_view(g_los_soft_out.camera);
    for (u32 n = 0; n < blocks*blocks; n++) {
        los_soft_part part;
        if (pass == LOS_DRAW_STROKE && g_los_soft.kind[n] != LOS_SOFT_BOTH) continue;
        if (!los_soft_open(frame,n,&part)) continue;
        if (!(pass == LOS_DRAW_FILL ? los_soft_fill(frame,&part,alpha) :
              pass == LOS_DRAW_GRID ? los_soft_grid(frame,&part,spacing,alpha) : los_soft_line(frame,&part,alpha))) return 0;
    }
    return los_soft_flush();
}
#endif
