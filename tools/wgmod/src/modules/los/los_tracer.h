/* One ground sight line over the cached world (los_world.h), by the engine's own rules and without calling it: the same
 * answer as los_ground_trace. The zone part repeats the game's arithmetic step by step (tests/check-tracer.py runs the
 * game's code beside it and compares every bit); the relief ray crosses the same triangles as the game's, by other arithmetic. Reads
 * nothing but the world and its own scratch, so it runs on any thread.
 * Addresses are WarGame3.exe build 131544; tools/re/los-notes.md has the recovered rules. */
#ifndef WGMOD_LOS_TRACER_H
#define WGMOD_LOS_TRACER_H

#define LOS_TRACE_INTERVALS 1024
#define LOS_TRACE_RUNS 1024
typedef struct { float from, to; u32 type; } los_interval;   /* distances along the ray, seen from above */
typedef struct { float end; u32 type; } los_run;             /* share of the ray's length where the run ends */
typedef struct { float length; u32 type; } los_stretch;      /* the walk's answer: what the ray passes through, in 3D */
typedef struct {
    u32 *stamp, now;                                         /* per zone: the last ray that met it */
    u32 intervals, runs, stretches;
    los_interval interval[LOS_TRACE_INTERVALS], sorted[LOS_TRACE_INTERVALS];   /* as met; in order, without overlaps */
    los_run run[LOS_TRACE_RUNS];
    los_stretch stretch[LOS_TRACE_RUNS*2];
} los_tracer;

/* FULL: more zones on the ray than the scratch holds. */
enum { LOS_TRACE_OK, LOS_TRACE_FULL };

typedef struct {
    float eye[3], to[3], range, minimum;
    int relief;
} los_trace_query;
typedef struct {
    u32 state;       /* 1 visible, 2 hidden, as world_overlay_point */
    int blocked;     /* by relief or a hard zone */
    float range;     /* how far the eye sees in this direction */
    float relief;    /* distance to the terrain in the way; below 0 when there is none */
} los_trace_result;

/* Which of two overlapping types counts (F6CA10), by bit number. */
static const u8 g_los_type_rank[32] = {
    0,0x10,0x14,0x15,0x15,0x16,0x15,0x15, 0x0F,0x0A,0x07,0x08,0x0B,0x09,0x03,0x04,
    1,1,1,0x0C,0x0D,0x0E,0x13,0x11, 0x12,0x0F,0x0F,0x0F,0x0F,0x11,0x11,0};
static u32 los_type_rank(u32 type) { return type ? g_los_type_rank[__builtin_ctz(type)] : 0; }

/* Where the ray crosses the edge a-b (AEF4B0). */
static int los_edge_crossing(const float *from, const float *dir, float length, float ax, float ay, float bx, float by,
                             float *at)
{
    float ex = bx-ax, ey = by-ay, across = ey*dir[0]-ex*dir[1];
    if (across == 0) return 0;
    float along = ((from[1]-ay)*ex-(from[0]-ax)*ey)/across;
    if (0 > along || along > length) return 0;
    float part = ((dir[0]*along+from[0])-ax)*ex+((dir[1]*along+from[1])-ay)*ey;
    if (0 > part || part > ex*ex+ey*ey) return 0;
    *at = along;
    return 1;
}

static int los_zone_holds(const los_zone *z, float x, float y)   /* F6DAF0: strictly inside */
{
    for (u32 i = 0; i < 3; i++) {
        u32 j = i == 2 ? 0 : i+1;
        if (!((z->x[i]-z->x[j])*(y-z->y[i])+(x-z->x[i])*(z->y[j]-z->y[i]) > 0)) return 0;
    }
    return 1;
}

/* The part of the ray inside a zone triangle (F6D060). A ray through a corner can meet two edges at the same distance;
 * the game then drops the triangle, and so does this. */
