/* The whole sight mesh at once over the cached world (los_world.h), instead of one ray per lattice point: walks outwards
 * from the eye along a few thousand directions ("spokes") and settles every lattice point next to a spoke on the way. What
 * the points of a spoke share is done once: the terrain below it and which zones lie on the line. What differs is done per
 * point, by the tracer's rules (los_tracer.h): its height, its distance, where its own line dips below a canopy.
 * The one approximation is the direction: a point is up to a quarter of a cell beside its spoke.
 * Spokes write different points and only their scratch otherwise, so ranges of them can run on different threads. */
#ifndef WGMOD_LOS_SWEEP_H
#define WGMOD_LOS_SWEEP_H

typedef struct {
    float eye[3], origin[2];        /* origin: centre of the disk; differs from the eye in a garrison */
    float grid[2], step;            /* the lattice, as los_overlay_header */
    u32 density;                    /* spokes per cell at the rim: LOS_SWEEP_DENSITY, more only to be more exact */
    u32 cells, stride;              /* stride: largest patch, which decides how far outside the disk points are needed */
    float radius, range, minimum;
    int relief;
} los_sweep_query;

/* A part of the spoke in one zone. The canopy is a level line rise above the eye, so a sight line of slope k is below it at
 * s exactly when rise/s > k; near and far are that for the two ends. */
typedef struct { float from, to, near, far, rise; u32 type; } los_sweep_piece;
#define LOS_SWEEP_PIECES (LOS_TRACE_RUNS*2)
typedef struct { los_sweep_piece piece[LOS_SWEEP_PIECES]; u32 count; float highest; } los_sweep_pieces;
/* The terrain under the spoke. The ground hides what lies lower behind it: only the highest slope up to a point matters, and
 * along a straight piece of ground the slope is highest at one of its ends. So the ends are sorted into steps of the
 * lattice's size by distance, and highest[n] is the highest slope before step n. An object hides only what is seen
 * through it, between the slopes of its ends. Distances are along the spoke's major axis, slopes per unit of that. */
#define LOS_SWEEP_ENDS 8192
#define LOS_SWEEP_OBJECTS 512
#define LOS_SWEEP_SEEN 1024
#define LOS_SWEEP_STEPS (LOS_OVERLAY_MAX_CELLS*2+8)
typedef struct { float at, slope; u32 next; } los_sweep_end;
typedef struct { float at[2], rise[2], slope[2]; } los_sweep_object;
typedef struct {
    los_sweep_end end[LOS_SWEEP_ENDS]; u32 ends;
    los_sweep_object object[LOS_SWEEP_OBJECTS]; u32 objects;
    u32 first[LOS_SWEEP_STEPS]; float highest[LOS_SWEEP_STEPS];
    float step; u32 steps, seen[LOS_SWEEP_SEEN];
} los_sweep_terrain;

typedef struct {
    los_tracer *tracer;             /* scratch for the zones on the line */
    los_sweep_terrain terrain;
    los_sweep_pieces whole, cut;    /* the runs behind us: for points within 700 m, where runs stay whole, and beyond */
    los_sweep_pieces last;          /* the run we are in, in short steps up to where we are */
    float from[2], dir[2], eye_z;
    const los_world *world; const los_type_rules *rules;
    u32 run; float start, ground, end, stepped, stepped_ground;   /* current run; stepped: where last ends */
    /* What else is wanted per lattice point, or null: the ground's height, where the spoke has to look it up anyway, and
     * which eye of a garrison (eye) saw the point first. */
    float *heights; u8 *seers; u8 eye;
} los_sweep_scratch;

#define LOS_SWEEP_DENSITY 2
/* Spokes per side of the square around the eye. */
static u32 los_sweep_side(const los_sweep_query *q) { return q->cells*q->density; }
static u32 los_sweep_spokes(const los_sweep_query *q) { return los_sweep_side(q)*4; }

static float los_sweep_ground(const los_sweep_scratch *s, float at)
{ return los_world_height(s->world,s->from[0]+s->dir[0]*at,s->from[1]+s->dir[1]*at); }

