/* The tracer as a host library, for check-tracer.py to run beside the game's own code. */
typedef unsigned int u32;
typedef unsigned char u8;
extern void *memset(void *, int, __SIZE_TYPE__);
extern void *memcpy(void *, const void *, __SIZE_TYPE__);
extern void *calloc(__SIZE_TYPE__, __SIZE_TYPE__);
#include "lib/util.h"
#define LOS_ENDPOINT_TOLERANCE 2.0f
#include "modules/los/los_world.h"
#include "modules/los/los_tracer.h"

static los_world world;
static los_tracer tracer;
static los_type_rules rules;

/* One flat array per part of the zone map: corners xyxyxy per triangle, types, and the joined grid lists. */
void host_zones(const float *grid, u32 columns, u32 rows, u32 count, const float *corners, const u32 *types,
                const u32 *start, const u32 *list)
{
    los_zones *z = &world.zones;
    memcpy(z->min,grid,8); memcpy(z->size,grid+2,8); memcpy(z->inverse,grid+4,8);
    z->columns = columns; z->rows = rows; z->count = count;
    z->zone = calloc(count+1,sizeof *z->zone); tracer.stamp = calloc(count+1,4); tracer.now = 0;
    z->start = calloc(columns*rows+1,4); z->list = calloc(start[columns*rows]+1,4);
    memcpy(z->start,start,(columns*rows+1)*4); memcpy(z->list,list,start[columns*rows]*4);
    for (u32 i = 0; i < count; i++) {
        for (u32 k = 0; k < 3; k++) { z->zone[i].x[k] = corners[i*6+k*2]; z->zone[i].y[k] = corners[i*6+k*2+1]; }
        z->zone[i].type = types[i];
    }
}
/* The ground as a lattice of triangles: columns x rows heights, step apart, from min on. */
void host_ground(const float *min, const float *max, u32 columns, u32 rows, float step, const float *z)
{
    los_faces *f = &world.faces;
    memcpy(world.min,min,8); memcpy(world.max,max,8); memcpy(f->min,min,8);
    f->columns = (u32)((max[0]-min[0])/LOS_FACE_CELL)+1; f->rows = (u32)((max[1]-min[1])/LOS_FACE_CELL)+1;
    f->count = f->ground = 0; f->face = calloc((columns-1)*(rows-1)*2,sizeof *f->face);
    for (u32 i = 0; i < (columns-1)*(rows-1)*2; i++) {
        static const u8 corner[2][3][2] = {{{0,0},{1,0},{0,1}},{{1,0},{1,1},{0,1}}};
        for (u32 k = 0; k < 3; k++) {
            u32 x = i/2%(columns-1)+corner[i&1][k][0], y = i/2/(columns-1)+corner[i&1][k][1];
            los_face *t = &f->face[f->count];
            t->x[k] = min[0]+(float)x*step; t->y[k] = min[1]+(float)y*step; t->z[k] = z[y*columns+x];
        }
        f->ground = ++f->count;
    }
    u32 cells = f->columns*f->rows, listed = 0;
    f->start = calloc(cells+1,4);
    for (u32 i = 0; i < f->count; i++) los_face_list(f,i,0);
    for (u32 i = 0; i < cells; i++) { listed += f->start[i]; f->start[i] = listed; }
    f->start[cells] = listed; f->list = calloc(listed+1,4);
    for (u32 i = f->count; i-- > 0;) los_face_list(f,i,1);
}
void host_obstacles(u32 count, const float *circles, const u32 *types)
{
    world.obstacles = count;
    for (u32 i = 0; i < count; i++)
        world.obstacle[i] = (los_obstacle){circles[i*3],circles[i*3+1],circles[i*3+2],types[i]};
}
void host_canopy(u32 type, float height) { rules.canopy[los_type_index(type)] = height; }
float host_height(float x, float y) { return los_world_height(&world,x,y); }
u32 host_rank(u32 type) { return los_type_rank(type); }
/* The walk's stretches; returns their number, or -1. intervals: how many zones and circles the ray met. */
int host_walk(const float *eye, const float *to, int relief, void *out, u32 *intervals)
{
    if (los_trace_walk(&tracer,&world,&rules,eye,to,relief) != LOS_TRACE_OK) return -1;
    *intervals = tracer.intervals;
    memcpy(out,tracer.stretch,tracer.stretches*sizeof tracer.stretch[0]);
    return (int)tracer.stretches;
}
/* Entries of start, end and type. */
void host_sort(los_interval *v, u32 count) { los_sort_intervals(v,v+count); }