static int los_zone_interval(const los_zone *z, const float *from, const float *dir, float length, los_interval *out)
{
    /* Most candidates lie clear of the ray's line: leave those early, by more than rounding could change. */
    float side[3];
    for (u32 i = 0; i < 3; i++) side[i] = (z->x[i]-from[0])*dir[1]-(z->y[i]-from[1])*dir[0];
    if ((side[0] > 2 && side[1] > 2 && side[2] > 2) || (side[0] < -2 && side[1] < -2 && side[2] < -2)) return 0;
    float first = 0, last = 0, at;
    u32 hits = 0;
    for (u32 i = 0; i < 3; i++) {
        u32 j = i == 2 ? 0 : i+1;
        if (!los_edge_crossing(from,dir,length,z->x[i],z->y[i],z->x[j],z->y[j],&at)) continue;
        if (hits++) last = at; else first = at;
    }
    if (!hits) {
        if (!los_zone_holds(z,from[0],from[1])) return 0;
        first = 0; last = length;
    } else if (hits == 1) {
        if (los_zone_holds(z,from[0],from[1])) { last = first; first = 0; }
        else if (los_zone_holds(z,dir[0]*length+from[0],dir[1]*length+from[1])) last = length;
        else return 0;
    } else if (first == last) return 0;
    else if (first > last) { at = first; first = last; last = at; }
    out->from = first; out->to = last; out->type = z->type;
    return 1;
}

static int los_trace_cell(los_tracer *t, const los_zones *zones, u32 cell, const float *from, const float *dir, float length)
{
    for (u32 i = zones->start[cell], end = zones->start[cell+1]; i < end; i++) {
        u32 zone = zones->list[i];
        if (t->stamp[zone] == t->now) continue;
        t->stamp[zone] = t->now;
        if (t->intervals == LOS_TRACE_INTERVALS) return 0;
        if (los_zone_interval(&zones->zone[zone],from,dir,length,&t->interval[t->intervals])) t->intervals++;
    }
    return 1;
}

/* Every zone on the ray, once each, in the order the game meets them: its grid columns from left to right (F693D0). */
static int los_trace_zones(los_tracer *t, const los_zones *zones, const float *from, const float *dir, float length)
{
    if (!++t->now) { memset(t->stamp,0,zones->count*sizeof t->stamp[0]); t->now = 1; }
    float end[2] = {dir[0]*length+from[0],dir[1]*length+from[1]};
    int c0 = los_world_floor((from[0]-zones->min[0])*zones->inverse[0]);
    int c1 = los_world_floor((end[0]-zones->min[0])*zones->inverse[0]);
    int rightward = c0 <= c1, lowest = rightward ? c0 : c1;
    u32 first = los_grid_clamp(lowest,zones->columns), last = los_grid_clamp(rightward ? c1 : c0,zones->columns);
    if (first == last) {
        u32 r0 = los_grid_clamp(los_world_floor((from[1]-zones->min[1])*zones->inverse[1]),zones->rows);
        u32 r1 = los_grid_clamp(los_world_floor((end[1]-zones->min[1])*zones->inverse[1]),zones->rows);
        for (u32 r = r0 < r1 ? r0 : r1, stop = r0 < r1 ? r1 : r0; r <= stop; r++)
            if (!los_trace_cell(t,zones,r*zones->columns+first,from,dir,length)) return 0;
        return 1;
    }
    const float *left = rightward ? from : end;
    float slope = dir[1]/dir[0], rise = zones->size[0]*slope, y;
    if (zones->min[0] > left[0]) y = (zones->min[0]-left[0])*slope+left[1];
    else y = left[1]-(left[0]-((float)lowest*zones->size[0]+zones->min[0]))*slope;
    for (u32 c = first; c <= last; c++) {
        float next = y+rise;
        int r0 = los_world_floor((y-zones->min[1])*zones->inverse[1]);
        int r1 = los_world_floor((next-zones->min[1])*zones->inverse[1]);
        u32 low = los_grid_clamp(r0 < r1 ? r0 : r1,zones->rows), high = los_grid_clamp(r0 < r1 ? r1 : r0,zones->rows);
        for (u32 r = low; r <= high; r++)
            if (!los_trace_cell(t,zones,r*zones->columns+c,from,dir,length)) return 0;
        y = next;
    }
    return 1;
}