#define LOS_SWEEP_STEEP 1e30f
static los_sweep_piece los_sweep_make(const los_sweep_scratch *s, float from, float to, float g0, float g1, u32 type)
{
    float rise = (g0 > g1 ? g0 : g1)+s->rules->canopy[type]-s->eye_z, always = rise > 0 ? LOS_SWEEP_STEEP : -LOS_SWEEP_STEEP;
    return (los_sweep_piece){from,to,from > 0 ? rise/from : always,to > 0 ? rise/to : always,rise,type};
}
static int los_sweep_put(los_sweep_pieces *list, los_sweep_piece p)
{
    if (list->count == LOS_SWEEP_PIECES) return 0;
    list->piece[list->count++] = p;
    if (p.near > list->highest) list->highest = p.near;
    if (p.far > list->highest) list->highest = p.far;
    return 1;
}
/* Open ground: no canopy, never below one. */
static los_sweep_piece los_sweep_open(float from, float to, u32 type)
{ return (los_sweep_piece){from,to,-LOS_SWEEP_STEEP,-LOS_SWEEP_STEEP,0,type}; }

#define LOS_SWEEP_LONG 52000.0f     /* past this a ray's runs are cut (AF0680): the first and last finely */
#define LOS_SWEEP_FINE (LOS_SWEEP_LONG*.1f)
static int los_sweep_cut(los_sweep_scratch *s, los_sweep_pieces *list, float from, float to, float g0, float g1, float step, u32 type)
{
    while (to-from > step) {
        float at = from+step, g = los_sweep_ground(s,at);
        if (!los_sweep_put(list,los_sweep_make(s,from,at,g0,g,type))) return 0;
        from = at; g0 = g;
    }
    return los_sweep_put(list,los_sweep_make(s,from,to,g0,g1,type));
}

static u32 los_sweep_run_type(const los_sweep_scratch *s) { return los_type_index(s->tracer->run[s->run].type); }

/* Which run a point at this distance lies in; runs left behind become pieces. */
static int los_sweep_reach(los_sweep_scratch *s, float at, float length, int relief)
{
    los_tracer *t = s->tracer;
    while (at > s->end && s->run+1 < t->runs) {
        u32 type = los_sweep_run_type(s);
        float g = 0;
        if (type <= 1 || !relief) {
            los_sweep_piece p = los_sweep_open(s->start,s->end,type);
            if (type > 1) p.near = p.far = LOS_SWEEP_STEEP;     /* without relief a zone counts from top to bottom */
            if (!los_sweep_put(&s->whole,p) || !los_sweep_put(&s->cut,p)) return 0;
            if (relief) g = los_sweep_ground(s,s->end);
        } else {
            g = los_sweep_ground(s,s->end);
            if (!los_sweep_put(&s->whole,los_sweep_make(s,s->start,s->end,s->ground,g,type)) ||
                !los_sweep_cut(s,&s->cut,s->start,s->end,s->ground,g,s->run ? LOS_SWEEP_LONG : LOS_SWEEP_FINE,type)) return 0;
        }
        s->start = s->end; s->ground = g; s->run++;
        s->end = s->run+1 < t->runs ? t->run[s->run].end*length : LOS_SWEEP_STEEP;
        s->last.count = 0; s->last.highest = -LOS_SWEEP_STEEP; s->stepped = s->start; s->stepped_ground = g;
    }
    if (relief && at > LOS_SWEEP_LONG && los_sweep_run_type(s) > 1) while (at-s->stepped > LOS_SWEEP_FINE) {
        float to = s->stepped+LOS_SWEEP_FINE, g = los_sweep_ground(s,to);
        if (!los_sweep_put(&s->last,los_sweep_make(s,s->stepped,to,s->stepped_ground,g,los_sweep_run_type(s)))) return 0;
        s->stepped = to; s->stepped_ground = g;
    }
    return 1;
}

/* What one point's line has met so far. */
typedef struct { float slope, left; int cleared, hard; } los_sweep_line;

/* A stretch of one type. 0: the point is hidden. Hard cover hides what lies behind it once open ground follows, unless the
 * line starts in it; the rest costs range (left: what may still be spent). */
