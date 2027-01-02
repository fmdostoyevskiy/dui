/* Our own copy of what a ground sight line can meet: the terrain's triangles, the zone triangles (forest, towns,
 * hedges...) and the smoke circles. Plain values, no engine pointer: los_world_load.h fills it on the query thread,
 * los_tracer.h and los_sweep.h read it: for the mesh on screen (los_mesh_job.h) and for the comparison check (los_check.h). */
#ifndef WGMOD_LOS_WORLD_H
#define WGMOD_LOS_WORLD_H

/* The terrain: the game's own triangles, those of the ground first and then those of the objects a ray can meet (bridges,
 * mostly). A soup, not a surface: triangles of the ground overlap in places, and lie above one another (water over the
 * sea floor). Engine units. */
typedef struct { float x[3], y[3], z[3]; } los_face;
#define LOS_FACE_CELL 4096.0f                    /* of the lookup grid over them; 55 displayed metres */
#define LOS_FACE_SLACK 1.0f                      /* a face is listed in a cell from this far outside it, for rounding */
typedef struct {
    float min[2]; u32 columns, rows;             /* the grid's first corner is the map's */
    los_face *face; u32 count, ground;           /* face[ground] is the first of the objects' */
    u32 *start, *list;                           /* cell c's faces: list[start[c]] .. list[start[c+1]-1], ascending */
} los_faces;
#define LOS_WORLD_OBSTACLES 256                  /* smoke rounds standing at once, everybody's; more: the coarse view */

/* A zone triangle with its corners resolved, and its one-bit terrain type. */
typedef struct { float x[3], y[3]; u32 type; } los_zone;
/* The game's own lookup grid over them (256x256), with the lists joined end to end in the game's order. */
typedef struct {
    float min[2], size[2], inverse[2];           /* first corner, cell size, cells per unit */
    u32 columns, rows, count, types;             /* types: every type the lists hold */
    los_zone *zone;
    u32 *start, *list;                           /* cell c's zones: list[start[c]] .. list[start[c+1]-1] */
} los_zones;

typedef struct { float x, y, radius; u32 type; } los_obstacle;

typedef struct {
    float min[2], max[2];                        /* the terrain's edges; heights beyond them are the edge's */
    float water;                                 /* no height is below it; sight between points above it never meets it */
    los_faces faces;
    los_zones zones;
    los_obstacle obstacle[LOS_WORLD_OBSTACLES];
    u32 obstacles;
} los_world;

/* What the terrain types mean for one observer. Index 0 is type 0 (open ground), n+1 is type 1<<n. */
#define LOS_TYPES 33
typedef struct {
    float canopy[LOS_TYPES], cost[LOS_TYPES];    /* height above the ground; range lost per unit of length */
    u8 hard[LOS_TYPES], costly[LOS_TYPES];       /* stops sight altogether; the cost applies */
} los_type_rules;
static u32 los_type_index(u32 type) { return type ? (u32)__builtin_ctz(type)+1 : 0; }

/* The grid cell under a coordinate, as the game's floor(). */
static int los_world_floor(float v)
{
    int i = (int)v;
    return (float)i > v ? i-1 : i;
}

static u32 los_grid_clamp(int v, u32 count) { return v < 0 ? 0 : (u32)v < count ? (u32)v : count-1; }

/* Enters a face in every cell of the lookup grid it reaches: row by row, from its leftmost to its rightmost place there.
 * First only counts; the second time, faces come last to first and each list is filled from its end. */