/* The two crossings of the line from-to with a circle (537C50). */
static int los_circle_line(const los_obstacle *o, const float *from, const float *to, float *a, float *b)
{
    float dx = to[0]-from[0], dy = to[1]-from[1], x0 = from[0], y0 = from[1];
    if (dx != 0) {
        float m = dy/dx, base = y0-x0*m, mm = m*m, scale = mm+1, shift = o->x*m;
        float off = shift-o->y+base, left = o->radius*o->radius*scale-off*off;
        if (0 >= left) return 0;
        float s = wg_sqrt(left), my = o->y*mm+shift+base, mx = o->y*m+o->x-base*m, sm = s*m;
        a[0] = (mx+s)/scale; a[1] = (sm+my)/scale;
        b[0] = (mx-s)/scale; b[1] = (my-sm)/scale;
        return 1;
    }
    float squared = dx*dx+dy*dy, twice = (x0-o->x)*dx+(y0-o->y)*dy;
    twice += twice;
    float dot = o->y*y0+o->x*x0;
    float rest = (o->y*o->y+y0*y0)+(o->x*o->x+x0*x0)-(dot+dot)-o->radius*o->radius;
    float left = twice*twice-rest*(squared*4);
    if (0 >= left) return 0;
    float s = wg_sqrt(left), t1 = (s-twice)/(squared+squared), t2 = (-twice-s)/(squared+squared);
    a[0] = dx*t1+x0; a[1] = dy*t1+y0;
    b[0] = dx*t2+x0; b[1] = dy*t2+y0;
    return 1;
}
static int los_between(const float *from, const float *to, const float *p)
{
    for (u32 i = 0; i < 2; i++) {
        float low = to[i] > from[i] ? from[i] : to[i], high = to[i] > from[i] ? to[i] : from[i];
        if (from[i] != to[i] && (low > p[i] || p[i] >= high)) return 0;
    }
    return 1;
}
static float los_plan_distance(const float *a, const float *b)
{
    float dx = b[0]-a[0], dy = b[1]-a[1];
    return wg_sqrt(dy*dy+dx*dx);
}

/* Smoke lies over the zones as circles (A7F590 -> DEBCD0). */
static int los_trace_obstacles(los_tracer *t, const los_world *w, const float *from, const float *to)
{
    float length = los_plan_distance(from,to);
    if (length == 0) return 1;
    for (u32 i = 0; i < w->obstacles; i++) {
        const los_obstacle *o = &w->obstacle[i];
        float squared = o->radius*o->radius, a[2], b[2], start = 0, end = length;
        float fx = from[0]-o->x, fy = from[1]-o->y, tx = to[0]-o->x, ty = to[1]-o->y;
        int starts = squared >= fy*fy+fx*fx, ends = squared >= ty*ty+tx*tx;
        if (!starts || !ends) {
            if (!los_circle_line(o,from,to,a,b)) continue;
            int has_a = los_between(from,to,a), has_b = los_between(from,to,b);
            if (!has_a && !has_b) continue;
            if (!has_a) memcpy(a,b,sizeof a);
            if (!has_a || !has_b) {
                if (starts) memcpy(b,from,sizeof b);
                else if (ends) memcpy(b,to,sizeof b);
                else continue;
            }
            start = los_plan_distance(from,a); end = los_plan_distance(from,b);
            if (start == end) continue;
            if (start > end) { float swap = start; start = end; end = swap; }
        }
        if (t->intervals == LOS_TRACE_INTERVALS) return 0;
        t->interval[t->intervals++] = (los_interval){start,end,o->type};
    }
    return 1;
}