static int los_sweep_stretch(los_sweep_line *line, const los_type_rules *r, u32 type, float length)
{
    if (r->hard[type]) line->hard = line->cleared;
    else if (line->hard) return 0;
    else line->cleared = 1;
    if (r->costly[type]) { line->left -= r->cost[type]*length; return line->left >= 0; }
    return 1;
}
/* ending: the last piece, which counts at its far end even above the canopy. */
static int los_sweep_piece_passes(los_sweep_line *line, const los_type_rules *r, const los_sweep_piece *p, int ending)
{
    float length = p->to-p->from;
    if (p->type <= 1) return los_sweep_stretch(line,r,p->type,length);
    int starts = p->near > line->slope, ends = p->far > line->slope || ending;
    if (starts == ends) return los_sweep_stretch(line,r,starts ? p->type : 0,length);
    float cross = line->slope != 0 ? p->rise/line->slope-p->from : length;
    if (!(cross >= 0 && cross <= length)) cross = length;
    return los_sweep_stretch(line,r,starts ? p->type : 0,cross) && los_sweep_stretch(line,r,ends ? p->type : 0,length-cross);
}
static int los_sweep_list_passes(los_sweep_line *line, const los_type_rules *r, const los_sweep_pieces *list)
{
    if (!list->count) return 1;
    if (list->highest <= line->slope && !r->costly[0] && !r->costly[1] && !r->hard[0] && !r->hard[1]) {
        if (line->hard) return 0;                               /* above every canopy: all of it is open */
        line->cleared = 1;
        return 1;
    }
    for (u32 i = 0; i < list->count; i++) if (!los_sweep_piece_passes(line,r,&list->piece[i],0)) return 0;
    return 1;
}

/* A point at distance at from the eye, ground high, the target 520 above it as everywhere (z). The terrain
 * before it is out of the way. */
static int los_sweep_sees(los_sweep_scratch *s, const los_sweep_query *q, float at, float ground, float z)
{
    const los_type_rules *r = s->rules;
    float slope = (z-s->eye_z)/at, stretch = wg_sqrt(1+slope*slope), distance = at*stretch;
    if (distance <= q->minimum+LOS_ENDPOINT_TOLERANCE) return 1;
    float left = q->range+LOS_ENDPOINT_TOLERANCE-distance;
    if (left < 0) return 0;
    los_sweep_line line = {slope,q->relief ? left/stretch : left,0,0};
    u32 type = los_sweep_run_type(s);
    int split = q->relief && at > LOS_SWEEP_LONG;
    if (!los_sweep_list_passes(&line,r,split ? &s->cut : &s->whole)) return 0;
    float from = s->start, before = s->ground;
    if (split && type > 1) {
        if (!los_sweep_list_passes(&line,r,&s->last)) return 0;
        from = s->stepped; before = s->stepped_ground;
    }
    if (at < from) at = from;
    los_sweep_piece p = los_sweep_open(from,at,type);
    if (type > 1) {
        if (q->relief) p = los_sweep_make(s,from,at,before,ground,type);
        else p.near = p.far = LOS_SWEEP_STEEP;
    }
    return los_sweep_piece_passes(&line,r,&p,1);
}