static void los_face_list(los_faces *f, u32 face, int fill)
{
    const los_face *t = &f->face[face];
    float low = t->y[0], high = t->y[0];
    for (u32 k = 1; k < 3; k++) { if (t->y[k] < low) low = t->y[k]; if (t->y[k] > high) high = t->y[k]; }
    u32 first = los_grid_clamp(los_world_floor((low-LOS_FACE_SLACK-f->min[1])/LOS_FACE_CELL),f->rows);
    u32 last = los_grid_clamp(los_world_floor((high+LOS_FACE_SLACK-f->min[1])/LOS_FACE_CELL),f->rows);
    for (u32 row = first; row <= last; row++) {
        float y[2] = {f->min[1]+(float)row*LOS_FACE_CELL-LOS_FACE_SLACK,f->min[1]+(float)(row+1)*LOS_FACE_CELL+LOS_FACE_SLACK};
        float left = 1e9f, right = -1e9f;
        #define LOS_FACE_AT(v) do { float at_ = (v); if (at_ < left) left = at_; if (at_ > right) right = at_; } while (0)
        for (u32 k = 0; k < 3; k++) {
            u32 j = k == 2 ? 0 : k+1;
            if (t->y[k] >= y[0] && t->y[k] <= y[1]) LOS_FACE_AT(t->x[k]);
            for (u32 side = 0; side < 2; side++)
                if ((t->y[k] < y[side]) != (t->y[j] < y[side]))
                    LOS_FACE_AT(t->x[k]+(t->x[j]-t->x[k])*((y[side]-t->y[k])/(t->y[j]-t->y[k])));
        }
        #undef LOS_FACE_AT
        if (left > right) continue;
        u32 from = los_grid_clamp(los_world_floor((left-LOS_FACE_SLACK-f->min[0])/LOS_FACE_CELL),f->columns);
        u32 to = los_grid_clamp(los_world_floor((right+LOS_FACE_SLACK-f->min[0])/LOS_FACE_CELL),f->columns);
        for (u32 cell = row*f->columns+from; cell <= row*f->columns+to; cell++)
            if (fill) f->list[--f->start[cell]] = face; else f->start[cell]++;
    }
}

/* Height at a point: of the topmost face there, ground or object, as the engine's own lookup (6B6700). Points outside the
 * map take the edge's height (6B2930); no height is below the water's. */
static float los_world_height(const los_world *w, float x, float y)
{
    const los_faces *f = &w->faces;
    float best = w->water;
    if (!f->count) return best;
    x = x < w->min[0] ? w->min[0] : x > w->max[0] ? w->max[0] : x;
    y = y < w->min[1] ? w->min[1] : y > w->max[1] ? w->max[1] : y;
    u32 cell = los_grid_clamp((int)((y-f->min[1])/LOS_FACE_CELL),f->rows)*f->columns+
               los_grid_clamp((int)((x-f->min[0])/LOS_FACE_CELL),f->columns);
    for (u32 i = f->start[cell], end = f->start[cell+1]; i < end; i++) {
        const los_face *t = &f->face[f->list[i]];
        /* Twice the areas between the point and each edge: all of one sign inside, and the corners' shares of the height.
         * The point on an edge of two faces must not fall between them. */
        float ax = t->x[0]-x, ay = t->y[0]-y, bx = t->x[1]-x, by = t->y[1]-y, cx = t->x[2]-x, cy = t->y[2]-y;
        float a = bx*cy-by*cx, b = cx*ay-cy*ax, c = ax*by-ay*bx, all = a+b+c;
        if (all < 0) { a = -a; b = -b; c = -c; all = -all; }
        float slack = -1e-5f*all;
        if (!(all > 1e-3f) || a < slack || b < slack || c < slack) continue;
        float z = (a*t->z[0]+b*t->z[1]+c*t->z[2])/all;
        if (z > best) best = z;
    }
    return best;
}

/* What a vertical plane through the eye cuts out of a face: a straight piece between two distances from the eye along the
 * plane's axis (major), with its heights above the eye there. */
typedef struct { float at[2], rise[2]; } los_cut;
/* The plane, and with it every line of sight in one direction seen from above: its major axis is the one it moves faster
 * along, sign is which way, and tilt how far it moves across per unit of that. */
typedef struct { float from[3], sign, tilt; u32 axis; } los_plane;