/* By start, and equal starts in the very order the game's std::sort leaves them (F66CD0): which of two zones that begin
 * at one point comes first can leave a sliver of the other. Insertion up to 32, else partition around a median. */
static void los_swap_intervals(los_interval *a, los_interval *b) { los_interval v = *a; *a = *b; *b = v; }
static void los_median3(los_interval *a, los_interval *b, los_interval *c)
{
    if (b->from < a->from) los_swap_intervals(b,a);
    if (c->from < b->from) {
        los_swap_intervals(c,b);
        if (b->from < a->from) los_swap_intervals(b,a);
    }
}
static void los_sort_intervals(los_interval *first, los_interval *last)
{
    while (last-first > 32) {
        los_interval *middle = first+(last-first)/2, *end = last-1;
        if (end-first > 40) {
            int step = (int)((end-first+1)/8);
            los_median3(first,first+step,first+2*step);
            los_median3(middle-step,middle,middle+step);
            los_median3(end-2*step,end-step,end);
            los_median3(first+step,middle,end-step);
        } else los_median3(first,middle,end);
        /* low..high: equal to the pivot; up: next to look at above it; down: end of what is left below it. */
        los_interval *low = middle, *high = middle+1;
        while (first < low && !(low[-1].from < low->from) && !(low->from < low[-1].from)) low--;
        while (high < last && !(high->from < low->from) && !(low->from < high->from)) high++;
        los_interval *up = high, *down = low;
        for (;;) {
            for (; up < last; up++) {
                if (low->from < up->from) continue;
                if (up->from < low->from) break;
                if (high++ != up) los_swap_intervals(high-1,up);
            }
            for (; first < down; down--) {
                if (down[-1].from < low->from) continue;
                if (low->from < down[-1].from) break;
                if (--low != down-1) los_swap_intervals(low,down-1);
            }
            if (down == first && up == last) break;
            if (down == first) {
                if (high != up) los_swap_intervals(low,high);
                high++;
                los_swap_intervals(low++,up++);
            } else if (up == last) {
                if (--down != --low) los_swap_intervals(down,low);
                los_swap_intervals(low,--high);
            } else los_swap_intervals(up++,--down);
        }
        if (low-first < last-high) { los_sort_intervals(first,low); first = high; }
        else { los_sort_intervals(high,last); last = low; }
    }
    for (los_interval *i = first+1; i < last; i++) {
        los_interval v = *i, *j = i;
        for (; j > first && v.from < j[-1].from; j--) *j = j[-1];
        *j = v;
    }
}

/* An interval's start moved: put it back in order. */
static void los_settle_interval(los_interval *v, u32 at, u32 count)
{
    for (; at+1 < count && v[at+1].from < v[at].from; at++) {
        los_interval swap = v[at]; v[at] = v[at+1]; v[at+1] = swap;
    }
}

/* Where zones overlap, the higher rank counts (F6F630). Leaves disjoint intervals in order in sorted. The game removes
 * and inserts within one array; reading on from next instead, dropping one costs nothing. */
static void los_resolve_overlaps(los_tracer *t)
{
    los_sort_intervals(t->interval,t->interval+t->intervals);
    los_interval *v = t->interval, current = v[0];   /* v[next..count) is still to come */
    u32 next = 1, count = t->intervals, kept = 0;
    while (next < count) {
        los_interval *n = &v[next];
        if (!(current.to > n->from)) {
            t->sorted[kept++] = current;
            current = v[next++];
            continue;
        }
        if (current.to >= n->to) {
            if (los_type_rank(current.type) < los_type_rank(n->type)) {
                /* A stronger zone inside this one splits it in three. */
                los_interval rest = {n->to,current.to,current.type};
                current.to = n->from;
                v[next-1] = *n; *n = rest;
                los_settle_interval(v,next,count);
                next--;
            } else next++;
            continue;
        }
        if (1 > current.to-n->from) current.to = n->from;
        if (current.type == n->type) { current.to = n->to; next++; }
        else if (los_type_rank(current.type) < los_type_rank(n->type)) current.to = n->from;
        else { n->from = current.to; los_settle_interval(v,next,count); }
    }
    t->sorted[kept++] = current;
    t->intervals = kept;
}