/* An end's step. Points past the last one share it. */
static u32 los_sweep_step(const los_sweep_terrain *t, float at)
{ u32 n = (u32)(at/t->step); return n < t->steps ? n : t->steps-1; }
static int los_sweep_add_end(los_sweep_terrain *t, float at, float slope)
{
    if (t->ends == LOS_SWEEP_ENDS) return 0;
    u32 n = los_sweep_step(t,at);
    t->end[t->ends] = (los_sweep_end){at,slope,t->first[n]};
    t->first[n] = ++t->ends;
    return 1;
}
/* All terrain under the spoke up to reach. 0 when it holds more than the scratch. */
static int los_sweep_cross(los_sweep_terrain *t, const los_world *w, const los_plane *p, float reach, float step)
{
    t->ends = t->objects = 0; t->step = step;
    t->steps = (u32)(reach/step)+2;
    if (t->steps > LOS_SWEEP_STEPS) return 0;
    memset(t->first,0,t->steps*sizeof t->first[0]);
    los_cells cells;
    int low, high, line;
    float begins;
    los_cells_begin(&cells,&w->faces,p,reach,t->seen,LOS_SWEEP_SEEN);
    while (los_cells_next(&cells,&low,&high,&line,&begins)) for (int across = low; across <= high; across++) {
        u32 cell = los_cells_index(&cells,line,across);
        for (u32 i = w->faces.start[cell], end = w->faces.start[cell+1]; i < end; i++) {
            u32 face = w->faces.list[i];
            los_cut c;
            if (los_cells_again(&cells,face) || !los_face_cut(p,&w->faces.face[face],&c) || c.at[0] > reach) continue;
            float slope[2];
            for (u32 k = 0; k < 2; k++)
                slope[k] = c.at[k] > 0 ? c.rise[k]/c.at[k] : c.rise[k] > 0 ? LOS_SWEEP_STEEP : -LOS_SWEEP_STEEP;
            if (face < w->faces.ground) {
                if ((c.at[0] > 0 || c.rise[0] > 0) && !los_sweep_add_end(t,c.at[0],slope[0])) return 0;
                if (c.at[1] <= reach && !los_sweep_add_end(t,c.at[1],slope[1])) return 0;
            } else {
                if (t->objects == LOS_SWEEP_OBJECTS) return 0;
                t->object[t->objects++] = (los_sweep_object){{c.at[0],c.at[1]},{c.rise[0],c.rise[1]},{slope[0],slope[1]}};
            }
        }
    }
    float highest = -LOS_SWEEP_STEEP;
    for (u32 n = 0; n < t->steps; n++) {
        t->highest[n] = highest;
        for (u32 i = t->first[n]; i; i = t->end[i-1].next) if (t->end[i-1].slope > highest) highest = t->end[i-1].slope;
    }
    return 1;
}
/* Whether terrain hides a target at this distance and slope. */
static int los_sweep_covered(const los_sweep_terrain *t, float at, float slope)
{
    u32 n = los_sweep_step(t,at);
    if (t->highest[n] > slope) return 1;
    for (u32 i = t->first[n]; i; i = t->end[i-1].next) if (t->end[i-1].slope > slope && t->end[i-1].at < at) return 1;
    for (u32 i = 0; i < t->objects; i++) {
        const los_sweep_object *o = &t->object[i];
        if (o->at[0] >= at) continue;
        float far = o->slope[1];
        if (o->at[1] > at) far = (o->rise[0]+(o->rise[1]-o->rise[0])*((at-o->at[0])/(o->at[1]-o->at[0])))/at;
        if ((o->slope[0] >= slope && far <= slope) || (o->slope[0] <= slope && far >= slope)) return 1;
    }
    return 0;
}

/* Every lattice point next to spoke index. state: one byte per lattice point, 1 seen and 2 hidden as world_overlay_point; a
 * point that is 1 already (another eye of a garrison) stays so. 0 when the line meets more zones or
 * terrain than the scratch holds. */