static los_plane los_plane_make(const float *eye, float dx, float dy)
{
    los_plane p = {{eye[0],eye[1],eye[2]},1,0,dy*dy > dx*dx};
    float along = p.axis ? dy : dx, across = p.axis ? dx : dy;
    if (along < 0) p.sign = -1;
    if (along != 0) p.tilt = across*p.sign/along;
    return p;
}
/* 0 when the plane misses the face or everything lies behind the eye. The nearer end first. */
static int los_face_cut(const los_plane *p, const los_face *t, los_cut *out)
{
    const float *along = p->axis ? t->y : t->x, *across = p->axis ? t->x : t->y;
    float from = p->from[p->axis], beside = p->from[!p->axis], at[3], side[3];
    for (u32 i = 0; i < 3; i++) {
        at[i] = (along[i]-from)*p->sign;
        side[i] = across[i]-beside-p->tilt*at[i];
    }
    u32 right = (side[0] >= 0)+(side[1] >= 0)*2u+(side[2] >= 0)*4u;
    if (right == 0 || right == 7) return 0;
    /* One corner is alone on its side: the plane crosses its two edges. */
    static const u8 lone_of[8] = {0,0,1,2,2,1,0,0};
    u32 lone = lone_of[right], n = 0;
    for (u32 k = 1; k < 3; k++, n++) {
        u32 j = (lone+k)%3;
        float part = side[lone]/(side[lone]-side[j]);
        out->at[n] = at[lone]+(at[j]-at[lone])*part;
        out->rise[n] = t->z[lone]+(t->z[j]-t->z[lone])*part-p->from[2];
    }
    if (out->at[1] < out->at[0]) {
        float v = out->at[0]; out->at[0] = out->at[1]; out->at[1] = v;
        v = out->rise[0]; out->rise[0] = out->rise[1]; out->rise[1] = v;
    }
    if (!(out->at[1] > 0)) return 0;
    if (out->at[0] < 0) {                        /* from the eye on */
        out->rise[0] += (out->rise[1]-out->rise[0])*(out->at[0]/(out->at[0]-out->at[1]));
        out->at[0] = 0;
    }
    return 1;
}

/* The lookup grid's cells under a plane, from the eye outwards: a run of neighbouring cells per column (or row) of the
 * grid. Each holds the faces that reach it, so a face can come up again; those come soon after one another. */
typedef struct { const los_faces *faces; float at, across, slope, reach, side; int line, step, lines, wide; u32 axis, *seen, last; } los_cells;
static void los_cells_begin(los_cells *c, const los_faces *f, const los_plane *p, float reach, u32 *seen, u32 room)
{
    u32 axis = p->axis;
    c->faces = f; c->axis = axis;
    c->at = (p->from[axis]-f->min[axis])/LOS_FACE_CELL; c->across = (p->from[!axis]-f->min[!axis])/LOS_FACE_CELL;
    c->slope = p->tilt; c->side = p->sign; c->reach = reach/LOS_FACE_CELL;
    c->line = los_world_floor(c->at); c->step = p->sign > 0 ? 1 : -1;
    c->lines = (int)(axis ? f->rows : f->columns); c->wide = (int)(axis ? f->columns : f->rows);
    c->seen = seen; c->last = room-1;
    for (u32 i = 0; i < room; i++) seen[i] = 0xFFFFFFFFu;
}
/* The next line of cells: its first and last across. begins: the nearest the plane can be to the eye in them. 0 at the end. */
static int los_cells_next(los_cells *c, int *low, int *high, int *line, float *begins)
{
    for (;; c->line += c->step) {
        if (c->step > 0 ? c->line >= c->lines : c->line < 0) return 0;
        float a = ((float)c->line-c->at)*c->side, b = a+c->side, near = a < b ? a : b, far = a < b ? b : a;
        if (near > c->reach) return 0;
        if (c->line < 0 || c->line >= c->lines) continue;
        if (near < 0) near = 0;
        if (far > c->reach) far = c->reach;
        int from = los_world_floor(c->across+c->slope*near), to = los_world_floor(c->across+c->slope*far);
        if (from > to) { int v = from; from = to; to = v; }
        if (to < 0 || from >= c->wide) continue;
        *low = from < 0 ? 0 : from; *high = to >= c->wide ? c->wide-1 : to;
        *line = c->line; *begins = near*LOS_FACE_CELL;
        c->line += c->step;
        return 1;
    }
}
static u32 los_cells_index(const los_cells *c, int line, int across)
{ return c->axis ? (u32)line*c->faces->columns+(u32)across : (u32)across*c->faces->columns+(u32)line; }
/* Whether a face came up a moment ago. */
static int los_cells_again(los_cells *c, u32 face)
{
    u32 *seen = &c->seen[face & c->last];
    if (*seen == face) return 1;
    *seen = face;
    return 0;
}
#endif