static int los_add_run(los_tracer *t, float end, u32 type)
{
    if (t->runs == LOS_TRACE_RUNS) return 0;
    t->run[t->runs++] = (los_run){end,type};
    return 1;
}

/* Intervals to runs that cover the whole ray (F6B2F0): gaps of up to 10 units close, longer ones are open ground
 * (type 1), and a weak sliver between two parts of one stronger zone joins it. */
static int los_join_runs(los_tracer *t, float length)
{
    const los_interval *v = t->sorted;
    float covered = 0;
    u32 previous = 1;
    for (u32 i = 0; i < t->intervals; previous = v[i].type, i++) {
        if (v[i].from == v[i].to) continue;
        u32 type = v[i].type;
        if (v[i].from-covered > 10) {
            if (type != 1 && !los_add_run(t,v[i].from/length,1)) return 0;
            if (!los_add_run(t,v[i].to/length,type)) return 0;
        } else {
            if (i+1 < t->intervals && v[i+1].type == previous && 10 > v[i+1].from-covered &&
                los_type_rank(type) < los_type_rank(previous)) type = previous;
            if (t->runs && t->run[t->runs-1].type == type) t->run[t->runs-1].end = v[i].to/length;
            else if (!los_add_run(t,v[i].to/length,type)) return 0;
        }
        covered = v[i].to;
    }
    if (length > covered+10) {
        if (t->runs && t->run[t->runs-1].type <= 1) t->run[t->runs-1].end = 1;
        else return los_add_run(t,1,1);
    }
    return 1;
}

/* Long runs are cut into steps, finer in the first and last (AF0680), so the canopy follows the ground under it. */
static int los_split_runs(los_tracer *t, float middle, float ends)
{
    u32 count = t->runs;
    if (count > LOS_TRACE_RUNS/2) return 0;
    los_run *source = &t->run[LOS_TRACE_RUNS-count];
    for (u32 i = count; i-- > 0;) source[i] = t->run[i];
    t->runs = 0;
    float start = 0;
    for (u32 i = 0; i < count; i++) {
        los_run r = source[i];
        float step = i == 0 || i+1 == count ? ends : middle, part = r.end-start, at = start;
        if (part > step && r.type > 1) for (u32 n = (u32)(part/step); n > 0; n--) {
            at = step+at;
            if (at > r.end) break;
            if (t->runs+count-i >= LOS_TRACE_RUNS) return 0;
            t->run[t->runs++] = (los_run){at,r.type};
        }
        t->run[t->runs++] = r;
        start = r.end;
    }
    return 1;
}

static void los_add_stretch(los_tracer *t, u32 type, float length)   /* AEFFB0 */
{
    if (t->stretches && t->stretch[t->stretches-1].type == type) {
        los_stretch *last = &t->stretch[t->stretches-1];
        last->length = length+last->length;
    } else t->stretch[t->stretches++] = (los_stretch){length,type};
}

/* The walk itself (AEDCB0): which terrain types the ray passes through, and for how long. With relief, a zone counts
 * only where the ray is below its canopy: a level line over the higher of the ground at the run's two ends. */