static int los_sweep_spoke(los_sweep_scratch *s, const los_world *w, const los_type_rules *rules, const los_sweep_query *q,
                           u32 index, u8 *state)
{
    u32 side = los_sweep_side(q), quarter = index/side, axis = quarter & 1, other = !axis, width = q->cells+1;
    int place = (int)(index%side), half = (int)q->cells/2;
    float sign = quarter < 2 ? 1 : -1, across = quarter == 0 || quarter == 3 ? 1 : -1;
    float low = (float)(2*place-(int)side)/(float)side, high = (float)(2*place+2-(int)side)/(float)side, tilt = (low+high)*.5f;
    float ox = q->origin[0]-q->eye[0], oy = q->origin[1]-q->eye[1], aside = ox*ox+oy*oy;
    int centred = aside < 1;                                    /* the disk's rim lies in the spoke's own direction */
    float length = q->radius+(centred ? 1 : wg_sqrt(aside)), unit = 1/wg_sqrt(1+tilt*tilt);
    los_tracer *t = s->tracer;
    s->world = w; s->rules = rules; s->eye_z = q->eye[2];
    s->from[0] = q->eye[0]; s->from[1] = q->eye[1];
    s->dir[axis] = sign*unit; s->dir[other] = across*tilt*unit;
    if (q->relief) {
        los_plane plane = {{q->eye[0],q->eye[1],q->eye[2]},sign,across*tilt,axis};
        if (!los_sweep_cross(&s->terrain,w,&plane,length*unit+q->step,q->step)) return 0;
    }
    int lined = 0;                                              /* the zones are looked up for the first point in sight */
    int k = los_world_floor((q->eye[axis]-q->grid[axis])/q->step)+half+(sign > 0 ? 0 : 1);
    float squared_radius = q->radius*q->radius;
    for (;; k += sign > 0 ? 1 : -1) {
        if (sign > 0 ? k > (int)q->cells : k < 0) break;
        if (k < 0 || k > (int)q->cells) continue;
        float p[2];
        p[axis] = q->grid[axis]+(float)(k-half)*q->step;
        float major = sign*(p[axis]-q->eye[axis]);
        if (!(major > 0)) continue;
        /* The one lattice point between this spoke's edges on this line, if any. Edges are the neighbours' too, to the bit. */
        float index_across = (q->eye[other]+across*tilt*major-q->grid[other])/q->step;
        int j = los_world_floor(index_across+.5f)+half;
        if (j < 0 || j > (int)q->cells) continue;
        p[other] = q->grid[other]+(float)(j-half)*q->step;
        float minor = across*(p[other]-q->eye[other]);
        if (!(minor >= low*major && minor < high*major)) continue;
        u32 x = (u32)(axis ? j : k), y = (u32)(axis ? k : j);
        u32 point = y*width+x;
        u8 *out = &state[point];
        if (*out == 1) continue;
        int rim = 0;
        float rx = p[0]-q->origin[0], ry = p[1]-q->origin[1], squared = rx*rx+ry*ry;
        if (squared > squared_radius) {
            /* Outside the disk: the ground on its rim in that direction, for patches that reach over it. */
            u32 level = 1;
            while (level < q->stride && x % (level*2) == 0 && y % (level*2) == 0) level *= 2;
            float guard = q->radius+q->step*(float)level*1.414214f;
            if (squared > guard*guard) continue;
            float scale = q->radius*.99999988f/wg_sqrt(squared);
            rim = 1;
            p[0] = q->origin[0]+rx*scale; p[1] = q->origin[1]+ry*scale;
            major = sign*(p[axis]-q->eye[axis]);
        }
        float dx = p[0]-q->eye[0], dy = p[1]-q->eye[1], at = wg_sqrt(dx*dx+dy*dy);
        *out = 2;
        if (!(major > 0)) continue;
        float ground = los_world_height(w,p[0],p[1]), z = ground+520, rise = z-q->eye[2];
        if (s->heights && !rim) s->heights[point] = ground;
        if (q->relief && los_sweep_covered(&s->terrain,major,rise/major)) {
            float reach = q->minimum+LOS_ENDPOINT_TOLERANCE;
            if (at*at+rise*rise > reach*reach) continue;
            *out = 1;
            if (s->seers) s->seers[point] = s->eye;
            continue;
        }
        if (!lined) {
            float to[2] = {q->eye[0]+s->dir[0]*length,q->eye[1]+s->dir[1]*length};
            lined = 1;
            t->intervals = t->runs = 0;
            if (w->zones.count && (!los_trace_zones(t,&w->zones,s->from,s->dir,length) || !los_trace_obstacles(t,w,s->from,to))) return 0;
            if (!t->intervals) los_add_run(t,1,1);
            else { los_resolve_overlaps(t); if (!los_join_runs(t,length)) return 0; }
            s->whole.count = s->cut.count = s->last.count = 0;
            s->whole.highest = s->cut.highest = s->last.highest = -LOS_SWEEP_STEEP;
            s->run = 0; s->start = s->stepped = 0; s->end = t->runs > 1 ? t->run[0].end*length : LOS_SWEEP_STEEP;
            s->ground = s->stepped_ground = los_sweep_ground(s,0);
        }
        if (!los_sweep_reach(s,at,length,q->relief)) return 0;
        if (!los_sweep_sees(s,q,at,ground,z)) continue;
        *out = 1;
        if (s->seers) s->seers[point] = s->eye;
    }
    return 1;
}

/* The lattice point right above or below the eye, if there is one: no spoke passes it, so it is traced by itself. */
static void los_sweep_centre(los_tracer *t, const los_world *w, const los_type_rules *rules, const los_sweep_query *q, u8 *state)
{
    int at[2], half = (int)q->cells/2;
    for (u32 i = 0; i < 2; i++) {
        at[i] = los_world_floor((q->eye[i]-q->grid[i])/q->step+.5f)+half;
        if (at[i] < 0 || at[i] > (int)q->cells || q->grid[i]+(float)(at[i]-half)*q->step != q->eye[i]) return;
    }
    u8 *out = &state[(u32)at[1]*(q->cells+1)+(u32)at[0]];
    los_trace_query line = {{q->eye[0],q->eye[1],q->eye[2]},{q->eye[0],q->eye[1],0},q->range,q->minimum,q->relief};
    los_trace_result r;
    if (*out == 1) return;
    line.to[2] = los_world_height(w,q->eye[0],q->eye[1])+520;
    if (los_trace(t,w,rules,&line,0,&r) == LOS_TRACE_OK) *out = (u8)r.state;
}
#endif