static int los_trace_walk(los_tracer *t, const los_world *w, const los_type_rules *rules, const float *eye,
                          const float *to, int relief)
{
    float from[3] = {eye[0],eye[1],relief ? eye[2] : 0};
    float d[3] = {to[0]-eye[0],to[1]-eye[1],relief ? to[2]-eye[2] : 0};
    t->intervals = t->runs = t->stretches = 0;
    float xx = d[0]*d[0], yy = d[1]*d[1], zz = d[2]*d[2], squared = (xx+zz)+yy;
    if (squared == 0) return LOS_TRACE_OK;   /* the game gives one run of no length */
    union { float f; u32 u; } root = {squared};
    float half = .5f*squared;
    root.u = 0x5F3759DFu-(root.u >> 1);
    root.f *= 1.5f-root.f*root.f*half;
    root.f *= 1.5f-root.f*root.f*half;
    float unit[3] = {d[0]*root.f,d[1]*root.f,d[2]*root.f}, length = wg_sqrt(xx+yy), dir[2] = {1,0};
    if (length != 0) {
        float scale = 1/wg_sqrt(unit[0]*unit[0]+unit[1]*unit[1]);
        dir[0] = scale*unit[0]; dir[1] = scale*unit[1];
    }
    /* Without any zone on the map the game does not look at smoke either (F6EDF6). */
    if (w->zones.count && (!los_trace_zones(t,&w->zones,from,dir,length) || !los_trace_obstacles(t,w,eye,to)))
        return LOS_TRACE_FULL;
    if (!t->intervals) los_add_run(t,1,1);
    else {
        los_resolve_overlaps(t);
        if (!los_join_runs(t,length)) return LOS_TRACE_FULL;
    }
    if (relief && length > 52000) {
        float step = 52000/length;
        if (!los_split_runs(t,step,step*.1f)) return LOS_TRACE_FULL;
    }
    float tilt = 1/wg_sqrt(unit[2]*unit[2]+1), slope[2] = {tilt,tilt*unit[2]};
    float last[3] = {from[0],from[1],from[2]}, ground = 0, plan[2] = {from[0],from[1]};
    int grounded = 0;   /* ground is the height at the end of the run before this one */
    for (u32 i = 0; i < t->runs; i++) {
        los_run r = t->run[i];
        float at[3] = {from[0]+d[0]*r.end,from[1]+d[1]*r.end,from[2]+d[2]*r.end};
        float x = at[0]-last[0], y = at[1]-last[1], z = at[2]-last[2], part = wg_sqrt((x*x+z*z)+y*y);
        if (!relief || r.type <= 1) { los_add_stretch(t,r.type,part); grounded = 0; }
        else {
            float next, canopy = rules->canopy[los_type_index(r.type)];
            if (!grounded) ground = los_world_height(w,plan[0],plan[1]);
            next = los_world_height(w,d[0]*r.end+from[0],d[1]*r.end+from[1]);
            float low = ground+canopy, high = next+canopy, top = low > high ? low : high;
            int starts = top > last[2], ends = top > at[2] || i+1 == t->runs;
            ground = next; grounded = 1;
            if (starts == ends) los_add_stretch(t,starts ? r.type : 0,part);
            else {
                float cross = part, origin[2] = {0,last[2]};
                los_edge_crossing(origin,slope,part,0,top,part,top,&cross);
                float rest = part-cross;
                if (!(rest > 0)) rest = 0;
                los_add_stretch(t,ends ? 0 : r.type,cross);
                los_add_stretch(t,ends ? r.type : 0,rest);
            }
        }
        plan[0] = d[0]*r.end+from[0]; plan[1] = d[1]*r.end+from[1];
        for (u32 k = 0; k < 3; k++) last[k] = at[k];
    }
    return LOS_TRACE_OK;
}

/* The nearest terrain between eye and to, as a share of the way; 1 when nothing is in between. A face counts from either
 * side, and one the ray only touches counts, as in the engine's own ray through the same faces (BAED80). */
static float los_trace_relief(const los_world *w, const float *eye, const float *to)
{
    los_plane p = los_plane_make(eye,to[0]-eye[0],to[1]-eye[1]);
    float reach = (to[p.axis]-eye[p.axis])*p.sign, nearest = reach, begins;
    if (!(reach > 0)) return 1;                                 /* straight up or down: not asked for */
    float slope = (to[2]-eye[2])/reach;
    los_cells cells;
    int low, high, line;
    u32 seen[64];
    los_cells_begin(&cells,&w->faces,&p,reach,seen,64);
    while (los_cells_next(&cells,&low,&high,&line,&begins) && begins <= nearest) for (int across = low; across <= high; across++) {
        u32 cell = los_cells_index(&cells,line,across);
        for (u32 i = w->faces.start[cell], end = w->faces.start[cell+1]; i < end; i++) {
            u32 face = w->faces.list[i];
            los_cut c;
            if (los_cells_again(&cells,face) || !los_face_cut(&p,&w->faces.face[face],&c) || c.at[0] >= nearest) continue;
            float before = slope*c.at[0]-c.rise[0], after = slope*c.at[1]-c.rise[1];
            if ((before > 0 && after > 0) || (before < 0 && after < 0)) continue;
            float at = before != after ? c.at[0]+(c.at[1]-c.at[0])*(before/(before-after)) : c.at[0];
            if (at < nearest) nearest = at;
        }
    }
    return nearest/reach;
}

/* los_ground_trace and the verdict of los_ground_classify_from, on the cached world. relief: use this distance to the
 * terrain in the way (below 0: none) instead of tracing it, to tell the two halves' differences apart; or null. */
static int los_trace(los_tracer *t, const los_world *w, const los_type_rules *rules, const los_trace_query *q,
                     const float *relief, los_trace_result *out)
{
    float squared = 0, range = q->range, cutoff = range;
    for (u32 i = 0; i < 3; i++) { float d = q->to[i]-q->eye[i]; squared += d*d; }
    out->blocked = 0; out->relief = -1; out->range = range; out->state = 1;
    if (squared == 0) return LOS_TRACE_OK;
    if (relief) out->relief = *relief;
    else if (q->relief) {
        float nearest = los_trace_relief(w,q->eye,q->to);
        if (nearest < 1) out->relief = wg_sqrt(squared)*nearest;
    }
    if (out->relief >= 0 && out->relief < cutoff) {
        cutoff = out->relief; out->blocked = 1;
        float reach = (q->minimum > cutoff ? q->minimum : cutoff)+LOS_ENDPOINT_TOLERANCE;
        if (squared > reach*reach) { out->range = cutoff; out->state = 2; return LOS_TRACE_OK; }
    }
    int walked = los_trace_walk(t,w,rules,q->eye,q->to,q->relief);
    if (walked != LOS_TRACE_OK) return walked;
    float total[LOS_TYPES], distance = 0;
    u8 order[LOS_TYPES], met[LOS_TYPES];
    u32 types = 0, last_clear = t->stretches ? t->stretches-1 : 0;
    memset(met,0,sizeof met);
    while (last_clear && rules->hard[los_type_index(t->stretch[last_clear].type)]) last_clear--;
    int starts_in_cover = 1;
    for (u32 i = 0; i < t->stretches; i++) {
        u32 type = los_type_index(t->stretch[i].type);
        int blocks = rules->hard[type] != 0;
        if (!blocks) starts_in_cover = 0;
        else if (starts_in_cover || i >= last_clear) blocks = 0;
        if (blocks) { if (distance < cutoff) cutoff = distance; out->blocked = 1; }
        if (blocks || rules->costly[type]) {
            if (!met[type]) { met[type] = 1; total[type] = 0; order[types++] = (u8)type; }
            total[type] += t->stretch[i].length;
        }
        distance += t->stretch[i].length;
    }
    for (u32 i = 0; i < types; i++) {
        range -= rules->cost[order[i]]*total[order[i]];
        if (range <= q->minimum) { range = q->minimum; break; }
    }
    if (cutoff < range) range = cutoff;
    out->range = range;
    if (q->minimum > range) range = q->minimum;
    range += LOS_ENDPOINT_TOLERANCE;
    out->state = squared <= range*range ? 1 : 2;
    return LOS_TRACE_OK;
}
#endif
