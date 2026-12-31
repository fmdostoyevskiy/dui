/* Current LOS query, producer, mesh and owned-task regression tests.
 * Engine/Win32 calls are mocked; this does not prove the Windows ABI or game layouts. */
#define _GNU_SOURCE
#include <sys/mman.h>
#include <ucontext.h>
#include <stdio.h>
typedef unsigned int u32;
typedef unsigned char u8;
typedef int BOOL;
typedef void *HANDLE;
#define WINAPI __attribute__((stdcall))
#define THISCALL __attribute__((thiscall))
static int failed, alt;
static float stealth_distance_scale = .000385f;
static u8 visibility_module[0x1C0];
static u32 tick = 1000, counter_step, forward_calls, height_cost = 4;
static long long counter;
static int missing_terrain, high_terrain, bumpy_terrain, contour_oracle;
static float minimum_range, distance_multiplier = 1;
static u8 shooter[0x1A4], shooter_spatial[0xE8], descriptor[0x40], cursor[0x90], selection[0x34];
static u8 world[0x70], viewing_player[0x60];
static void *manager = world;
static void *memset(void *d,int c,u32 n) { u8 *p=d; while(n--) *p++=(u8)c; return d; }
static void *memcpy(void *d,const void *s,u32 n) { u8 *p=d; const u8 *q=s; while(n--) *p++=*q++; return d; }
static int memcmp(const void *a,const void *b,u32 n) { const u8 *p=a,*q=b; for (; n--; p++,q++) if (*p!=*q) return *p-*q; return 0; }
static void log_s(const char *s) { (void)s; }
static void log_hex(const char *s,u32 v) { (void)s; (void)v; }
#define IMAGE_LO 0x00400000u
#define IMAGE_HI 0x02268000u
static int heap_ptr(const void *p) { return (u32)p >= 0x10000; }
static int mapped_ptr(const void *p, u32 n) { (void)n; return heap_ptr(p); }
static int probe_copy(void *dst, const void *src, u32 n) { if (!heap_ptr(src)) return 0; memcpy(dst,src,n); return 1; }
static u32 WINAPI GetTickCount(void) { return tick; }
static BOOL WINAPI QueryPerformanceCounter(long long *out) { *out=counter; counter+=counter_step; return 1; }
static BOOL WINAPI QueryPerformanceFrequency(long long *out) { *out=1000000; return 1; }
static HANDLE WINAPI GetModuleHandleA(const char *s) { (void)s; return 0; }
static void *WINAPI GetProcAddress(HANDLE h,const char *s) { (void)h; (void)s; return 0; }
static void *hook(u32 at,const u8 *expect,u32 n,void *to) { (void)at; (void)expect; (void)n; (void)to; return 0; }
static void patch_bytes(u32 at,const u8 *bytes,u32 n) { (void)at; (void)bytes; (void)n; }
typedef struct { u32 at, n, hash; } wg_fingerprint;
static int images_match(const wg_fingerprint *guards, u32 n) { (void)guards; (void)n; return 0; }
static int g_los_overlay;
static u32 g_los_overlay_cells=512, g_los_overlay_budget=3000, g_los_overlay_opacity=100, g_los_overlay_grid_metres=100;
static int g_los_profile, g_los_alt_double_tap;
static int g_artillery;
static int g_orders, g_orders_always, g_orders_incoming;
static u32 g_orders_always_opacity = 100;
#define WG_HOST_NOGUARD   /* guards run their body once: the asm is i386 (tests/crash-log.c covers it) */
#include "../src/fault_guard.h"
#include "../src/los.h"
extern int puts(const char *);
extern int printf(const char *,...);
#define CHECK(c) do { if (!(c) && !failed) { failed=__LINE__; printf("Failed line %d: %s\n",__LINE__,#c); } } while(0)
/* Only left Alt may be read: right Alt does nothing. */
static short WINAPI key_state(int key) { CHECK(key==0xA4); return alt ? (short)0x8000 : 0; }
/* Hold Alt with OPT (1) or SLT (2) selected on the rail; 0 releases Alt. */
static void hold_mode(u32 mode)
{
    alt = mode != 0;
    g_los_controls = mode ? LOS_CONTROL_HELD | LOS_CONTROL_MESH | (mode == 2 ? LOS_CONTROL_STEALTH : LOS_CONTROL_OPTICS) : 0;
}
static float terrain_z(float x,float y)
{ return 32767.0625f+x*.002f+y*.003f+(high_terrain ? 10000 : 0)+
    (bumpy_terrain && x > 12 && x < 24 ? 100 : 0); }
static struct { u32 before; los_mesh_vertex v[256]; u32 after; } vertices;
static struct { u32 before; u32 v[384]; u32 after; } indices;
static u32 batch[1], mesh_vtable[3], short_indices, allocated_quads, allocations, commits, emitted;
static int missing_vertices, excessive_base;
static int capture_contours;
static float ring_slack; /* fast sweeps interpolate ring heights between 60 sampled angles */
static u32 contour_pixels[512*512];
static void capture_triangle(const los_mesh_vertex *, const los_mesh_vertex *, const los_mesh_vertex *);
static u8 visited[LOS_OVERLAY_MAX_POINTS];
static u8 module_descriptor[0x20C], optics[0x80];
static void *module_descriptor_ptr = module_descriptor;
static u32 module_tables[4], table[1], table_vtable[16], optics_array[32];
static u8 relief_enabled = 1, obstacles_enabled = 1;
static u8 terrain_types[3][0x60];
static float run_lengths[16];
static u32 run_types[16], run_count, ground_queries, snapshot_calls, render_in_snapshot, rendered_in_snapshot;
static int terrain_hit, use_heap_vectors, frees, allocator_frees, map_cleanups, endpoint_oracle;
static float terrain_distance = 100, optics_range = 13000;
static u32 shooter_kind = 2;
static u8 district_link[0x70], district_descriptor[0x30];
static u32 district_table[1], district_vtable[16], district_array[32];
static float district_points[2][5] = {{-100,0,0,0,0},{100,0,0,0,0}};
static u32 district_count = 2, district_cleanups;
static int district_obstacles;
static float district_clear_eye_x = -100;
static u8 heap_runs[128], heap_cells[128], heap_scratch[4][128];
static u8 tasks[4][0x48], proxy[0xB4], task_resources[0x14], task_resource[0x30];
static u32 tasks_allocated, tasks_registered, tasks_removed, proxy_updates, proxy_destroys;
static u32 tasks_pending[4], task_callbacks, tasks_rescheduled;
static void *task_manager = (void *)0x123;

static void check_progressive_order(void)
{
    for (u32 cells = 16; cells <= 512; cells += 2) {
        u32 count = (cells+1)*(cells+1), coarse_stride = los_overlay_coarse_stride(cells);
        u32 n = cells/coarse_stride;
        memset(visited,0,count);
        for (u32 i = 0; i < count; i++) {
            u32 index = los_overlay_grid_index_stride(cells,i,coarse_stride);
            CHECK(index < count);
            if (index >= count) return;
            CHECK(!visited[index]); visited[index] = 1;
            if (i < (n+1)*(n+1))
                CHECK(index % (cells+1) % coarse_stride == 0 && index / (cells+1) % coarse_stride == 0);
        }
        for (u32 i = 0; i < count; i++) CHECK(visited[i]);
    }
}

static void check_mesh_reduction(void)
{
    los_overlay_frame *frame = &g_los_overlay_work;
    frame->header.detection.count = LOS_OVERLAY_MAX_RINGS;
    frame->header.cells = 512; frame->header.active = frame->header.mesh = 1;
    frame->header.next = los_overlay_decoration_points(frame)+513*513;
    memset(frame->ring,0,sizeof frame->ring);
    for (u32 y = 0; y <= 512; y++) for (u32 x = 0; x <= 512; x++) {
        los_overlay_point *p = &frame->points[y*513+x];
        p->state = 2; p->position[0] = (float)x; p->position[1] = (float)y;
        p->position[2] = terrain_z((float)x,(float)y);
    }
    los_overlay_cache_mesh(frame);
    CHECK(g_los_overlay_quad_count == 32*32); /* 256 flat fine faces become one. */
    u32 island = 4*513+4;
    frame->points[island].state = 1;
    los_overlay_cache_mesh(frame); CHECK(g_los_overlay_quad_count > 32*32);
    frame->points[island].state = 2;
    frame->points[island].position[2] += 100;
    los_overlay_cache_mesh(frame); CHECK(g_los_overlay_quad_count > 32*32); /* Preserve a ridge. */
    frame->points[island].position[2] -= 100;
    for (u32 i = 0; i < LOS_OVERLAY_MAX_POINTS; i++) frame->points[i].state = 1;
    los_overlay_cache_mesh(frame); CHECK(!g_los_overlay_quad_count);
    frame->points[island].state = 2;
    los_overlay_cache_mesh(frame); CHECK(g_los_overlay_quad_count == 4); /* Hidden interior, clear corners. */
    frame->points[island].state = 3;
    los_overlay_cache_mesh(frame); CHECK(!g_los_overlay_quad_count);
    /* Only coarse samples available: display a preview instead of waiting for fine samples. */
    for (u32 i = 0; i < LOS_OVERLAY_MAX_POINTS; i++) frame->points[i].state = 0;
    const u32 corners[4] = {0,16,16*513,16*513+16};
    frame->header.next = los_overlay_decoration_points(frame)+33*33;
    for (u32 i = 0; i < 4; i++) frame->points[corners[i]].state = 2;
    los_overlay_cache_mesh(frame); CHECK(g_los_overlay_quad_count == 1);
    frame->points[island].state = 3;
    los_overlay_cache_mesh(frame); CHECK(!g_los_overlay_quad_count);
    frame->header.next = los_overlay_decoration_points(frame)+513*513;
    /* Worst case: every cell crosses a visibility boundary, plus a full ring. */
    for (u32 y = 0; y <= 512; y++) for (u32 x = 0; x <= 512; x++)
        frame->points[y*513+x].state = (x+y)%2 ? 1 : 2;
    for (u32 i = 0; i < los_overlay_ring_points(frame); i++) frame->ring[i].state = 1;
    los_overlay_cache_mesh(frame); CHECK(g_los_overlay_quad_count == 512*512+LOS_OVERLAY_MAX_RINGS*LOS_OVERLAY_RING);
    for (u32 i = 0; i < g_los_overlay_quad_count; i++) {
        const los_overlay_quad *p = &g_los_overlay_quads[i];
        CHECK(p->a < LOS_OVERLAY_MAX_POINTS+los_overlay_ring_points(frame) && p->b < LOS_OVERLAY_MAX_POINTS+los_overlay_ring_points(frame) &&
              p->c < LOS_OVERLAY_MAX_POINTS+los_overlay_ring_points(frame) && p->d < LOS_OVERLAY_MAX_POINTS+los_overlay_ring_points(frame));
    }
}

static void THISCALL overlay_allocate(void *b, los_mesh_allocation *out, u32 v, u32 n, u32 a, u32 c)
{
    CHECK(b == batch && v && v <= 256 && v % 4 == 0 && n == v/4*6 && !a && !c);
    allocated_quads = v/4; allocations++;
    memset(&vertices,0xCC,sizeof vertices); memset(&indices,0xCC,sizeof indices);
    vertices.before = vertices.after = 0x12345678; indices.before = indices.after = 0x87654321;
    out->vertices = missing_vertices ? 0 : (u32)vertices.v;
    out->indices = (u32)indices.v; out->short_indices = short_indices;
    out->base_vertex = excessive_base ? 65535 : 100; out->handle = 123;
}
static void THISCALL overlay_commit(void *b, u32 handle)
{
    CHECK(b == batch && handle == 123); commits++;
    CHECK(vertices.before == 0x12345678 && vertices.after == 0x12345678);
    CHECK(indices.before == 0x87654321 && indices.after == 0x87654321);
    if (missing_vertices || excessive_base) {
        CHECK(vertices.v[0].colour == 0xCCCCCCCC && indices.v[0] == 0xCCCCCCCC); return;
    }
    for (u32 i = 0; i < allocated_quads * 6; i++) {
        u32 n = short_indices ? ((unsigned short *)indices.v)[i] : indices.v[i];
        CHECK(n >= 100 && n < 100 + allocated_quads*4);
    }
    u32 index_words = allocated_quads * (short_indices ? 3 : 6);
    if (index_words < 384) CHECK(indices.v[index_words] == 0xCCCCCCCC);
    for (u32 i = 0; i < allocated_quads*4; i++) {
        const los_mesh_vertex *v = &vertices.v[i];
        u32 rgb = v->colour & 0xFFFFFF;
        int weapon = rgb == 0xFFFFFF || rgb == 0xBABABA || rgb == 0x878787 || rgb == 0xD6D6D6 || rgb == 0xCDD700;
        int caption = rgb == 0xFF5454 || rgb == 0xFFA845 || rgb == 0x7FFF75 || rgb == 0x75FFFF ||
                      (weapon && rgb != 0xCDD700);
        float height = terrain_z(v->position[0],v->position[1]);
        int grid = v->colour == 0xA0FFFFFF || v->colour == 0x50FFFFFF;
        CHECK(los_close(v->position[2],height+26,.02f+ring_slack) ||
              (v->colour == 0xFFFFFFFF && los_close(v->position[2],height+39,los_units_per_metre()*.02f+.02f)) ||
              (grid && los_close(v->position[2],height+32,los_units_per_metre()*.02f+.02f)) ||
              (caption && los_close(v->position[2],height+52,.02f)) ||
              /* Cursor observer marker: white dot and dark rim, lifted like the captions. */
              ((v->colour == 0xFFFAFFFF || v->colour == 0xB3222426) && los_close(v->position[2],height+52,.02f)));
        CHECK(v->u == 13000 && v->v == 0.5f && !v->extrude[0] && !v->extrude[1]);
        CHECK((weapon && (v->colour >> 24) == 255) ||
              (caption && (v->colour >> 24)%17 == 0) || v->colour == 0xB3222426 ||
              v->colour == 0xFFFFFFFF || v->colour == 0xFFFAFFFF || grid || v->colour == 0x30FFFFFF || v->colour == 0x18FFFFFF);
    }
    if (capture_contours) for (u32 i = 0; i < allocated_quads; i++) {
        const los_mesh_vertex *v = &vertices.v[i*4];
        capture_triangle(v,v+3,v+1); capture_triangle(v,v+2,v+3);
    }
    if (allocated_quads < 64) CHECK(vertices.v[allocated_quads*4].colour == 0xCCCCCCCC);
    emitted += allocated_quads;
}

static void *THISCALL ground_snapshot(void *out, void *sp)
{
    CHECK(sp == shooter_spatial); snapshot_calls++;
    if (render_in_snapshot) { emitted = 0; los_render_overlay(batch); rendered_in_snapshot += emitted != 0; }
    memset(out,0,52); memcpy(out,(u8 *)sp+0x30,12);
    *(u32 *)((u8 *)out+0x28) = *(u32 *)((u8 *)sp+0xE4);
    *(float *)((u8 *)out+0x2C) = *(float *)((u8 *)sp+0x7C);
    return out;
}
static void THISCALL ground_table(void *self, u32 *view, void *extra)
{ CHECK(self == table && !extra); view[0] = (u32)optics_array; view[1] = 32; }
static void THISCALL ground_district_table(void *self, u32 *view, void *extra)
{ CHECK(self == district_table && !extra); view[0] = (u32)district_array; view[1] = 32; }
static void __attribute__((cdecl)) ground_district_points(u32 district, void *out, void *other, int flag)
{
    CHECK(district == 42 && !other && !flag);
    u32 *v = out;
    CHECK(!v[0] && !v[1] && !v[2] && !v[3]);
    v[0] = 2; v[2] = (u32)district_points; v[3] = district_count;
}
static void THISCALL ground_district_cleanup(void *out)
{
    const u32 *v = out;
    CHECK(v[0] == 2 && v[2] == (u32)district_points && v[3] == district_count);
    district_cleanups++;
}
static float __attribute__((cdecl)) ground_range(void *sp, void *snap, void *op)
{ CHECK(sp == shooter_spatial && op == optics && snap); return optics_range; }
static u32 THISCALL ground_kind(void *unit) { CHECK(unit == shooter); return shooter_kind; }
static float __attribute__((cdecl)) ground_altitude(void *sp, float alt)
{ CHECK(sp == shooter_spatial && alt == *(float *)(shooter_spatial+0x7C)); return 0.75f; }
static u8 THISCALL ground_terrain(void *self,const float *from,const float *to,float *hit,int flag)
{
    CHECK(self == manager && !flag);
    if (from[2] == 1000000) {
        memcpy(hit,from,12); hit[2] = terrain_z(from[0],from[1]); counter += height_cost; return !missing_terrain;
    }
    (void)to;
    if (!terrain_hit) return 0;
    memcpy(hit,from,12); hit[0] += terrain_distance; return 1;
}
static void THISCALL ground_cells(void *self,void *out,const float *from,const float *to)
{
    CHECK(self == manager && from && to);
    CHECK(*(u32 *)((u8 *)out+0x8C) == (u32)((u8 *)out+4));
    CHECK(!*(u32 *)((u8 *)out+0x84) && !*(u32 *)((u8 *)out+0x90));
    if (use_heap_vectors) {
        *(u32 *)((u8 *)out+0x84) = 1; *(u32 *)((u8 *)out+0x8C) = (u32)heap_cells;
    }
}
static int oracle_hidden(float x, float y)
{
    if (contour_oracle == 1) return x > 17.25f;
    if (contour_oracle == 2) return x*x+y*y > 80*80 && x*x+y*y < 160*160;
    return (x > optics_range*.15f && x < optics_range*.45f && y > -optics_range*.5f && y < optics_range*.5f) ||
        y > optics_range*.4f;
}

static float triangle_area(const los_mesh_vertex *a, const los_mesh_vertex *b, const los_mesh_vertex *c)
{
    return ((b->position[0]-a->position[0])*(c->position[1]-a->position[1])-
            (b->position[1]-a->position[1])*(c->position[0]-a->position[0]))*.5f;
}

static int triangle_contains(const los_mesh_vertex *a, const los_mesh_vertex *b,
                              const los_mesh_vertex *c, float x, float y)
{
    float area = triangle_area(a,b,c);
    if (area > -.000001f && area < .000001f) return 0;
    const los_mesh_vertex *p[3] = {a,b,c};
    for (u32 i = 0; i < 3; i++) {
        const float *v = p[i]->position, *w = p[(i+1)%3]->position;
        float side = (w[0]-v[0])*(y-v[1])-(w[1]-v[1])*(x-v[0]);
        if ((area < 0 && side > .000001f) || (area > 0 && side < -.000001f)) return 0;
    }
    return 1;
}

/* Orthographic diagnostic image from the production mesh submission buffers.
 * It verifies topology, not the game's camera, depth or material/shader output. */
static void capture_triangle(const los_mesh_vertex *a, const los_mesh_vertex *b, const los_mesh_vertex *c)
{
    const los_mesh_vertex *v[3] = {a,b,c};
    int x0 = 511, x1 = 0, y0 = 511, y1 = 0;
    for (u32 i = 0; i < 3; i++) {
        int x = (int)((v[i]->position[0]+280)*512/560);
        int y = (int)((v[i]->position[1]+280)*512/560);
        if (x < x0) x0 = x; if (x+1 > x1) x1 = x+1;
        if (y < y0) y0 = y; if (y+1 > y1) y1 = y+1;
    }
    if (x0 < 0) x0 = 0; if (x1 > 511) x1 = 511;
    if (y0 < 0) y0 = 0; if (y1 > 511) y1 = 511;
    for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
        float wx = (x+.5f)*560/512-280, wy = (y+.5f)*560/512-280;
        if (!triangle_contains(a,b,c,wx,wy)) continue;
        /* Match a rasterizer's shared-edge ownership so adjacent translucent
         * triangles do not blend twice along their common diagonal. */
        int excluded = 0;
        for (u32 i = 0; i < 3; i++) {
            const float *p = v[i]->position, *q = v[(i+1)%3]->position;
            double dx = q[0]-p[0], dy = q[1]-p[1];
            double side = dx*(wy-p[1])-dy*(wx-p[0]);
            if (side > -.0000001 && side < .0000001 && !(dy > 0 || (dy == 0 && dx < 0))) excluded = 1;
        }
        if (excluded) continue;
        u32 previous = contour_pixels[y*512+x], result = 0, alpha = a->colour >> 24;
        for (u32 channel = 0; channel < 24; channel += 8) {
            u32 value = (((a->colour >> channel) & 255)*alpha+((previous >> channel) & 255)*(255-alpha)+127)/255;
            result |= value << channel;
        }
        contour_pixels[y*512+x] = result;
    }
}

static void check_contour_clipping(void)
{
    los_overlay_frame *frame = &g_los_overlay_work;
    memset(&frame->header,0,sizeof frame->header);
    memset(frame->edge_hash,0,sizeof frame->edge_hash);
    frame->header.units_per_metre = .02f;
    const float xy[4][2] = {{0,1},{0,0},{1,1},{1,0}};
    const los_overlay_quad patch = {0,1,2,3};
    const u32 triangles[2][3] = {{0,3,1},{0,2,3}};
    u32 queries = ground_queries;
    /* Every marching-triangle case, including both saddle orientations. Compare
     * actual submitted triangles to an independent barycentric visibility field. */
    for (u32 mask = 0; mask < 16; mask++) {
        for (u32 i = 0; i < 4; i++) {
            frame->points[i] = (los_overlay_point){{xy[i][0],xy[i][1],0},(mask & (1u<<i)) ? 2 : 1};
        }
        u32 quads = 0;
        CHECK(los_contour_draw_patch(batch,frame,&patch,0,&quads));
        float expected_area = 0, area = 0;
        u32 expected_strokes = 0;
        for (u32 t = 0; t < 2; t++) {
            u32 hidden = 0;
            for (u32 i = 0; i < 3; i++) hidden += frame->points[triangles[t][i]].state == 2;
            const float areas[4] = {0,.125f,.375f,.5f}; expected_area += areas[hidden];
            expected_strokes += hidden == 1 || hidden == 2;
        }
        for (u32 q = 0; q < quads; q++) {
            const los_mesh_vertex *v = &g_los_overlay_vertices[q*4];
            float a = triangle_area(v,v+3,v+1), b = triangle_area(v,v+2,v+3);
            CHECK(a <= 0 && b <= 0); area -= a+b;
            for (u32 i = 0; i < 4; i++) CHECK(v[i].colour == 0x30FFFFFF);
        }
        CHECK(los_close(area,expected_area,.00001f));
        for (u32 y = 1; y < 50; y++) for (u32 x = 1; x < 50; x++) {
            float px = x/50.0f, py = y/50.0f, density;
            if (x+y == 50) continue; /* Shared triangle edge has inclusive coverage. */
            float h[4];
            for (u32 i = 0; i < 4; i++) h[i] = frame->points[i].state == 2 ? 1 : 0;
            if (px+py <= 1) density = h[0]*py+h[1]*(1-px-py)+h[3]*px;
            else density = h[0]*(1-px)+h[2]*(px+py-1)+h[3]*(1-py);
            if (los_close(density,.5f,.00001f)) continue;
            u32 covered = 0;
            for (u32 q = 0; q < quads; q++) {
                const los_mesh_vertex *v = &g_los_overlay_vertices[q*4];
                covered += triangle_contains(v,v+3,v+1,px,py) || triangle_contains(v,v+2,v+3,px,py);
            }
            CHECK(covered == (u32)(density > .5f));
        }
        quads = 0;
        CHECK(los_contour_draw_patch(batch,frame,&patch,1,&quads));
        CHECK(quads == expected_strokes);
        for (u32 i = 0; i < quads*4; i++) CHECK(g_los_overlay_vertices[i].colour == 0xFFFFFFFF);
    }
    /* An absent surface suppresses affected triangles, without manufacturing
     * a visibility boundary around the hole. */
    frame->points[0].state = 3;
    u32 quads = 0;
    CHECK(los_contour_draw_patch(batch,frame,&patch,0,&quads) && !quads);
    CHECK(los_contour_draw_patch(batch,frame,&patch,1,&quads) && !quads);
    CHECK(ground_queries == queries); /* Rendering must never query simulation. */
    /* A projected outer guard-band cell must not fold into an extra face. */
    frame->header.cells = 16; frame->header.step = 1; frame->header.radius = 7; /* 16-cell lattice */
    const los_overlay_quad outside = {17,0,18,1};
    frame->points[0].state = frame->points[1].state = 2;
    frame->points[17] = frame->points[18] = frame->points[0];
    CHECK(los_contour_draw_patch(batch,frame,&outside,0,&quads) && !quads);
    /* A coarse rim patch with real corners past the radius is filled out to
     * the arc, not dropped or cut along a chord; grid lines stop at the circle. */
    frame->header.cells = 0; frame->header.radius = 100; frame->header.units_per_metre = 1;
    const float rim[4][2] = {{50,30},{50,-30},{120,30},{120,-30}};
    for (u32 i = 0; i < 4; i++) frame->points[i] = (los_overlay_point){{rim[i][0],rim[i][1],rim[i][0]*.5f},2};
    for (int pass = LOS_DRAW_FILL; pass <= LOS_DRAW_GRID; pass += LOS_DRAW_GRID-LOS_DRAW_FILL) {
        quads = 0;
        CHECK(los_contour_draw_patch(batch,frame,&patch,pass,&quads) && quads);
        float covered = 0;
        for (u32 q = 0; q < quads; q++) {
            const los_mesh_vertex *v = &g_los_overlay_vertices[q*4];
            covered -= triangle_area(v,v+3,v+1)+triangle_area(v,v+2,v+3);
            for (u32 i = 0; i < 4; i++) {
                CHECK(v[i].position[0]*v[i].position[0]+v[i].position[1]*v[i].position[1] <= 100*100*1.0001f);
                /* Arc points lie on the source face's plane. */
                if (pass == LOS_DRAW_FILL) CHECK(los_close(v[i].position[2],v[i].position[0]*.5f+26,.01f));
            }
        }
        /* Square [50,120]x[-30,30] AND the r=100 disk: 2908.7 square units. */
        if (pass == LOS_DRAW_FILL) CHECK(covered > 2900 && covered < 2909);
    }
    /* A visibility boundary through the rim is stroked only inside the disk. */
    frame->points[2].state = frame->points[3].state = 1;
    quads = 0;
    CHECK(los_contour_draw_patch(batch,frame,&patch,LOS_DRAW_STROKE,&quads) && quads == 2);
    for (u32 i = 0; i < quads*4; i++) {
        const float *v = g_los_overlay_vertices[i].position;
        CHECK(v[0]*v[0]+v[1]*v[1] <= 100*100*1.0001f);
    }
    quads = 0;
    /* Stroke colour/width is independent of fill opacity and clipped at radius. */
    frame->header.radius = 1; g_los_overlay_opacity = 1;
    los_overlay_point a = {{1,0,0},2}, b = {{0,1,0},2};
    CHECK(los_contour_stroke(batch,frame,&a,&b,&quads) && quads == 1);
    for (u32 i = 0; i < 4; i++) {
        const los_mesh_vertex *v = &g_los_overlay_vertices[i];
        CHECK(v->colour == 0xFFFFFFFF);
        CHECK(v->position[0]*v->position[0]+v->position[1]*v->position[1] <= 1.000001f);
    }
    g_los_overlay_opacity = 100;
}

static void check_transition_refinement(void)
{
    los_ground_context ground;
    optics_range = 13000; distance_multiplier = 1;
    CHECK(los_ground_prepare(&ground,shooter,0,LOS_MODE_SPOTTING));
    los_unit unit; los_capture_unit(&unit,shooter,ground.snapshot);
    los_overlay_begin(&unit,ground.snapshot,224,16,tick,0,0,1); /* 32-unit lattice step */
    los_overlay_frame *frame = &g_los_overlay_work;
    frame->header.units_per_metre = 1;
    endpoint_oracle = contour_oracle = 1; bumpy_terrain = 1;
    terrain_types[2][0x55] = 1; *(float *)(terrain_types[2]+0xC) = 1;
    u32 a = 8*17+8, b = a+1;
    los_overlay_sample(frame,a,&ground); los_overlay_sample(frame,b,&ground);
    CHECK(frame->points[a].state == 1 && frame->points[b].state == 2);
    CHECK(frame->header.edge_count == 1);
    los_contour_track(frame,a); los_contour_track(frame,b);
    CHECK(frame->header.edge_count == 1); /* Shared-edge deduplication. */
    los_overlay_point coarse, refined, reverse;
    CHECK(los_contour_crossing(frame,a,b,&coarse) && coarse.position[0] == 16);
    u32 probes = 0;
    while (frame->header.edge_next < frame->header.edge_count && probes++ < 8)
        los_contour_sample(frame,&ground);
    CHECK(probes == 5 && frame->header.edge_next == 1);
    CHECK(los_contour_crossing(frame,a,b,&refined) && los_contour_crossing(frame,b,a,&reverse));
    CHECK(los_close(refined.position[0],17.25f,1));
    CHECK(refined.position[0] > coarse.position[0]);
    CHECK(refined.position[0] == reverse.position[0] && refined.position[2] == reverse.position[2]);
    CHECK(los_close(refined.position[2],terrain_z(refined.position[0],refined.position[1]),.01f));
    CHECK(refined.position[2] > coarse.position[2]+99); /* Height was queried. */
    /* A missing transition height invalidates the edge, rather than connecting
     * geometry across a known gap. Restarting clears records from the old sweep. */
    los_overlay_begin(&unit,ground.snapshot,224,16,tick,0,0,1); /* 32-unit lattice step */
    CHECK(!frame->header.edge_count && !frame->header.edge_next);
    los_overlay_sample(frame,a,&ground); los_overlay_sample(frame,b,&ground);
    missing_terrain = 1; los_contour_sample(frame,&ground); missing_terrain = 0;
    CHECK(frame->header.edge_next == 1 && !los_contour_crossing(frame,a,b,&refined));
    bumpy_terrain = contour_oracle = endpoint_oracle = 0;
    los_overlay_clear();
}

static void check_coarse_transitions(void)
{
    los_ground_context ground;
    CHECK(los_ground_prepare(&ground,shooter,0,LOS_MODE_SPOTTING));
    los_unit unit; los_capture_unit(&unit,shooter,ground.snapshot);
    los_overlay_frame *frame = &g_los_overlay_work;
    endpoint_oracle = contour_oracle = 1;
    /* The actual visible boundary is x=17.25. Both stationary previews and
     * moving patches must locate it before finest-grid neighbours exist.
     * Exercise horizontal and mesh-diagonal edges in both visitation orders. */
    for (u32 adaptive = 0; adaptive <= 1; adaptive++)
    for (u32 diagonal = 0; diagonal <= 1; diagonal++)
    for (u32 reverse = 0; reverse <= 1; reverse++) {
        los_overlay_begin(&unit,ground.snapshot,504,128,tick,0,0,1);
        frame->header.adaptive = adaptive; frame->header.units_per_metre = 1;
        u32 step = los_overlay_frame_stride(frame), a = 64*129+64;
        u32 b = a+step-(diagonal ? step*129 : 0);
        los_overlay_sample(frame,reverse ? b : a,&ground);
        los_overlay_sample(frame,reverse ? a : b,&ground);
        CHECK(frame->header.edge_count == 1);
        los_overlay_point before, after;
        CHECK(los_contour_crossing(frame,a,b,&before));
        u32 jobs = 0;
        while (frame->header.edge_next < frame->header.edge_count && jobs++ < 8)
            los_contour_sample(frame,&ground);
        CHECK(frame->header.edge_next == frame->header.edge_count);
        CHECK(los_contour_crossing(frame,a,b,&after));
        CHECK(los_close(after.position[0],17.25f,1));
        CHECK(!los_close(before.position[0],after.position[0],.5f));
        CHECK(frame->points[a+1].state == 0); /* No fine-grid sampling needed. */
    }
    endpoint_oracle = contour_oracle = 0;
    los_overlay_clear();
}

static void check_dense_continuation(void)
{
    los_ground_context ground;
    CHECK(los_ground_prepare(&ground,shooter,0,LOS_MODE_SPOTTING));
    los_unit unit; los_capture_unit(&unit,shooter,ground.snapshot);
    los_detection_profile detection = {LOS_MODE_SPOTTING,2,{128,224}};
    los_overlay_begin(&unit,ground.snapshot,224,128,tick,0,&detection,1);
    los_overlay_frame *frame = &g_los_overlay_work;
    frame->header.adaptive = 1;
    u32 count = los_overlay_point_count(frame), segments = los_overlay_ring_segments(frame);
    for (u32 i = 0; i < los_overlay_decoration_points(frame); i++) los_overlay_sample(frame,count+i,&ground);
    static los_overlay_point saved[LOS_OVERLAY_MAX_RINGS*LOS_OVERLAY_RING*2];
    /* Known missing terrain must survive promotion, including the second ring. */
    frame->ring[7].state = frame->ring[segments*2+11].state = 3;
    memcpy(saved,frame->ring,sizeof saved);
    los_overlay_point point = {{1,2,3},2};
    frame->points[123] = point;
    frame->header.edge_count = 1; frame->header.edge_next = 0;
    frame->edges[0] = (los_contour_edge){1,2,.25f,456};
    u32 started = frame->header.started_tick, queries = ground_queries;
    long long time = counter;
    los_overlay_refine_dense(frame);
    CHECK(!frame->header.adaptive && frame->header.incremental && !frame->header.next);
    CHECK(frame->header.started_tick == started && frame->header.edge_count == 1 && !frame->header.edge_next);
    CHECK(frame->edges[0].fraction == .25f && frame->edges[0].height == 456);
    CHECK(frame->points[123].state == 2 && frame->points[123].position[2] == 3);
    for (u32 ring = 0; ring < detection.count; ring++) for (u32 angle = 0; angle < LOS_OVERLAY_RING; angle++)
    for (u32 side = 0; side < 2; side++) {
        const los_overlay_point *out = &frame->ring[(ring*LOS_OVERLAY_RING+angle)*2+side];
        if (angle%6) CHECK(!out->state);
        else {
            const los_overlay_point *old = &saved[(ring*segments+angle/6)*2+side];
            CHECK(out->state == old->state);
            for (u32 axis = 0; axis < 3; axis++) CHECK(out->position[axis] == old->position[axis]);
        }
    }
    CHECK(counter == time && ground_queries == queries);
    los_overlay_clear();
}

static void check_moving_ring_outline(void)
{
    los_ground_context ground;
    CHECK(los_ground_prepare(&ground,shooter,0,LOS_MODE_SPOTTING));
    los_unit unit; los_capture_unit(&unit,shooter,ground.snapshot);
    los_detection_profile detection = {LOS_MODE_SPOTTING,1,{224}};
    los_overlay_begin(&unit,ground.snapshot,224,128,tick,0,&detection,1);
    los_overlay_frame *frame = &g_los_overlay_work;
    frame->header.adaptive = 1;
    u32 count = los_overlay_point_count(frame);
    for (u32 i = 0; i < los_overlay_ring_points(frame); i++) los_overlay_sample(frame,count+i,&ground);
    los_overlay_cache_mesh(frame);
    CHECK(g_los_overlay_quad_count == 60);
    u32 queries = ground_queries, quads = 0;
    long long time = counter;
    const los_overlay_quad *q = &g_los_overlay_quads[0];
    CHECK(los_overlay_draw_ring(batch,frame,q,0xFFFFFFFF,&quads) && quads == 6);
    float radii[2];
    for (u32 side = 0; side < 2; side++) {
        float x = frame->ring[side].position[0]-frame->header.origin[0];
        float y = frame->ring[side].position[1]-frame->header.origin[1];
        radii[side] = x*x+y*y;
    }
    for (u32 i = 0; i < quads*4; i++) {
        const los_mesh_vertex *v = &g_los_overlay_vertices[i];
        float x = v->position[0]-frame->header.origin[0], y = v->position[1]-frame->header.origin[1];
        CHECK(los_close(x*x+y*y,radii[i%2],.02f));
        CHECK(los_finite(v->position[2]));
        if (i >= 4 && i%4 < 2) for (u32 axis = 0; axis < 3; axis++)
            CHECK(v->position[axis] == g_los_overlay_vertices[i-2].position[axis]);
    }
    CHECK(ground_queries == queries && counter == time); /* No render-side terrain queries. */
    frame->ring[1].state = 3;
    los_overlay_cache_mesh(frame);
    CHECK(g_los_overlay_quad_count == 58); /* Never bridge a missing endpoint. */
    los_overlay_clear();
}

static void check_world_lattice_and_grid(void)
{
    los_ground_context ground;
    CHECK(los_ground_prepare(&ground,shooter,0,LOS_MODE_SPOTTING));
    los_unit unit; los_capture_unit(&unit,shooter,ground.snapshot);
    los_overlay_frame *frame = &g_los_overlay_work;
    float origin[13], first[2], second[2], step = 0;
    memcpy(origin,ground.snapshot,sizeof origin);
    /* Two sweeps from positions 7.3 cells apart sample the same world points. */
    for (u32 sweep = 0; sweep < 2; sweep++) {
        if (sweep) origin[0] += step*7.3f, origin[1] -= step*2.6f;
        los_overlay_begin(&unit,origin,3000,64,tick,0,0,1);
        step = frame->header.step;
        CHECK(los_close(step,6000.0f/62,.001f));
        float *out = sweep ? second : first;
        los_overlay_lattice(frame,10,20,&out[0],&out[1]);
        out[0] += origin[0]; out[1] += origin[1];
        /* The disk, including a full guard cell, stays inside the lattice. */
        float corner[2];
        los_overlay_lattice(frame,0,0,&corner[0],&corner[1]);
        CHECK(corner[0] <= -3000-step*.5f && corner[1] <= -3000-step*.5f);
        los_overlay_lattice(frame,64,64,&corner[0],&corner[1]);
        CHECK(corner[0] >= 3000+step*.5f && corner[1] >= 3000+step*.5f);
    }
    for (u32 i = 0; i < 2; i++) {
        float cells = (second[i]-first[i])/step, rounded = (float)(int)(cells+(cells >= 0 ? .5f : -.5f));
        CHECK(los_close(cells,rounded,.01f) && rounded != 0);
    }
    /* Grid strips cross a hidden quad on world multiples of the spacing. */
    memset(&frame->header,0,sizeof frame->header);
    frame->header.units_per_metre = 1; frame->header.radius = 1000000;
    const float xy[4][2] = {{150,450},{150,150},{450,450},{450,150}};
    for (u32 i = 0; i < 4; i++) frame->points[i] = (los_overlay_point){{xy[i][0],xy[i][1],0},2};
    const los_overlay_quad patch = {0,1,2,3};
    u32 quads = 0;
    CHECK(los_contour_draw_patch(batch,frame,&patch,LOS_DRAW_STROKE,&quads) && !quads);
    CHECK(los_contour_draw_patch(batch,frame,&patch,LOS_DRAW_GRID,&quads));
    /* Lines 200..400 on each axis, each split once by the mesh diagonal. */
    CHECK(quads == 3*2*2);
    for (u32 q = 0; q < quads; q++) {
        const los_mesh_vertex *v = &g_los_overlay_vertices[q*4];
        CHECK(v->colour == 0xA0FFFFFF && los_close(v->position[2],32,.01f));
        float x = (v[0].position[0]+v[1].position[0])*.5f, y = (v[0].position[1]+v[1].position[1])*.5f;
        int vertical = los_close(v[0].position[0],v[2].position[0],.01f);
        float line = vertical ? x : y;
        CHECK(los_close(line,200,.01f) || los_close(line,300,.01f) || los_close(line,400,.01f));
    }
    quads = 0; g_los_overlay_grid_metres = 0;
    CHECK(los_contour_draw_patch(batch,frame,&patch,LOS_DRAW_GRID,&quads) && !quads);
    g_los_overlay_grid_metres = 100;
}

static void check_transition_capacity(void)
{
    los_overlay_frame *frame = &g_los_overlay_work;
    memset(&frame->header,0,sizeof frame->header);
    memset(frame->edge_hash,0,sizeof frame->edge_hash);
    frame->header.cells = 512;
    for (u32 y = 0; y <= 512; y++) for (u32 x = 0; x <= 512; x++)
        frame->points[y*513+x] = (los_overlay_point){{(float)x,(float)y,0},(x+y)%2 ? 1 : 2};
    for (u32 i = 0; i < LOS_OVERLAY_MAX_POINTS; i++) los_contour_track(frame,i);
    CHECK(frame->header.edge_count == LOS_CONTOUR_MAX_EDGES && frame->header.edge_overflow);
    u32 records = 0;
    for (u32 i = 0; i < LOS_CONTOUR_HASH_SIZE; i++) {
        CHECK(frame->edge_hash[i] <= LOS_CONTOUR_MAX_EDGES);
        records += frame->edge_hash[i] != 0;
    }
    CHECK(records == LOS_CONTOUR_MAX_EDGES);
    /* Saturation still renders all sampled topology with midpoint crossings. */
    u32 a = LOS_OVERLAY_MAX_POINTS-2, b = a+1;
    CHECK(!frame->edge_hash[los_contour_slot(frame,a,b)]);
    los_overlay_point point;
    CHECK(los_contour_crossing(frame,a,b,&point) && point.position[0] == 511.5f);
}

static void check_terrain_reuse_and_profile(void)
{
    los_ground_context ground;
    CHECK(los_ground_prepare(&ground,shooter,0,LOS_MODE_SPOTTING));
    los_unit unit; los_capture_unit(&unit,shooter,ground.snapshot);
    los_detection_profile detection = {LOS_MODE_SPOTTING,2,{128,128}};
    los_overlay_begin(&unit,ground.snapshot,256,16,tick,0,&detection,1);
    los_overlay_frame *frame = &g_los_overlay_work;
    u32 count = los_overlay_point_count(frame), segments = los_overlay_ring_segments(frame);
    u32 calls = ground_queries;
    long long before = counter;
    for (u32 i = 0; i < segments*4; i++) los_overlay_sample(frame,count+i,&ground);
    CHECK(counter-before == segments*2*height_cost); /* Coincident rings query once. */
    CHECK(calls == ground_queries); /* Decorations need heights, never LOS. */
    for (u32 i = 0; i < segments*2; i++) {
        CHECK(frame->ring[i].state == frame->ring[i+segments*2].state);
        for (u32 axis = 0; axis < 3; axis++)
            CHECK(frame->ring[i].position[axis] == frame->ring[i+segments*2].position[axis]);
    }
    /* Invalid terrain is also reusable, and cannot leak between sweeps. */
    los_overlay_begin(&unit,ground.snapshot,256,16,tick,0,&detection,1);
    missing_terrain = 1; los_overlay_sample(frame,count,&ground);
    before = counter; los_overlay_sample(frame,count+segments*2,&ground);
    CHECK(frame->ring[segments*2].state == 3 && before == counter); missing_terrain = 0;
    los_overlay_begin(&unit,ground.snapshot,256,16,tick,0,&detection,1);
    los_overlay_sample(frame,count+segments*2,&ground);
    CHECK(frame->ring[segments*2].state == 1);
    /* Guard-band endpoints keep their real XY and terrain height past the
     * radius (the renderer clips at the circle), with the rim's visibility. */
    for (u32 i = 0; i < count; i++) los_overlay_sample(frame,i,&ground);
    const los_overlay_point *edge = &frame->points[9*17+16];
    float step = frame->header.step, guard = 256+step*1.414214f;
    float squared = edge->position[0]*edge->position[0]+edge->position[1]*edge->position[1];
    CHECK(edge->state == 1 && squared > 256*256 && squared <= guard*guard);
    CHECK(los_close(edge->position[2],terrain_z(edge->position[0],edge->position[1]),.01f));
    for (u32 i = 0; i < count; i++) {
        const los_overlay_point *p = &frame->points[i];
        float level = (float)los_overlay_point_level(frame,i%17,i/17), reach = 256+step*level*1.414214f;
        squared = p->position[0]*p->position[0]+p->position[1]*p->position[1];
        if (los_overlay_surface(p)) CHECK(squared <= reach*reach+.1f);
        else CHECK(p->state == 4);
    }
    /* Instrumentation records measured engine work only when explicitly on. */
    before = counter;
    long long start = los_profile_begin(); los_profile_end(start,0,0);
    CHECK(before == counter);
    g_los_profile = 1;
    memset(&g_los_profile_query,0,sizeof g_los_profile_query);
    los_overlay_point point = {{100,0,0},0}; los_overlay_classify(&point,&ground);
    CHECK(g_los_profile_query.terrain_calls == 1 && g_los_profile_query.terrain_us == height_cost);
    CHECK(g_los_profile_query.visibility_calls == 1 && g_los_profile_query.visibility_us == 10);
    /* Exercise maximum-width log formatting under sanitizers. */
    los_profile_stats largest; memset(&largest,0xFF,sizeof largest);
    u32 last = tick-1000;
    los_profile_report("query-complete",&largest,0xFFFFFFFFu,&last);
    CHECK(last == tick);
    g_los_profile = 0;
}

static void check_contour_islands(void)
{
    los_ground_context ground;
    CHECK(los_ground_prepare(&ground,shooter,0,LOS_MODE_SPOTTING));
    los_unit unit; los_capture_unit(&unit,shooter,ground.snapshot);
    los_detection_profile detection = {LOS_MODE_SPOTTING,0,{0}};
    los_overlay_begin(&unit,ground.snapshot,256,64,tick,0,&detection,1);
    los_overlay_frame *frame = &g_los_overlay_work;
    frame->header.units_per_metre = 1;
    endpoint_oracle = 1; contour_oracle = 2;
    u32 count = los_overlay_point_count(frame);
    for (u32 i = 0; i < count; i++) los_overlay_sample(frame,i,&ground);
    CHECK(frame->header.edge_count && !frame->header.edge_overflow);
    u32 slots = 0;
    while (frame->header.edge_next < frame->header.edge_count && slots++ < LOS_CONTOUR_MAX_EDGES*8)
        los_contour_sample(frame,&ground);
    CHECK(frame->header.edge_next == frame->header.edge_count);
    frame->header.next = count; frame->header.complete = frame->header.sampled = 1;
    hold_mode(1); g_los_authorized_id = unit.id;
    los_overlay_publish(tick,1);
    for (u32 i = 0; i < 512*512; i++) contour_pixels[i] = 0x20372B;
    u32 queries = ground_queries;
    capture_contours = 1; los_render_overlay(batch); capture_contours = 0;
    CHECK(queries == ground_queries);
    u32 hidden = 0, white = 0, grid = 0;
    for (u32 y = 0; y < 512; y++) for (u32 x = 0; x < 512; x++) {
        float wx = (x+.5f)*560/512-280, wy = (y+.5f)*560/512-280;
        float squared = wx*wx+wy*wy;
        u32 colour = contour_pixels[y*512+x];
        /* Hidden ground is washed lighter than the background; grid lines lighter still. */
        hidden += (colour >> 16) > 0x40 && colour != 0xFFFFFF;
        grid += (colour >> 16) > 0xA0 && colour != 0xFFFFFF;
        white += colour == 0xFFFFFF;
        if (squared < 77*77 || squared > 163*163) CHECK(colour == 0x20372B);
        if (squared > 83*83 && squared < 157*157) CHECK((colour >> 16) > 0x40);
    }
    CHECK(hidden > 40000 && white > 4000 && grid > 1000 && grid < hidden/4);
    /* The renderer hides an existing mesh immediately, before another query. */
    los_toggle_mesh(); emitted = 0; los_render_overlay(batch); CHECK(!emitted);
    los_toggle_mesh(); emitted = 0; los_render_overlay(batch); CHECK(emitted > 0);
    /* Centre is visible, a nearer ring hidden, then farther ground visible
     * again. A single blocker distance cannot represent this topology. */
    FILE *file = fopen("build/los-contours.ppm","wb");
    CHECK(file != 0);
    if (file) {
        fputs("P6\n512 512\n255\n",file);
        for (int y = 511; y >= 0; y--) {
            u8 row[512*3];
            for (u32 x = 0; x < 512; x++) {
                u32 colour = contour_pixels[y*512+x];
                row[x*3] = colour >> 16; row[x*3+1] = colour >> 8; row[x*3+2] = colour;
            }
            CHECK(fwrite(row,1,sizeof row,file) == sizeof row);
        }
        CHECK(!fclose(file));
    }
    endpoint_oracle = contour_oracle = 0;
}
static void __attribute__((cdecl)) ground_walk(void *scratch,const float *from,const float *to,void *runs,
    int relief,int ground,int zero,int flags,void *extra,void *cells)
{
    CHECK(relief == (shooter_kind == 4 || relief_enabled) && ground == 1 && !zero && flags == 2 && !extra && cells);
    CHECK(from && to); ground_queries++; counter += 10;
    const u32 offsets[4] = {0,0x90,0xE0,0x170}, caps[4] = {0x80,0x40,0x80,0x180};
    for (u32 i = 0; i < 4; i++) {
        u8 *v = (u8 *)scratch+offsets[i];
        CHECK(!*(u32 *)(v+caps[i]) && *(u32 *)(v+caps[i]+8) == (u32)v && !*(u32 *)(v+caps[i]+12));
        if (use_heap_vectors) { *(u32 *)(v+caps[i]) = 1; *(u32 *)(v+caps[i]+8) = (u32)heap_scratch[i]; }
    }
    u8 *v = runs;
    CHECK(!*(u32 *)(v+0x80) && *(u32 *)(v+0x88) == (u32)v && !*(u32 *)(v+0x8C));
    if (use_heap_vectors) { *(u32 *)(v+0x80) = 1; *(u32 *)(v+0x88) = (u32)heap_runs; }
    u32 *data = (u32 *)*(u32 *)(v+0x88);
    u32 count = run_count;
    if (district_obstacles) {
        /* A centre/courtyard ray encounters its own wall after open ground;
         * the perimeter ray starts in that wall. A separate house remains. */
        count = district_obstacles == 2 ? 5 : 3;
        ((float *)data)[0] = 30; data[1] = from[0] == 0 ? 0 : 1;
        ((float *)data)[2] = 40; data[3] = from[0] == 0 ? 1 : 0;
        ((float *)data)[4] = 50; data[5] = 0;
        if (district_obstacles == 3) {
            data[1] = from[0] == district_clear_eye_x ? 1 : 0;
            data[3] = from[0] == district_clear_eye_x ? 0 : 1;
        }
        if (district_obstacles == 4) {
            /* Forest, with no hard blocker; only the farther eye sees through. */
            count = from[0] == district_clear_eye_x ? 0 : 1;
            ((float *)data)[0] = 2000; data[1] = 2;
        }
        if (count == 5) {
            ((float *)data)[6] = 60; data[7] = 1;
            ((float *)data)[8] = 70; data[9] = 0;
        }
    } else if (endpoint_oracle) {
        count = oracle_hidden(to[0],to[1]) ? 1 : 0;
        if (count) { ((float *)data)[0] = optics_range; data[1] = 2; }
    } else for (u32 i = 0; i < count; i++) {
        ((float *)data)[i*2] = run_lengths[i]; data[i*2+1] = run_types[i];
    }
    *(u32 *)(v+0x8C) = count;
}
static u8 *THISCALL ground_type(void *self,u32 type)
{ CHECK(self == manager && type < 3); return terrain_types[type]; }
static u8 THISCALL ground_blocks(void *type,u32 kind)
{ CHECK(kind == shooter_kind); return ((u8 *)type)[0x55]; }
static float THISCALL ground_forest(void *type,u32 kind,u32 target_kind,float altitude)
{
    CHECK(kind == shooter_kind && target_kind == 0);
    CHECK(altitude == (kind == 4 ? 0.75f : 0));
    return *(float *)((u8 *)type+0xC);
}
static u8 THISCALL ground_map_add(void *out,const u32 *type,u32 **pair)
{
    u32 *map = out, *data = (u32 *)map[1], count = map[0];
    CHECK(data == map+2 && count < 3);
    for (u32 i = 0; i < count; i++) if (data[i*2] == *type) { *pair = data+i*2; return 0; }
    *pair = data+count*2; map[0]++; return 1;
}
static void THISCALL ground_map_cleanup(void *map) { CHECK(map); map_cleanups++; }
static void __attribute__((cdecl)) ground_free(u32 flags,void *p)
{ CHECK(!flags && (p == heap_runs || p == heap_scratch[0] || p == heap_scratch[1] || p == heap_scratch[2] || p == heap_scratch[3])); frees++; }
static void *__attribute__((cdecl)) ground_allocator(void) { return manager; }
static void THISCALL ground_allocator_free(void *self,void *p)
{ CHECK(self == manager && p == heap_cells); allocator_frees++; }

static void check_garrison(void)
{
    *(u32 *)(module_descriptor+0x1A4) = 1;
    module_tables[1] = (u32)district_table; district_table[0] = (u32)district_vtable;
    district_vtable[0x3C/4] = (u32)ground_district_table;
    district_array[7] = (u32)district_link;
    *(u32 *)(district_link+4) = (u32)district_descriptor;
    *(float *)(district_descriptor+0x20) = 520;
    *(u32 *)(district_link+0x10) = 42;
    g_los_district_points = ground_district_points;
    g_los_district_points_cleanup = ground_district_cleanup;
    los_ground_context context;
    float endpoint[3] = {1000,0,0}, offset[3] = {0,0,520};
    u8 blocked;
    CHECK(los_ground_prepare(&context,shooter,0,LOS_MODE_SPOTTING));
    CHECK(context.garrison.district == 42 && context.garrison.count == 2 && district_cleanups == 1);
    CHECK(context.garrison.eye[1][2] == 520);
    CHECK(los_ground_eye(&context,endpoint,offset) == context.garrison.eye[1]);
    endpoint[0] = -1000;
    CHECK(los_ground_eye(&context,endpoint,offset) == context.garrison.eye[0]);
    endpoint[0] = 1000;
    terrain_types[1][0x56] = 1; district_obstacles = 1;
    CHECK(los_ground_test_from(&context,context.garrison.eye[1],endpoint,offset,&blocked) == 13000 && !blocked);
    district_obstacles = 2;
    CHECK(los_ground_test_from(&context,context.garrison.eye[1],endpoint,offset,&blocked) == 120 && blocked);
    district_obstacles = 0; terrain_hit = 1;
    CHECK(los_ground_test_from(&context,context.garrison.eye[1],endpoint,offset,&blocked) == 100 && blocked);
    terrain_hit = 0;
    /* Range comparison must also start at the firing position. */
    district_obstacles = 0; context.range = 950;
    los_overlay_point point = {{1000,0,0},0};
    float z = terrain_z(1000,0);
    context.eye[2] = z+520;
    context.garrison.eye[1][2] = z+520;
    los_overlay_classify(&point,&context); CHECK(point.state == 1);
    context.garrison.count = 0;
    los_overlay_classify(&point,&context); CHECK(point.state == 2);
    CHECK(los_ground_prepare(&context,shooter,0,LOS_MODE_EXPOSURE) && context.garrison.count == 2);
    /* The squad need not occupy the position with the clear view. Both eyes
     * are tested against the same target, including its actual terrain height. */
    context.range = 13000;
    context.garrison.eye[0][2] = context.garrison.eye[1][2] = z+520;
    district_obstacles = 3; district_clear_eye_x = -100;
    u32 queries = ground_queries;
    los_overlay_classify(&point,&context);
    CHECK(point.state == 1 && ground_queries == queries+2);
    endpoint[0] = -1000; endpoint[2] = terrain_z(-1000,0); district_clear_eye_x = 100;
    queries = ground_queries;
    CHECK(los_ground_classify(&context,endpoint,offset) == 1 && ground_queries == queries+2);
    endpoint[0] = 1000; endpoint[2] = 0;
    /* A clear nearest origin stops early; all origins hidden must finish. */
    queries = ground_queries;
    los_overlay_classify(&point,&context);
    CHECK(point.state == 1 && ground_queries == queries+1);
    district_obstacles = 2;
    queries = ground_queries;
    los_overlay_classify(&point,&context);
    CHECK(point.state == 2 && ground_queries == queries+2);
    /* Forest exhaustion also needs the other origins, independently of the
     * hard-blocked flag. Range belongs to each eye, not the squad centre. */
    district_obstacles = 4; district_clear_eye_x = -100;
    terrain_types[2][0x55] = 1; *(float *)(terrain_types[2]+0xC) = 2;
    context.range = 3000;
    queries = ground_queries;
    los_overlay_classify(&point,&context);
    CHECK(point.state == 1 && ground_queries == queries+2);
    /* Every accepted origin is checked when all are blocked, with no ray cap
     * that could silently turn unfinished checks into a hidden sample. */
    district_obstacles = 2; context.garrison.count = LOS_GARRISON_MAX_POINTS;
    for (u32 i = 2; i < context.garrison.count; i++)
        memcpy(context.garrison.eye[i],context.garrison.eye[0],12);
    queries = ground_queries;
    los_overlay_classify(&point,&context);
    CHECK(point.state == 2 && ground_queries == queries+LOS_GARRISON_MAX_POINTS);
    context.garrison.count = 2;
    district_obstacles = 0; terrain_types[2][0x55] = 0; *(float *)(terrain_types[2]+0xC) = 0;
    los_garrison frozen = context.garrison;
    CHECK(los_garrison_equal(&frozen,&context.garrison));
    context.garrison.eye[0][0]++;
    CHECK(!los_garrison_equal(&frozen,&context.garrison));
    district_count = 0;
    CHECK(!los_ground_prepare(&context,shooter,0,LOS_MODE_SPOTTING));
    district_count = LOS_GARRISON_MAX_POINTS+1;
    CHECK(!los_ground_prepare(&context,shooter,0,LOS_MODE_SPOTTING));
    district_count = 2;
    district_points[0][0] = __builtin_nanf("");
    CHECK(!los_ground_prepare(&context,shooter,0,LOS_MODE_SPOTTING));
    district_points[0][0] = -100;
    u32 cleanups = district_cleanups;
    *(u32 *)(district_link+0x10) = 0xFFFFFFFFu;
    CHECK(los_ground_prepare(&context,shooter,0,LOS_MODE_SPOTTING) && !context.garrison.count);
    CHECK(context.garrison.district == 0xFFFFFFFFu && district_cleanups == cleanups);
    district_obstacles = 1;
    CHECK(los_ground_test_from(&context,context.eye,endpoint,offset,&blocked) == 30 && blocked);
    district_obstacles = 0; terrain_types[1][0x56] = 0;
    district_array[7] = 0;
    CHECK(los_ground_prepare(&context,shooter,0,LOS_MODE_SPOTTING) && !context.garrison.count);
    *(u32 *)(module_descriptor+0x1A4) = 4096;
}

static void * __attribute__((cdecl)) task_allocate(u32 size)
{ CHECK(size == 0x48 && tasks_allocated < 4); return tasks[tasks_allocated++]; }
static void *THISCALL task_construct(void *task) { memset(task,0,0x48); return task; }
static u32 task_index(void *task)
{
    for (u32 i = 0; i < tasks_allocated; i++) if (task == tasks[i]) return i;
    CHECK(0); return 0;
}
static void THISCALL task_register(void *task,void *self,int enabled)
{
    CHECK(self == task_manager && enabled == 1 && *(u32 *)task == (u32)g_los_task_vtable);
    tasks_pending[task_index(task)] = 1; tasks_registered++;
}
static void THISCALL task_reschedule(void *task,u32 delay)
{ CHECK(delay == 1); tasks_pending[task_index(task)] = 1; tasks_rescheduled++; }
/* Engine tasks leave the queue when dispatched; callbacks must requeue themselves. */
static void dispatch_task(void *task)
{
    u32 i = task_index(task);
    if (!tasks_pending[i]) return;
    tasks_pending[i] = 0; task_callbacks++;
    los_overlay_task_render(task);
}
static void *THISCALL task_destroy(void *task,u32 flags)
{ CHECK(task && flags == 1); tasks_pending[task_index(task)] = 0; tasks_removed++; return task; }
static void THISCALL proxy_update(void *p) { CHECK(p == proxy); proxy_updates++; }
static void *THISCALL proxy_destroy(void *p,u32 flags)
{ CHECK(p == proxy && flags == 5 && tasks_removed == tasks_registered); proxy_destroys++; return p; }
static void THISCALL normal_cursor(void *c,u32 event,void *order,void *position,int flag)
{ CHECK(c == cursor && event == 4 && order == (void *)0xAB && position == 0 && flag == 1); forward_calls++; }
static void update_cursor(void)
{ tick += 16; hk_cursor_feedback(cursor,4,(void *)0xAB,0,1); }

static u32 cursor_inputs, hover_count;
static u8 under_mouse[0x34];
static u32 THISCALL normal_cursor_input(void *c, const float *position, void *units,
                                        void *targets, int flag, int feedback)
{
    CHECK(c == cursor && units == selection && targets == (void *)0xCD && flag == 1 && feedback == 2);
    cursor_inputs++;
    if (cursor[0x70]) {
        float invalid[3] = {__builtin_inff(),__builtin_inff(),__builtin_inff()};
        memcpy(cursor+0x0C,position ? position : invalid,12);
        *(u32 *)(cursor+0x78) = (u32)under_mouse;
        *(u32 *)(under_mouse+0x30) = hover_count;
        /* Native BE00B9..BE00D4 bypasses the selected feedback when empty. */
        if (*(u32 *)(selection+0x30)) hk_cursor_feedback(cursor,4,(void *)0xAB,0,1);
    }
    return 0x12345678u;
}
static void input_cursor(const float *position)
{ CHECK(hk_cursor_input(cursor,position,selection,(void *)0xCD,1,2) == 0x12345678u); }

static void check_whole_level_refinement(void)
{
    los_overlay_frame *frame = &g_los_overlay_work;
    frame->header.detection.count = 5;
    frame->header.active = 1; frame->header.cells = 128; frame->header.adaptive = 0;
    memset(frame->ring,0,sizeof frame->ring);
    for (u32 y = 0; y <= 128; y++) for (u32 x = 0; x <= 128; x++) {
        los_overlay_point *p = &frame->points[y*129+x];
        p->position[0] = x; p->position[1] = y; p->position[2] = 0;
        p->state = (x+y)%2 ? 1 : 2;
    }
    /* Ready fine points alone must not make individual patches change level. */
    frame->header.next = los_overlay_decoration_points(frame)+33*33; los_overlay_cache_mesh(frame);
    CHECK(g_los_overlay_quad_count == 32*32);
    frame->header.next = los_overlay_decoration_points(frame)+65*65; los_overlay_cache_mesh(frame);
    CHECK(g_los_overlay_quad_count == 64*64);
    frame->header.next = los_overlay_decoration_points(frame)+129*129; los_overlay_cache_mesh(frame);
    CHECK(g_los_overlay_quad_count == 128*128);
    /* Adaptive sweeps may refine a ready boundary patch without a whole level. */
    frame->header.next = los_overlay_decoration_points(frame)+33*33; frame->header.adaptive = 1;
    los_overlay_cache_mesh(frame); CHECK(g_los_overlay_quad_count == 128*128);
    frame->header.adaptive = 0;
    /* Its stationary continuation keeps the same ready children, even before
     * dense enumeration has revisited the rest of their lattice level. */
    frame->header.incremental = 1;
    los_overlay_cache_mesh(frame); CHECK(g_los_overlay_quad_count == 128*128);
    frame->header.incremental = 0;
}

static void check_stationary_refresh(void)
{
    u32 sequence = g_los_overlay_published.header.sequence;
    u32 next = g_los_overlay_published.header.next;
    /* Advance through live callbacks, so this is a timed refresh, not a gap. */
    for (u32 i = 0; i < 140 && g_los_overlay_work.header.complete; i++) update_cursor();
    CHECK(g_los_retain_detail && !g_los_overlay_work.header.complete);
    /* A refresh taking longer than the render timeout must retain the mesh. */
    height_cost = 400; g_los_overlay_budget = 1000;
    for (u32 i = 0; i < 160; i++) {
        update_cursor();
        CHECK(g_los_overlay_published.header.complete);
        CHECK(g_los_overlay_published.header.next == next);
        CHECK(g_los_overlay_published.header.sequence == sequence);
        CHECK(tick-g_los_overlay_published.header.tick < 100);
    }
    emitted = 0; los_render_overlay(batch); CHECK(emitted >= LOS_OVERLAY_RING);
    height_cost = 4; g_los_overlay_budget = 3000;
    for (u32 i = 0; i < 700 && !g_los_overlay_work.header.complete; i++) {
        update_cursor(); CHECK(g_los_overlay_published.header.complete);
    }
    CHECK(g_los_overlay_work.header.complete && g_los_overlay_published.header.complete);
    CHECK(g_los_overlay_published.header.sequence != sequence);
}

static u32 hidden_points(const los_overlay_frame *frame)
{
    u32 hidden = 0, count = los_overlay_point_count(frame);
    for (u32 i = 0; i < count; i++) hidden += frame->points[i].state == 2;
    return hidden;
}

/* Smoke lands beside a unit that holds still (the smoke module adds it to the
 * obstacle grid the sight walk reads). A full stationary re-sweep would keep the
 * old mesh up until it finished; the watch must show the change within a few
 * callbacks, and must not churn while nothing changes. */
static void check_obstacle_watch(void)
{
    const los_overlay_frame *published = &g_los_overlay_published;
    for (u32 i = 0; i < 700 && !g_los_overlay_work.header.complete; i++) update_cursor();
    CHECK(published->header.complete && !published->header.adaptive);
    u32 clear_hidden = hidden_points(published);
    for (u32 i = 0; i < 300; i++) { update_cursor(); CHECK(!g_los_overlay_work.header.adaptive); }
    run_count = 3; run_lengths[0] = 30; run_lengths[1] = 40; run_lengths[2] = 50;
    run_types[0] = 0; run_types[1] = 1; run_types[2] = 0; terrain_types[1][0x56] = 1;
    u32 seen = 0;
    for (u32 i = 0; i < 40 && !seen; i++) {
        update_cursor();
        if (published->header.adaptive && hidden_points(published) > clear_hidden) seen = i+1;
    }
    CHECK(seen);
    /* It then refines back to the full stationary grid with the smoke in it. */
    for (u32 i = 0; i < 1400 && (published->header.adaptive || !published->header.complete); i++) update_cursor();
    CHECK(published->header.complete && !published->header.adaptive && hidden_points(published) > clear_hidden);
    /* The smoke clears. */
    run_count = 0; terrain_types[1][0x56] = 0; seen = 0;
    for (u32 i = 0; i < 40 && !seen; i++) {
        update_cursor();
        if (published->header.adaptive && hidden_points(published) == 0) seen = 1;
    }
    CHECK(seen);
    for (u32 i = 0; i < 1400 && (published->header.adaptive || !published->header.complete); i++) update_cursor();
    CHECK(published->header.complete && hidden_points(published) == clear_hidden);
    /* Smoke, then a change while the dense sweep that followed it is still filling. */
    run_count = 3; terrain_types[1][0x56] = 1;
    for (u32 i = 0; i < 40 && !published->header.adaptive; i++) update_cursor();
    for (u32 i = 0; i < 200 && (published->header.adaptive || published->header.complete); i++) update_cursor();
    CHECK(!published->header.adaptive && !published->header.complete && hidden_points(published) > clear_hidden);
    run_count = 0; terrain_types[1][0x56] = 0; seen = 0;
    for (u32 i = 0; i < 40 && !seen; i++) {
        update_cursor();
        if (published->header.adaptive && published->header.complete && hidden_points(published) == 0) seen = 1;
    }
    CHECK(seen);
    for (u32 i = 0; i < 1400 && (published->header.adaptive || !published->header.complete); i++) update_cursor();
    CHECK(published->header.complete && hidden_points(published) == clear_hidden);
}

/* The renderer runs on another thread: what it may draw must not lapse while a callback is still deciding. And a
 * moving sweep whose publication met a busy exchange is shown by the next callback, not thrown away. */
static void check_render_races(void)
{
    const los_overlay_frame *published = &g_los_overlay_published;
    hold_mode(1);
    for (u32 i = 0; i < 1400 && !(published->header.active && published->header.complete && published->header.mesh); i++) update_cursor();
    render_in_snapshot = 1; rendered_in_snapshot = 0;
    for (u32 i = 0; i < 5; i++) update_cursor();
    render_in_snapshot = 0;
    CHECK(rendered_in_snapshot >= 5);
    g_los_motion_tick = tick;
    u32 missed = 0;
    for (u32 i = 0; i < 200 && !missed; i++) {
        g_los_motion_tick = tick;
        g_los_overlay_exchange = 1; update_cursor(); g_los_overlay_exchange = 0;
        missed = g_los_final_missed;
    }
    CHECK(missed);
    u32 sequence = published->header.sequence, started = g_los_overlay_work.header.started_tick;
    g_los_motion_tick = tick; update_cursor();
    CHECK(published->header.sequence != sequence && published->header.complete && published->header.started_tick == started);
}

/* A holding unit whose weapons fire in turn: each shot changes its noise, and with it every exposure ring. The
 * overlay must never blank, must keep up with the change, and must refine back to the full grid afterwards. */
static void check_firing_rings(void)
{
    const los_overlay_frame *published = &g_los_overlay_published;
    float *stealth = (float *)(visibility_module+0x24), quiet = *stealth;
    ring_slack = 2;
    static const u32 periods[] = {2,6,15,33};
    for (u32 mesh = 0; mesh < 2; mesh++) {
        hold_mode(2); if (!mesh) los_toggle_mesh();
        for (u32 i = 0; i < 1400 && !(published->header.complete && published->header.active &&
             !published->header.adaptive && published->header.detection.mode == LOS_MODE_EXPOSURE &&
             published->header.mesh == mesh); i++) update_cursor();
        CHECK(published->header.complete && published->header.mesh == mesh);
        for (u32 p = 0; p < sizeof periods/sizeof *periods; p++) {
            u32 sequence = published->header.sequence, swaps = 0;
            for (u32 i = 0; i < 200; i++) {
                *stealth = i/periods[p]%2 ? quiet*1.5f : quiet;
                update_cursor();
                CHECK(published->header.active && published->header.complete);
                emitted = 0; los_render_overlay(batch); CHECK(emitted);
                if (published->header.sequence != sequence) { sequence = published->header.sequence; swaps++; }
            }
            CHECK(swaps > 5);
        }
        *stealth = quiet;
        for (u32 i = 0; i < 1400 && (published->header.adaptive || !published->header.complete); i++) update_cursor();
        CHECK(published->header.complete && !published->header.adaptive);
        CHECK(los_close(published->header.radius,g_los_overlay_work.header.radius,1));
    }
    ring_slack = 0;
}

/* With MESH off a sweep neither clears nor copies the lattice, so points[] keeps the last mesh. Nothing may use it. */
static void check_mesh_off(void)
{
    los_overlay_frame *frame = &g_los_overlay_work;
    const los_overlay_frame *published = &g_los_overlay_published;
    hold_mode(1); los_overlay_clear(); g_los_motion_id = 0xFFFFFFFFu;
    for (u32 i = 0; i < 200 && !(published->header.complete && published->header.active); i++) update_cursor();
    CHECK(published->header.complete && published->header.mesh);
    u32 count = los_overlay_point_count(frame);
    los_toggle_mesh(); update_cursor();
    CHECK(!frame->header.mesh);
    for (u32 i = 0; i < count; i++) frame->points[i].state = 2;
    for (u32 i = 0; i < 200 && !frame->header.complete; i++) update_cursor();
    CHECK(frame->header.complete && !frame->header.edge_count);
    CHECK(published->header.complete && !published->header.mesh && published->points[0].state != 2);
    for (u32 i = 0; i < count; i++) g_los_overlay_render.points[i].state = 2;
    emitted = 0; los_render_overlay(batch);
    CHECK(emitted >= LOS_OVERLAY_RING && g_los_overlay_quad_count == frame->header.detection.count*LOS_OVERLAY_RING);
    /* The obstacle watch compares against published lattice points: not against a frame without any. */
    los_ground_context ground;
    CHECK(los_ground_prepare(&ground,shooter,0,LOS_MODE_SPOTTING));
    for (u32 i = 0; i < count; i++) g_los_overlay_published.points[i].state = 1;
    u32 queries = ground_queries;
    g_los_watch_next = 0;
    for (u32 i = 0; i < 20; i++) CHECK(!los_watch_changed(frame,&ground,counter));
    CHECK(ground_queries == queries);
    /* Back on: a new sweep, with every lattice point sampled again. */
    los_toggle_mesh(); update_cursor();
    CHECK(frame->header.mesh && !frame->header.complete);
    u32 left = 0;
    for (u32 i = 0; i < count; i++) left += frame->points[i].state == 2;
    CHECK(left < count/2);
}

static void check_adaptive_boundaries(void)
{
    los_ground_context context;
    CHECK(los_ground_prepare(&context,shooter,0,LOS_MODE_SPOTTING));
    los_unit unit; los_capture_unit(&unit,shooter,context.snapshot);
    los_overlay_begin(&unit,context.snapshot,context.range,512,tick,1,0,1);
    los_overlay_frame *frame = &g_los_overlay_work;
    frame->header.adaptive = 1; los_adaptive_begin(frame);
    u32 coarse = 17*17, count = los_overlay_point_count(frame);
    for (u32 i = 0; i < coarse; i++)
        los_overlay_sample(frame,los_overlay_grid_index_stride(512,i,los_overlay_frame_stride(frame)),&context);
    u32 queries = ground_queries, slots = 0;
    CHECK(!los_adaptive_sample(frame,&context)); slots++;
    CHECK(g_los_adaptive_boundary_head == 1 && !g_los_adaptive_normal_head);
    u32 patch = g_los_adaptive_current, px = patch & 511, py = (patch >> 9) & 511, step = patch >> 18;
    u32 base = py*513+px;
    u32 states = (1u << frame->points[base].state) | (1u << frame->points[base+step].state) |
        (1u << frame->points[base+step*513].state) | (1u << frame->points[base+step*513+step].state);
    CHECK((states & 6u) == 6u); /* A visibility boundary wins over earlier uniform patches. */
    while (!los_adaptive_sample(frame,&context) && slots < LOS_ADAPTIVE_MAX_PATCHES*5) slots++;
    CHECK(g_los_adaptive_head == g_los_adaptive_tail);
    CHECK(g_los_adaptive_tail <= LOS_ADAPTIVE_MAX_PATCHES);
    CHECK(ground_queries-queries < count/4); /* Sparse work rather than a full moving grid. */
    u32 sampled = 0, transitions = 0;
    for (u32 i = 0; i < count; i++) sampled += frame->points[i].state != 0;
    CHECK(sampled > coarse && sampled < count/4);
    /* Every oracle boundary along the middle row reaches the configured 14m
     * equivalent spacing, including both sides of the hidden rectangle. */
    for (u32 x = 0; x < 512; x++) {
        float left, right, row;
        los_overlay_lattice(frame,x,256,&left,&row);
        los_overlay_lattice(frame,x+1,256,&right,&row);
        left += frame->header.origin[0]; right += frame->header.origin[0]; row += frame->header.origin[1];
        if (oracle_hidden(left,row) == oracle_hidden(right,row)) continue;
        const los_overlay_point *a = &frame->points[256*513+x], *b = a+1;
        CHECK(a->state == (oracle_hidden(left,row) ? 2u : 1u));
        CHECK(b->state == (oracle_hidden(right,row) ? 2u : 1u));
        transitions++;
    }
    CHECK(transitions == 2);
    /* Worst case: curved hidden terrain and fine visibility stripes force
     * every patch to subdivide, filling both FIFO ends. The queue must fit,
     * and duplicate midpoint jobs must not query the engine. */
    for (u32 y = 0; y <= 512; y++) for (u32 x = 0; x <= 512; x++) {
        los_overlay_point *p = &frame->points[y*513+x];
        p->state = (x/2)%2 ? 1 : 2; p->position[2] = 100.0f*(x*x+y*y);
    }
    los_adaptive_begin(frame); queries = ground_queries; slots = 0;
    while (!los_adaptive_sample(frame,&context) && slots < LOS_ADAPTIVE_MAX_PATCHES*5) slots++;
    CHECK(g_los_adaptive_head == g_los_adaptive_tail);
    CHECK(g_los_adaptive_tail == 256*(1+4+16+64+256));
    CHECK(g_los_adaptive_tail <= LOS_ADAPTIVE_MAX_PATCHES && ground_queries == queries);
    CHECK(g_los_adaptive_normal_tail && g_los_adaptive_boundary_tail);
    CHECK(g_los_adaptive_normal_tail+g_los_adaptive_boundary_tail == g_los_adaptive_tail);
}

static void check_fast_motion(void)
{
    distance_multiplier = .35f; optics_range = 260000;
    endpoint_oracle = 0; run_count = 0; g_los_overlay_budget = 3000;
    *(u32 *)(shooter_spatial+0xE4) = shooter_kind = 4;
    float units = los_units_per_metre();
    u32 worst_age = 0, previews = 0;
    for (u32 mode = 1; mode <= 2; mode++) for (u32 cadence = 16; cadence <= 50; cadence += 34)
    for (u32 configured = 510; configured <= 512; configured += 2) {
        g_los_overlay_cells = configured;
        hold_mode(mode);
        los_overlay_clear(); g_los_motion_id = 0xFFFFFFFFu;
        u32 sequence = 0, last_start = tick, updates = 0, finished = 0;
        for (u32 i = 0; i < 120; i++) {
            /* 432 km/h flight plus a 40m/s climb, with detection/sight changes
             * exceeding the former 1m restart threshold on every callback. */
            *(float *)(shooter_spatial+0x30) += units*120*cadence/1000;
            *(float *)(shooter_spatial+0x38) += units*40*cadence/1000;
            *(float *)(optics+0x30) = 80+i*.1f;
            *(float *)(optics+0x34) = 120+i*.1f;
            optics_range += units*2;
            tick += cadence-16; update_cursor();
            const los_overlay_frame *published = &g_los_overlay_published;
            u32 coarse = published->header.cells/los_overlay_frame_stride(published);
            if (published->header.next < los_overlay_decoration_points(published)+(coarse+1)*(coarse+1)) continue;
            CHECK(published->header.adaptive && published->header.cells <= configured);
            /* Once a sweep has finished, a later coarse preview never replaces it. */
            if (finished) CHECK(published->header.complete);
            finished |= published->header.complete;
            u32 age = tick-published->header.started_tick;
            if (age > worst_age) worst_age = age;
            /* The finished sweep stays up while the next one runs: at most two sweeps old. */
            CHECK(age <= 2*(cadence == 16 ? 192u : 300u));
            if (published->header.sequence != sequence) {
                CHECK(tick-last_start <= (cadence == 16 ? 192u : 300u));
                last_start = tick; sequence = published->header.sequence; updates++;
            }
            /* Queries stay at frozen positions, never translated terrain. */
            CHECK(published->header.origin[0] <= *(float *)(shooter_spatial+0x30));
        }
        CHECK(updates >= 10 && finished); previews += updates;
    }
    printf("Fast-flight previews: %u publications, maximum snapshot age %u ms (mock engine)\n",previews,worst_age);
    *(u32 *)(shooter_spatial+0xE4) = shooter_kind = 2;
    memset(shooter_spatial+0x30,0,12); *(float *)(shooter_spatial+0x38) = terrain_z(0,0);
    *(float *)(optics+0x30) = 80; *(float *)(optics+0x34) = 120;
    optics_range = 260000; alt = 1;
    los_overlay_clear(); g_los_motion_id = 0xFFFFFFFFu;
}

static int text_is(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

static void check_identification(void)
{
    g_los_overlay_cells = 16;
    for (u32 mode = 1; mode <= 2; mode++) {
        hold_mode(mode);
        visibility_module[0x28] = 2; update_cursor();
        for (u32 i = 0; i < 100 && !g_los_overlay_work.header.complete; i++) update_cursor();
        CHECK(g_los_authorized_id == 7 && g_los_overlay_published.header.active);
        emitted = 0; los_render_overlay(batch); CHECK(emitted);
        u32 snapshots = snapshot_calls, queries = ground_queries;
        /* Losing identification during exchange contention must suppress even
         * a complete, otherwise drawable cached frame. */
        visibility_module[0x28] = 1; g_los_overlay_exchange = 1; update_cursor();
        CHECK(g_los_overlay_published.header.active && g_los_authorized_id == 0xFFFFFFFFu);
        emitted = 0; los_render_overlay(batch); CHECK(!emitted && g_los_overlay_exchange == 1);
        g_los_overlay_exchange = 0; emitted = 0; los_render_overlay(batch); CHECK(!emitted);
        const u8 denied[] = {0,1,3,255};
        for (u32 i = 0; i < sizeof denied; i++) {
            visibility_module[0x28] = denied[i]; update_cursor();
            CHECK(!g_los_overlay_work.header.active && !g_los_overlay_published.header.active);
            emitted = 0; los_render_overlay(batch); CHECK(!emitted);
        }
        CHECK(snapshot_calls == snapshots && ground_queries == queries);
        /* Another team's identification never authorizes this viewer. */
        visibility_module[0x28] = 2; *(u32 *)(viewing_player+0x5C) = 1;
        visibility_module[0x28+16] = 1; update_cursor(); CHECK(!g_los_overlay_work.header.active);
        visibility_module[0x28+16] = 2; update_cursor(); CHECK(g_los_overlay_work.header.active);
        *(u32 *)(viewing_player+0x5C) = 24; visibility_module[0x28+24*16] = 2;
        update_cursor(); CHECK(g_los_overlay_work.header.active);
        *(u32 *)(viewing_player+0x5C) = 25;
        update_cursor(); CHECK(!g_los_overlay_work.header.active);
        *(u32 *)(viewing_player+0x5C) = 0;
        *(u32 *)(world+0x64) = 0; update_cursor(); CHECK(!g_los_overlay_work.header.active);
        *(u32 *)(world+0x64) = (u32)viewing_player;
        *(u32 *)(shooter+0x140) = 0; update_cursor(); CHECK(!g_los_overlay_work.header.active);
        *(u32 *)(shooter+0x140) = (u32)visibility_module | 1;
        update_cursor(); CHECK(g_los_overlay_work.header.active);
        *(u32 *)(shooter+0x140) = (u32)visibility_module;
    }
    hold_mode(1); los_overlay_clear();
}

static void check_detection_modes(void)
{
    los_ground_context context;
    los_detection_profile profile;
    /* Left Alt reopens the tool in the last session's mode (spotting here);
     * key_state fails if right Alt is read. */
    hold_mode(1);
    alt = 0; CHECK(los_input_mode() == LOS_MODE_NONE && !los_controls_state());
    alt = 1; CHECK(los_input_mode() == LOS_MODE_SPOTTING);
    alt = 0; CHECK(los_input_mode() == LOS_MODE_NONE);
    /* The shipped key source is the game's key table (adapter+18 keyboard, +1+key), not Windows:
     * left Alt is the byte at +BD, right Alt (+BE) must not read as it, and a missing adapter
     * (before the window exists, at shutdown) reads as released. */
    static u8 adapter[0x200];
    u8 *const adapter_slot = adapter, *const no_adapter = 0;
    u8 *const *game_adapter = g_los_input_adapter;
    g_los_input_adapter = &adapter_slot;
    CHECK(!los_game_key_state(0xA4));
    adapter[0x18+1+0xA5] = 1; CHECK(!los_game_key_state(0xA4) && los_game_key_state(0xA5));
    adapter[0x18+1+0xA4] = 1; CHECK(los_game_key_state(0xA4) == (short)0x8000);
    CHECK(!los_game_key_state(0) && !los_game_key_state(256) && !los_game_key_state(-1));
    g_los_input_adapter = &no_adapter; CHECK(!los_game_key_state(0xA4));
    g_los_input_adapter = game_adapter;
    alt = 1;
    endpoint_oracle = 0; run_count = 0; optics_range = 260000;
    distance_multiplier = .35f; g_los_overlay_cells = 16;
    *(float *)(optics+0x30) = 80;
    CHECK(los_ground_prepare(&context,shooter,0,LOS_MODE_SPOTTING));
    CHECK(los_detection_prepare(&profile,LOS_MODE_SPOTTING,shooter,&context));
    const float expected[5] = {LOS_DETECTION_CALIBRATION*207792.203f,LOS_DETECTION_CALIBRATION*138528.141f,LOS_DETECTION_CALIBRATION*103896.102f,LOS_DETECTION_CALIBRATION*83116.883f,LOS_DETECTION_CALIBRATION*69264.070f};
    CHECK(profile.count == 5);
    for (u32 i = 0; i < 5; i++) CHECK(los_close(profile.ranges[i],expected[i],1));
    CHECK(los_close(profile.ranges[0]/los_units_per_metre(),2997.003f,.01f));
    CHECK(los_detection_radius(&profile) == profile.ranges[0] && context.range == 260000);
    const char *const stealth_names[5] = {"Poor","Medium","Good","Very Good","Exceptional"};
    const char *const optics_names[6] = {"Bad","Poor","Medium","Good","Very Good","Exceptional"};
    for (u32 i = 0; i < 5; i++) CHECK(text_is(los_detection_label(LOS_MODE_SPOTTING,i),stealth_names[i]));
    for (u32 i = 0; i < 6; i++) CHECK(text_is(los_detection_label(LOS_MODE_EXPOSURE,i),optics_names[i]));
    /* Helicopters spot ground targets with plain OpticalStrength (CAAAD0, target
     * kinds 2/3); OpticalStrengthAltitude is for helicopter targets only. */
    *(u32 *)(shooter_spatial+0xE4) = shooter_kind = 4;
    CHECK(los_ground_prepare(&context,shooter,0,LOS_MODE_SPOTTING));
    CHECK(context.optical_strength == 80 && context.forest == .75f);
    CHECK(los_detection_prepare(&profile,LOS_MODE_SPOTTING,shooter,&context));
    CHECK(profile.count == 5 && los_close(los_detection_radius(&profile),expected[0],1));
    /* Air optics (+34) never matter: the tool tracks ground targets only. */
    *(float *)(optics+0x34) = 0;
    CHECK(los_ground_prepare(&context,shooter,0,LOS_MODE_SPOTTING) && context.optical_strength == 80);
    *(float *)(optics+0x34) = 120;
    /* No ground optics (supply helicopters): neither mode is available. */
    *(float *)(optics+0x30) = 0;
    CHECK(!los_ground_prepare(&context,shooter,0,LOS_MODE_SPOTTING));
    CHECK(!los_ground_prepare(&context,shooter,0,LOS_MODE_EXPOSURE));
    *(float *)(optics+0x30) = -1;
    CHECK(!los_ground_prepare(&context,shooter,0,LOS_MODE_SPOTTING));
    *(float *)(optics+0x30) = 80;
    *(u32 *)(shooter_spatial+0xE4) = shooter_kind = 2;
    *(float *)(optics+0x30) = 220;
    CHECK(los_ground_prepare(&context,shooter,0,LOS_MODE_SPOTTING));
    CHECK(los_detection_prepare(&profile,LOS_MODE_SPOTTING,shooter,&context));
    CHECK(profile.ranges[0] == 260000 && profile.ranges[1] == 260000);
    minimum_range = 259000;
    CHECK(los_detection_prepare(&profile,LOS_MODE_SPOTTING,shooter,&context));
    CHECK(profile.ranges[4] == 259000); minimum_range = 0;
    *(float *)(optics+0x30) = 80;
    /* Exposure ignores the selected unit's live sight range, even if it is
     * blinded, but still needs its optics module (supply helicopters are out). */
    u32 saved_optics = optics_array[7]; optics_array[7] = 0;
    CHECK(!los_ground_prepare(&context,shooter,0,LOS_MODE_EXPOSURE));
    optics_array[7] = saved_optics; optics_range = 0;
    CHECK(los_ground_prepare(&context,shooter,0,LOS_MODE_EXPOSURE));
    CHECK(!los_ground_prepare(&context,shooter,0,LOS_MODE_SPOTTING));
    *(float *)(visibility_module+0x24) = 2*stealth_distance_scale;
    CHECK(los_detection_prepare(&profile,LOS_MODE_EXPOSURE,shooter,&context));
    CHECK(profile.count == 6 && context.range == 260000);
    const float exposure[6] = {LOS_DETECTION_CALIBRATION*51948.051f,LOS_DETECTION_CALIBRATION*77922.078f,LOS_DETECTION_CALIBRATION*103896.102f,LOS_DETECTION_CALIBRATION*155844.156f,LOS_DETECTION_CALIBRATION*220779.219f,260000};
    for (u32 i = 0; i < 6; i++) CHECK(los_close(profile.ranges[i],exposure[i],1));
    /* A forest cover bonus and a firing penalty are already combined by the
     * live visibility module; never apply cover a second time in the overlay. */
    *(float *)(visibility_module+0x24) = 2*3.75f*stealth_distance_scale;
    CHECK(los_detection_prepare(&profile,LOS_MODE_EXPOSURE,shooter,&context));
    CHECK(los_close(profile.ranges[0],LOS_DETECTION_CALIBRATION*13852.814f,1));
    *(float *)(visibility_module+0x24) = 2*3.75f*stealth_distance_scale/2;
    CHECK(los_detection_prepare(&profile,LOS_MODE_EXPOSURE,shooter,&context));
    CHECK(los_close(profile.ranges[0],LOS_DETECTION_CALIBRATION*27705.628f,1));
    *(float *)(visibility_module+0x24) = 2*stealth_distance_scale;
    optics_array[7] = saved_optics; optics_range = 260000;
    los_overlay_clear(); update_cursor();
    for (u32 i = 0; i < 100 && !g_los_overlay_work.header.complete; i++) update_cursor();
    CHECK(g_los_overlay_published.header.complete && g_los_overlay_published.header.detection.count == 5);
    CHECK(los_close(g_los_overlay_work.header.radius,expected[0],1));
    CHECK(g_los_sweep_range == 260000);
    for (u32 i = 0; i < los_overlay_ring_points(&g_los_overlay_work); i++) {
        const los_overlay_point *point = &g_los_overlay_work.ring[i];
        float x = point->position[0]-g_los_overlay_work.header.origin[0];
        float y = point->position[1]-g_los_overlay_work.header.origin[1];
        CHECK(x*x+y*y <= expected[0]*expected[0]+expected[0]);
    }
    /* A smaller display disk must not become the starting forest budget.
     * 260000-20000 still covers this endpoint; the detection radius minus 20000 would not. */
    run_count = 1; run_lengths[0] = 20000; run_types[0] = 2;
    terrain_types[2][0x55] = 1; *(float *)(terrain_types[2]+0xC) = 1;
    los_overlay_clear(); update_cursor();
    for (u32 i = 0; i < 100 && !g_los_overlay_work.header.complete; i++) update_cursor();
    CHECK(g_los_overlay_work.points[8*17+16].state == 1);
    run_count = 0;
    /* Switching modes hides the old one before the query thread catches up. */
    los_toggle_stealth(); emitted = 0; los_render_overlay(batch); CHECK(!emitted);
    update_cursor();
    CHECK(g_los_overlay_published.header.detection.mode == LOS_MODE_EXPOSURE);
    CHECK(!g_los_overlay_published.header.complete && !g_los_retain_detail);
    for (u32 i = 0; i < 100 && !g_los_overlay_work.header.complete; i++) update_cursor();
    CHECK(g_los_overlay_published.header.complete && g_los_overlay_work.header.detection.count == 6);
    emitted = 0; los_render_overlay(batch); CHECK(emitted >= 6*LOS_OVERLAY_RING);
    /* Check each sampled circle at its actual radius, including ring wrap. */
    los_overlay_frame *frame = &g_los_overlay_work;
    for (u32 ring = 0; ring < 6; ring++) {
        const los_overlay_point *p = &frame->ring[ring*LOS_OVERLAY_RING*2];
        CHECK(los_close(p->position[0]-frame->header.origin[0],
            exposure[ring]-2*los_units_per_metre(),1));
        CHECK(p->state == 1);
        for (u32 i = 0; i < 4; i++) {
            const los_overlay_point *corner = &frame->labels[ring*4+i];
            CHECK(corner->state == 1);
            float x = corner->position[0]-frame->header.origin[0];
            float y = corner->position[1]-frame->header.origin[1];
            CHECK(x*x+y*y <= exposure[ring]*exposure[ring]);
        }
    }
    /* A quarter turn of the minimap (screen right now along world +y, so screen
     * down along world -x) lays the captions out again in screen axes: each
     * offset (x,y) becomes (-y,x), in the work, published and render copies,
     * without a new sweep, so the published mesh keeps its sequence. */
    {
        static float before[24][2];
        for (u32 i = 0; i < 24; i++) for (u32 axis = 0; axis < 2; axis++)
            before[i][axis] = frame->labels[i].position[axis]-frame->header.origin[axis];
        u32 shown = g_los_overlay_published.header.sequence;
        view_set_angle(-1.5707963f);
        CHECK(los_close(g_view_right[0],0,1e-6f) && los_close(g_view_right[1],1,1e-6f));
        update_cursor();
        los_render_overlay(batch);
        CHECK(g_los_overlay_published.header.sequence == shown);
        const los_overlay_frame *copies[3] = {frame,&g_los_overlay_published,&g_los_overlay_render};
        for (u32 k = 0; k < 3; k++) for (u32 i = 0; i < 24; i++) {
            const los_overlay_point *p = &copies[k]->labels[i];
            CHECK(p->state == 1 &&
                  los_close(p->position[0]-copies[k]->header.origin[0],-before[i][1],1) &&
                  los_close(p->position[1]-copies[k]->header.origin[1],before[i][0],1));
        }
        view_set_angle(0);
        CHECK(g_view_right[0] == 1 && g_view_right[1] == 0);
        update_cursor();
        for (u32 i = 0; i < 24; i++)
            CHECK(los_close(frame->labels[i].position[0]-frame->header.origin[0],before[i][0],1) &&
                  los_close(frame->labels[i].position[1]-frame->header.origin[1],before[i][1],1));
    }
    u32 queries = ground_queries, snapshots = snapshot_calls, before_labels = emitted;
    u32 label_quads = 0;
    CHECK(los_overlay_draw_labels(batch,frame,&label_quads));
    if (label_quads) CHECK(los_overlay_flush(batch,label_quads));
    CHECK(emitted > before_labels+6 && queries == ground_queries && snapshots == snapshot_calls);
    for (u32 i = 0; i < 24; i++) frame->labels[i].state = 3;
    u32 prior = allocations; label_quads = 0;
    CHECK(los_overlay_draw_labels(batch,frame,&label_quads) && !label_quads && allocations == prior);
    /* Cover changes must refresh inner rings even though the outer sight
     * radius stays fixed; the last rings stay up until the new ones are done. */
    u32 sequence = frame->header.sequence;
    *(float *)(visibility_module+0x24) *= 3.75f; update_cursor();
    CHECK(frame->header.sequence != sequence && g_los_overlay_published.header.active);
    CHECK(los_close(frame->header.radius,LOS_DETECTION_CALIBRATION*220/(2*3.75f*stealth_distance_scale),1) &&
          los_close(frame->header.detection.ranges[0],LOS_DETECTION_CALIBRATION*13852.814f,1));
    *(float *)(visibility_module+0x24) = 0; update_cursor();
    CHECK(!g_los_overlay_published.header.active);
    *(float *)(visibility_module+0x24) = 2*stealth_distance_scale;
    for (u32 mode = 1; mode <= 2; mode++) {
        hold_mode(mode);
        *(u32 *)(shooter_spatial+0xE4) = 2; update_cursor();
        *(u32 *)(shooter_spatial+0xE4) = 5; update_cursor();
        CHECK(!g_los_overlay_published.header.active);
    }
    *(u32 *)(shooter_spatial+0xE4) = 2;
    alt = 0; update_cursor(); CHECK(!g_los_overlay_published.header.active);
    /* Fill has a uniform white wash alpha; visibility is clipped geometry. */
    los_overlay_point hidden = {{0,0,0},2}, clear = {{0,0,0},1};
    u32 quads = 0; g_los_overlay_opacity = 50;
    CHECK(los_overlay_add_quad(batch,&hidden,&clear,&hidden,&clear,0,&quads));
    CHECK(g_los_overlay_vertices[0].colour == 0x18FFFFFF && g_los_overlay_vertices[1].colour == 0x18FFFFFF);
    for (u32 i = 0; i < 6; i++) {
        quads = 0;
        CHECK(los_overlay_add_quad(batch,&clear,&clear,&clear,&clear,
            los_detection_colour(LOS_MODE_EXPOSURE,i),&quads));
        const u32 colours[6] = {0xFFFF5454u,0xFFFF5454u,0xFFFFA845u,0xFF7FFF75u,0xFF7FFF75u,0xFF75FFFFu};
        CHECK(g_los_overlay_vertices[0].colour == colours[i]);
    }
    g_los_overlay_opacity = 100;
}


static u8 extra_manager[0x28], extra_turret[0x28], extra_weapons[6*0x70];
static u8 extra_mounted[0x10], extra_ammo[0x84], column_mounted[4][0x10], column_ammo[4][0x84];
/* Weapon name handles (W+0x38): wide text inline below 8 characters of capacity, else a pointer. */
static u8 name_nodes[2][0x24];
static unsigned short name_heap[2][32];
static void set_weapon_name(u32 weapon, const unsigned short *text)
{
    u8 *node = name_nodes[weapon];
    u32 n = 0;
    while (text && text[n]) n++;
    memset(node,0,sizeof name_nodes[weapon]);
    if (n < 8) memcpy(node+0xC,text,n*2);
    else { memcpy(name_heap[weapon],text,n*2); *(u32 *)(node+0xC) = (u32)name_heap[weapon]; }
    *(u32 *)(node+0x1C) = n; *(u32 *)(node+0x20) = n < 8 ? 7 : 31;
    *(u32 *)(extra_weapons+weapon*0x70+0x38) = text ? (u32)node : 0;
}
static u32 extra_turrets[1], extra_table[1], extra_vtable[16], extra_modules[32];
/* Sim damage module -> descriptor -> common damage -> blindage -> front armor. */
static u32 damage_table[1], damage_vtable[16], damage_modules[32];
static u8 damage_module[8], damage_descriptor[0x1C], damage_common[0x70], damage_blindage[0x10], damage_front[0x1C];
static float front_threshold = .70710678118f;
static void THISCALL damage_view(void *self, u32 *view, void *extra)
{ CHECK(self == damage_table && !extra); view[0] = (u32)damage_modules; view[1] = 32; }
static void THISCALL extras_table(void *self, u32 *view, void *extra)
{ CHECK(self == extra_table && !extra); view[0] = (u32)extra_modules; view[1] = 32; }
static u32 supply_table[1], supply_vtable[16], supply_modules[32];
static u8 supply_module[0x28];
static void THISCALL supply_view(void *self, u32 *view, void *extra)
{ CHECK(self == supply_table && !extra); view[0] = (u32)supply_modules; view[1] = 32; }

static void check_supply_radius(void)
{
    *(u32 *)(module_descriptor+0x1B0) = 3;
    module_tables[3] = (u32)supply_table; supply_table[0] = (u32)supply_vtable;
    supply_vtable[0x3C/4] = (u32)supply_view;
    supply_modules[7] = (u32)supply_module;
    *(u32 *)supply_module = LOS_SUPPLY_MODULE_VT;
    const u32 kinds[] = {2,4,3,2}; /* truck, supply helicopter, supply ship, FOB */
    const float radii[] = {11000,18000,22000,30000};
    /* Weapons are checked after the loop; the damage module still reads front armor 2. */
    *(u32 *)(module_descriptor+0x208) = 256;
    const u32 yellow = 0xFF000000u | (GP_BLOCK_30 >> 8);
    for (u32 k = 0; k < 4; k++) {
        *(u32 *)(shooter_spatial+0xE4) = kinds[k];
        *(float *)(optics+0x30) = k == 0 ? 80 : 0;
        *(float *)(supply_module+0x24) = radii[k];
        for (u32 flags = 0; flags <= LOS_CONTROL_TOGGLES; flags++) {
            u32 queries = ground_queries, snapshots = snapshot_calls;
            alt = 1; g_los_controls = LOS_CONTROL_HELD | flags;
            const los_extras_header *h = &g_los_extras_work.header;
            for (u32 i = 0; i < 2 || (i < 20 && h->next < h->total); i++) { tick += 10; los_update(cursor,0); }
            /* The supply radius is a WPN ring; only the truck sees, so only it
             * gets the LoS sweep and the FA cone. */
            int weapons = (flags & LOS_CONTROL_WEAPONS) != 0;
            int armor = k == 0 && (flags & LOS_CONTROL_ARMOR);
            int sweep = k == 0 && (flags & (LOS_CONTROL_STEALTH | LOS_CONTROL_OPTICS | LOS_CONTROL_MESH));
            CHECK(g_los_extras_authorized_id == (flags & (LOS_CONTROL_WEAPONS | LOS_CONTROL_ARMOR) ? 7 : 0xFFFFFFFFu));
            CHECK(g_los_overlay_work.header.active == (u32)sweep);
            CHECK(g_los_authorized_id == (sweep ? 7 : 0xFFFFFFFFu));
            if (k) CHECK(ground_queries == queries && snapshot_calls == snapshots);
            emitted = 0; los_render_extras(batch);
            CHECK(emitted == (weapons ? 60u : 0u)+(armor ? 40u : 0u));
            if (!(flags & (LOS_CONTROL_WEAPONS | LOS_CONTROL_ARMOR))) continue;
            CHECK(h->supply == (u32)weapons && h->count == (u32)weapons && h->armor == (u32)armor);
            CHECK(h->next == h->total && h->total == (weapons ? 122u : 0u)+(armor ? LOS_ARMOR_POINTS : 0u));
            if (!weapons) continue;
            CHECK(h->rings[0].radius == radii[k] && !h->rings[0].minimum && h->rings[0].weapon == LOS_SUPPLY_RING);
            const los_overlay_point *p = &g_los_extras_work.points[los_extras_ring_base(h)];
            CHECK(los_close(p[0].position[0]-h->origin[0],radii[k]-h->units*2,.1f));
            if (!armor) CHECK(g_los_overlay_vertices[0].colour == yellow);
        }
    }
    /* A changed live radius starts a fresh circle. */
    g_los_controls = LOS_CONTROL_HELD | LOS_CONTROL_WEAPONS;
    *(float *)(supply_module+0x24) = 40000;
    tick += 10; los_update(cursor,0);
    CHECK(g_los_extras_work.header.rings[0].radius == 40000);
    /* Invalid radii draw nothing rather than some other ring. */
    const u32 invalid[] = {0,0xBF800000,0x7F800000,0x7FC00000};
    for (u32 i = 0; i < 4; i++) {
        *(u32 *)(supply_module+0x24) = invalid[i]; tick += 10; los_update(cursor,0);
        CHECK(!g_los_extras_work.header.supply && !g_los_extras_work.header.count &&
              !g_los_extras_work.header.armor && !g_los_overlay_work.header.active);
        emitted = 0; los_render_extras(batch); CHECK(!emitted);
    }
    *(float *)(supply_module+0x24) = 30000; tick += 10; los_update(cursor,0);
    /* Release hides an already published circle before the query callback. */
    alt = 0; emitted = 0; los_render_extras(batch); CHECK(!emitted);
    los_update(cursor,0); CHECK(g_los_extras_authorized_id == 0xFFFFFFFFu);
    alt = 1; tick += 10; los_update(cursor,0);
    emitted = 0; los_render_extras(batch); CHECK(emitted == 60);
    /* An armed supplier: the yellow radius first and uncaptioned, then its
     * weapon's gray max and dashed min, captions laid out for the weapon. */
    {
        *(u32 *)(module_descriptor+0x208) = 1;
        *(u32 *)(shooter_spatial+0xE4) = 2; *(float *)(optics+0x30) = 80;
        *(float *)(supply_module+0x24) = 11000;
        static const unsigned short gun[] = {'G','u','n',0};
        set_weapon_name(0,gun); set_weapon_name(1,gun);
        const los_extras_header *h = &g_los_extras_work.header;
        for (u32 i = 0; i < 20; i++) { tick += 10; los_update(cursor,0); }
        CHECK(h->supply == 1 && h->count == 3 && h->weapons == 1 && h->next == h->total);
        CHECK(h->rings[0].weapon == LOS_SUPPLY_RING && h->rings[0].radius == 11000);
        CHECK(h->rings[1].weapon == 0 && h->rings[1].radius == 30000 && !h->rings[1].minimum);
        CHECK(h->rings[2].weapon == 0 && h->rings[2].minimum);
        CHECK(h->total == 3*122+2*4 && los_extras_label_base(h) == 3*122);
        float ax, ay, centre[2] = {0,0};
        los_overlay_ring_direction(los_extras_label_angle(0),&ax,&ay);
        for (u32 corner = 0; corner < 4; corner++) {
            const los_overlay_point *p = &g_los_extras_work.points[los_extras_label_base(h)+corner];
            centre[0] += (p->position[0]-h->origin[0])/4; centre[1] += (p->position[1]-h->origin[1])/4;
        }
        CHECK(centre[0]*ax+centre[1]*ay > .5f*30000);
        emitted = 0; los_render_extras(batch); CHECK(emitted > 60+60+30+2*3);
        set_weapon_name(0,0); set_weapon_name(1,0);
        for (u32 i = 0; i < 20; i++) { tick += 10; los_update(cursor,0); }
        emitted = 0; los_render_extras(batch); CHECK(emitted == 60+60+30);
        *(u32 *)(module_descriptor+0x208) = 256;
        *(float *)(supply_module+0x24) = 30000; *(float *)(optics+0x30) = 0;
        for (u32 i = 0; i < 20; i++) { tick += 10; los_update(cursor,0); }
        emitted = 0; los_render_extras(batch); CHECK(emitted == 60);
    }
    /* Identification, viewing team and single-selection gates still apply,
     * including a stale published frame after a failed publication lock. */
    visibility_module[0x28] = 1; g_los_extras_exchange = 1;
    los_update(cursor,0); g_los_extras_exchange = 0;
    emitted = 0; los_render_extras(batch); CHECK(!emitted);
    visibility_module[0x28] = 2;
    *(u32 *)(selection+0x30) = 2; los_update(cursor,0);
    emitted = 0; los_render_extras(batch); CHECK(!emitted);
    *(u32 *)(selection+0x30) = 1;
    /* Missing/foreign supply modules return ordinary units to the normal tool. */
    *(float *)(optics+0x30) = 80; hold_mode(1);
    *(u32 *)supply_module = 0x12345678; tick += 10; los_update(cursor,0);
    CHECK(!los_supply_module(7) && g_los_overlay_work.header.active);
    supply_modules[7] = 0; tick += 10; los_update(cursor,0);
    CHECK(g_los_overlay_work.header.active);
    *(u32 *)(module_descriptor+0x1B0) = 256;
    CHECK(!los_supply_module(7));
    *(u32 *)(module_descriptor+0x1B0) = 3;
    *(u32 *)(module_descriptor+0x208) = 1;
}

/* Full world-to-hull rotation, as stored by B51F70/540AE0. Opposite off-diagonal
 * signs matter: filling only the two offsets under test hid mirrored turns. */
static void set_hull_heading(float c, float s)
{
    const float rotation[12] = {c,s,0,0, -s,c,0,0, 0,0,1,0};
    memcpy(shooter_spatial+0xA0,rotation,sizeof rotation);
}

static void *THISCALL root_ctor(void *root, void *resource) { (void)resource; return root; }
static void THISCALL root_dtor(void *root) { (void)root; }
/* The armory has its own scene and UI root: Alt and the latch do nothing without a battle's. */
static void check_battle_only(void)
{
    void *saved = g_los_battle;
    orig_los_battle_ctor = orig_los_armory_ctor = root_ctor; orig_los_battle_dtor = root_dtor;
    u8 first[4], second[4], armory[4];
    g_los_battle = 0; g_los_controls = LOS_CONTROL_MESH << LOS_CONTROL_SAVED_SHIFT;
    alt = 1; CHECK(!los_input_active() && !los_input_mode());
    CHECK(hk_los_battle_ctor(first,0) == first);
    CHECK(los_input_active() && los_input_mode() == LOS_MODE_SPOTTING);
    /* The armory opens with the tool latched: it closes and keeps its toggles. */
    __sync_fetch_and_or(&g_los_controls,LOS_CONTROL_LATCHED);
    CHECK(hk_los_armory_ctor(armory,0) == armory);
    CHECK(!los_input_active() && g_los_controls == LOS_CONTROL_MESH << LOS_CONTROL_SAVED_SHIFT);
    hk_los_battle_ctor(first,0); alt = 0; CHECK(!los_input_active());   /* the latch did not survive */
    alt = 1; CHECK(los_input_active());
    /* The old root going after the new one is built leaves the new battle alone. */
    hk_los_battle_ctor(second,0); hk_los_battle_dtor(first); CHECK(los_input_active());
    hk_los_battle_dtor(second); CHECK(!los_input_active());
    alt = 0; g_los_battle = saved; los_controls_sync();
}

static void check_extra_features(void)
{
    const u32 held = LOS_CONTROL_HELD;
    alt = 0;
    CHECK(!los_input_active() && !los_controls_state());
    /* Without Alt there is no tool, so a stray toggle never takes effect. */
    los_toggle_stealth(); CHECK(!los_input_mode()); CHECK(!los_controls_state());
    /* First press enables only the mesh, with spotting used for its radius. */
    alt = 1;
    CHECK(los_input_active() && los_controls_state() == (held|LOS_CONTROL_MESH));
    CHECK(los_input_mode() == LOS_MODE_SPOTTING);
    los_toggle_mesh(); los_toggle_optics();
    los_toggle_stealth();
    CHECK(los_controls_state() == (held|LOS_CONTROL_STEALTH) && los_input_mode() == LOS_MODE_EXPOSURE);
    /* Stealth, optics and weapon rings exclude each other; the cone does not. */
    los_toggle_weapons(); CHECK(los_controls_state() == (held|LOS_CONTROL_WEAPONS) && !los_input_mode());
    los_toggle_front_armor(); los_toggle_optics();
    CHECK(los_controls_state() == (held|LOS_CONTROL_OPTICS|LOS_CONTROL_ARMOR));
    CHECK(los_input_mode() == LOS_MODE_SPOTTING);
    los_toggle_weapons(); CHECK(los_controls_state() == (held|LOS_CONTROL_WEAPONS|LOS_CONTROL_ARMOR));
    CHECK(!los_input_mode() && los_input_active());
    /* Switching stealth on and off again does not bring the weapon rings back. */
    los_toggle_stealth(); los_toggle_stealth();
    CHECK(los_controls_state() == (held|LOS_CONTROL_ARMOR));
    los_toggle_weapons(); los_control_toggle(3); CHECK(los_controls_state() == (held|LOS_CONTROL_WEAPONS|LOS_CONTROL_ARMOR));
    /* Releasing Alt hides every toggle; the next press restores the last session's,
     * even with no detection mode, and a stray toggle made without Alt is dropped. */
    alt = 0; CHECK(!los_input_active() && !los_controls_state() && !los_input_mode());
    los_toggle_stealth(); CHECK(!los_input_mode() && !los_controls_state());
    alt = 1; CHECK(los_input_active() && !los_input_mode());
    CHECK(los_controls_state() == (held|LOS_CONTROL_WEAPONS|LOS_CONTROL_ARMOR));
    los_toggle_stealth(); los_toggle_front_armor();
    alt = 0; CHECK(!los_input_active() && !los_controls_state());
    alt = 1; CHECK(los_input_mode() == LOS_MODE_EXPOSURE);
    CHECK(los_controls_state() == (held|LOS_CONTROL_STEALTH));
    los_toggle_weapons(); los_toggle_front_armor();
    CHECK(los_controls_state() == (held|LOS_CONTROL_WEAPONS|LOS_CONTROL_ARMOR));

    g_los_front_threshold = &front_threshold;
    set_hull_heading(1,0);
    *(u32 *)(module_descriptor+0x38) = 2; module_tables[2] = (u32)damage_table;
    damage_table[0] = (u32)damage_vtable; damage_vtable[0x3C/4] = (u32)damage_view;
    damage_modules[7] = (u32)damage_module; *(u32 *)damage_module = LOS_DAMAGE_MODULE_VT;
    *(u32 *)(damage_module+4) = (u32)damage_descriptor;
    *(u32 *)(damage_descriptor+0x18) = (u32)damage_common;
    *(u32 *)(damage_common+0x6C) = (u32)damage_blindage;
    *(u32 *)(damage_blindage+0xC) = (u32)damage_front;
    *(u32 *)(damage_front+0x18) = 6; /* shown as 2, the lowest that gets a cone */
    *(u32 *)(module_descriptor+0x208) = 1;
    module_tables[1] = (u32)extra_table; extra_table[0] = (u32)extra_vtable;
    extra_vtable[0x3C/4] = (u32)extras_table; extra_modules[7] = (u32)extra_manager;
    *(u32 *)extra_manager = 0x19BF3A8;
    *(u32 *)(extra_manager+0x20) = (u32)extra_turrets;
    *(u32 *)(extra_manager+0x24) = 1; extra_turrets[0] = (u32)extra_turret;
    *(u32 *)(extra_turret+0x20) = (u32)extra_weapons;
    *(u32 *)(extra_turret+0x24) = 2;
    *(u32 *)(extra_weapons+0x14) = *(u32 *)(extra_weapons+0x70+0x14) = (u32)extra_mounted;
    *(u32 *)(extra_mounted+0xC) = (u32)extra_ammo;
    *(float *)(extra_ammo+0x6C) = 30000; *(float *)(extra_ammo+0x70) = 1000;
    *(float *)(extra_ammo+0x74) = 40000;
    *(float *)(extra_ammo+0x7C) = 50000;
    los_extras_header h;
    CHECK(los_extras_prepare(&h,shooter,los_controls_state()));
    /* One envelope per weapon: ground max and min only, not the TBA/HA ranges.
     * The second weapon (same, unnamed, same ammo) adds nothing. */
    CHECK(h.armor && h.count == 2 && h.weapons == 1 && !h.overflow);
    CHECK(los_front_armor(7) == 2);
    /* Front armor below 2 (raw BaseBlindage below 6), unreadable armor or a
     * foreign module: no cone, even with FA on. Weapon rings are unaffected. */
    los_extras_header thin;
    *(u32 *)(damage_front+0x18) = 5;
    CHECK(los_front_armor(7) == 1 && los_extras_prepare(&thin,shooter,los_controls_state()) && !thin.armor && thin.count == 2);
    *(u32 *)(damage_front+0x18) = 2; /* infantry */
    CHECK(los_extras_prepare(&thin,shooter,LOS_CONTROL_ARMOR) && !thin.armor && !thin.total);
    *(u32 *)(damage_front+0x18) = 26;
    CHECK(los_front_armor(7) == 22 && los_extras_prepare(&thin,shooter,LOS_CONTROL_ARMOR) && thin.armor);
    *(u32 *)damage_module = 0x12345678;
    CHECK(los_front_armor(7) == -1 && los_extras_prepare(&thin,shooter,LOS_CONTROL_ARMOR) && !thin.armor);
    *(u32 *)damage_module = LOS_DAMAGE_MODULE_VT;
    *(u32 *)(damage_blindage+0xC) = 0;
    CHECK(los_front_armor(7) == -1);
    *(u32 *)(damage_blindage+0xC) = (u32)damage_front; *(u32 *)(damage_front+0x18) = 6;
    CHECK(h.rings[0].radius == 30000 && !h.rings[0].minimum && !h.rings[0].weapon);
    CHECK(h.rings[1].radius == 1000 && h.rings[1].minimum && !h.rings[1].weapon);
    CHECK(h.total == LOS_ARMOR_POINTS+2*122+2*4 && h.forward[0] == 1 && h.forward[1] == 0);
    /* Read invalid/missing modules conservatively; never use the optics table. */
    *(u32 *)(extra_manager+0x24) = 17;
    los_extras_header invalid;
    CHECK(los_extras_prepare(&invalid,shooter,LOS_CONTROL_WEAPONS) && !invalid.count);
    *(u32 *)(extra_manager+0x24) = 1;
    *(u32 *)(module_descriptor+0x208) = 256;
    CHECK(los_extras_prepare(&invalid,shooter,LOS_CONTROL_WEAPONS) && !invalid.count);
    *(u32 *)(module_descriptor+0x208) = 1;
    /* No usable ground range (anti-air): the longer air range, HA here. */
    *(float *)(extra_ammo+0x70) = 30001;
    CHECK(los_extras_prepare(&invalid,shooter,LOS_CONTROL_WEAPONS) && invalid.count == 1 &&
          invalid.rings[0].radius == 50000 && !invalid.rings[0].minimum);
    *(float *)(extra_ammo+0x70) = 1000; *(float *)(extra_ammo+0x6C) = 0;
    CHECK(los_extras_prepare(&invalid,shooter,LOS_CONTROL_WEAPONS) && invalid.count == 1 &&
          invalid.rings[0].radius == 50000);
    *(float *)(extra_ammo+0x7C) = 0;
    CHECK(los_extras_prepare(&invalid,shooter,LOS_CONTROL_WEAPONS) && invalid.count == 1 &&
          invalid.rings[0].radius == 40000);
    *(float *)(extra_ammo+0x6C) = 30000; *(float *)(extra_ammo+0x7C) = 50000;
    /* Weapons switched off on the panel (W+0 = 1, or 2 while guiding) draw
     * nothing; the other weapon on the same ammo still does. */
    *(u32 *)extra_weapons = 1;
    CHECK(los_extras_prepare(&invalid,shooter,LOS_CONTROL_WEAPONS) && invalid.count == 2);
    *(u32 *)(extra_weapons+0x70) = 2;
    CHECK(los_extras_prepare(&invalid,shooter,LOS_CONTROL_WEAPONS) && !invalid.count);
    *(u32 *)extra_weapons = *(u32 *)(extra_weapons+0x70) = 0;
    /* Only the weapon panel's columns draw: the three lowest W+0x50 interface
     * groups >= 0, chosen whether or not their weapons are switched on. */
    {
        static const int group[4] = {7,3,-1,1};
        for (u32 i = 0; i < 4; i++) {
            u8 *weapon = extra_weapons+(2+i)*0x70;
            *(u32 *)(weapon+0x14) = (u32)column_mounted[i];
            *(int *)(weapon+0x50) = group[i];
            *(u32 *)(column_mounted[i]+0xC) = (u32)column_ammo[i];
            *(float *)(column_ammo[i]+0x6C) = 20000+1000*i;
        }
        *(u32 *)(extra_turret+0x24) = 6;
        CHECK(los_extras_prepare(&invalid,shooter,LOS_CONTROL_WEAPONS) && invalid.count == 4 && invalid.weapons == 3);
        /* Panel column order: group 0, then 1 (23000), then 3 (21000). */
        CHECK(invalid.rings[2].radius == 23000 && invalid.rings[2].weapon == 1 &&
              invalid.rings[3].radius == 21000 && invalid.rings[3].weapon == 2);
        int shown21000 = 0, shown23000 = 0;
        for (u32 i = 0; i < invalid.count; i++) {
            CHECK(invalid.rings[i].radius != 20000 && invalid.rings[i].radius != 22000);
            shown21000 |= invalid.rings[i].radius == 21000;
            shown23000 |= invalid.rings[i].radius == 23000;
        }
        CHECK(shown21000 && shown23000);
        *(u32 *)(extra_weapons+5*0x70) = 1; /* group 1 switched off still holds its column */
        CHECK(los_extras_prepare(&invalid,shooter,LOS_CONTROL_WEAPONS) && invalid.count == 3);
        *(u32 *)(extra_weapons+5*0x70) = 0;
        *(u32 *)(extra_turret+0x24) = 2;
    }
    /* Names come from the weapon's panel entry. Same name and range: one
     * weapon; another name: its own envelope, name and shade. */
    {
        static const unsigned short gun[] = {'G','u','n',0};
        static const unsigned short coax[] = {'C','o','a','x',' ',0};
        static const unsigned short long_name[] = {'M','i','s','t','r','a','l',' ',0xC9,'t','e',0x2013,'2',0};
        set_weapon_name(0,gun); set_weapon_name(1,gun);
        CHECK(los_extras_prepare(&invalid,shooter,LOS_CONTROL_WEAPONS) && invalid.count == 2 &&
              invalid.weapons == 1 && same_text(invalid.names[0],"Gun"));
        set_weapon_name(1,coax);
        CHECK(los_extras_prepare(&invalid,shooter,LOS_CONTROL_WEAPONS) && invalid.count == 4 &&
              invalid.weapons == 2 && same_text(invalid.names[1],"Coax") &&
              invalid.rings[2].weapon == 1 && invalid.rings[3].weapon == 1 && invalid.rings[3].minimum);
        CHECK(los_weapon_ring_colour(&invalid.rings[0]) == 0xFFFFFFFF &&
              los_weapon_ring_colour(&invalid.rings[1]) == 0xFFFFFFFF &&
              los_weapon_ring_colour(&invalid.rings[2]) == 0xFFBABABA);
        set_weapon_name(1,long_name);
        CHECK(los_extras_prepare(&invalid,shooter,LOS_CONTROL_WEAPONS) &&
              same_text(invalid.names[1],"Mistral Ete-2"));
        set_weapon_name(0,0); set_weapon_name(1,0);
    }
    memset(&invalid,0,sizeof invalid);
    for (u32 i = 0; i < LOS_WEAPON_MAX_RINGS+10; i++) los_weapon_add_ring(&invalid,(float)i+1,0,0);
    CHECK(invalid.count == LOS_WEAPON_MAX_RINGS && invalid.overflow);
    memset(&invalid,0,sizeof invalid);
    for (u32 i = 0; i < LOS_WEAPON_MAX+2; i++) los_weapon_add(&invalid,"W",(float)i+100,(float)i+1);
    CHECK(invalid.weapons == LOS_WEAPON_MAX && invalid.count == LOS_WEAPON_MAX_RINGS && invalid.overflow);

    los_extras_frame *f = &g_los_extras_work;
    f->header = h;
    for (u32 i = 0; i < h.total; i++) los_extras_sample(f,i);
    /* Both boundaries are +/-45 degrees from hull +X. A turret rotation does
     * not enter this capture path. */
    float x = f->points[0].position[0]-h.origin[0], y = f->points[0].position[1]-h.origin[1];
    CHECK(x > 0 && y < 0 && los_close(x,-y,.01f));
    CHECK(los_close(f->points[48].position[0]-h.origin[0],
                    f->points[48].position[1]-h.origin[1],.01f));
    /* The weapon ring is not capped by the existing 13,000-unit optics limit. */
    CHECK(los_close(f->points[LOS_ARMOR_POINTS].position[0]-h.origin[0],30000-h.units*2,.1f));
    /* Caption corners sit inside their ring, each ring at its own angle. */
    for (u32 ring = 0; ring < h.count; ring++) {
        float centre[2] = {0,0};
        for (u32 corner = 0; corner < 4; corner++) {
            const los_overlay_point *p = &f->points[los_extras_label_base(&h)+ring*4+corner];
            float dx = p->position[0]-h.origin[0], dy = p->position[1]-h.origin[1];
            CHECK(p->state == 1 && dx*dx+dy*dy < h.rings[ring].radius*h.rings[ring].radius);
            centre[0] += dx/4; centre[1] += dy/4;
        }
        float ax, ay;
        los_overlay_ring_direction(los_extras_label_angle(ring),&ax,&ay);
        CHECK(centre[0]*ax+centre[1]*ay > .5f*h.rings[ring].radius);
    }
    /* Turning the camera half round re-lays only the captions, mirrored through
     * the ring's centre and reading the other way along the ground. */
    {
        u32 base = los_extras_label_base(&h);
        static los_overlay_point rings[LOS_EXTRA_MAX_POINTS];
        memcpy(rings,f->points,sizeof rings);
        f->header.next = h.total;   /* all sampled above */
        float turned[4] = {-1,0,0,-1};
        los_extras_relabel(f,turned);
        for (u32 i = 0; i < base; i++) CHECK(rings[i].state == f->points[i].state &&
            rings[i].position[0] == f->points[i].position[0] && rings[i].position[1] == f->points[i].position[1]);
        for (u32 i = base; i < h.total; i++)
            CHECK(los_close(f->points[i].position[0]-h.origin[0],-(rings[i].position[0]-h.origin[0]),1) &&
                  los_close(f->points[i].position[1]-h.origin[1],-(rings[i].position[1]-h.origin[1]),1));
        float plain[4] = {1,0,0,1};
        los_extras_relabel(f,plain);
        f->header.next = h.next;
    }
    /* Check a full turn with valid rotations, including oblique headings.
     * The centre of the arc must stay in front of the hull in every quadrant. */
    static const float headings[][2] = {
        {1,0}, {.6f,.8f}, {0,1}, {-.8f,.6f}, {-1,0},
        {-.6f,-.8f}, {0,-1}, {.8f,-.6f}, {1,0}
    };
    for (u32 i = 0; i < sizeof headings/sizeof headings[0]; i++) {
        set_hull_heading(headings[i][0],headings[i][1]);
        CHECK(los_extras_prepare(&invalid,shooter,LOS_CONTROL_ARMOR) && invalid.armor);
        CHECK(los_close(invalid.forward[0],headings[i][0],.0001f) &&
              los_close(invalid.forward[1],headings[i][1],.0001f));
        f->header = invalid; los_extras_sample(f,24);
        float r = h.units*(LOS_ARMOR_LENGTH-2);
        CHECK(los_close(f->points[24].position[0]-h.origin[0],r*headings[i][0],.02f) &&
              los_close(f->points[24].position[1]-h.origin[1],r*headings[i][1],.02f));
    }
    /* Pitch on a slope changes the projected length, not the ground heading. */
    const float pitched[12] = {.36f,.48f,.8f,0, -.8f,.6f,0,0, -.48f,-.64f,.6f,0};
    memcpy(shooter_spatial+0xA0,pitched,sizeof pitched);
    CHECK(los_extras_prepare(&invalid,shooter,LOS_CONTROL_ARMOR) && invalid.armor);
    CHECK(los_close(invalid.forward[0],.6f,.0001f) && los_close(invalid.forward[1],.8f,.0001f));
    set_hull_heading(0,1);
    CHECK(los_extras_prepare(&invalid,shooter,LOS_CONTROL_ARMOR) && invalid.armor);
    f->header = invalid; los_extras_sample(f,24);
    CHECK(los_close(f->points[24].position[0],h.origin[0],.01f) && f->points[24].position[1] > h.origin[1]);
    front_threshold = .5f;
    CHECK(los_extras_prepare(&invalid,shooter,LOS_CONTROL_ARMOR));
    f->header = invalid; los_extras_sample(f,0);
    CHECK(los_close(f->points[0].position[0]-h.origin[0],(LOS_ARMOR_LENGTH*h.units-2*h.units)*.5f,.02f));
    front_threshold = .70710678118f;
    *(u32 *)(shooter_spatial+0xE4) = 4;
    CHECK(los_extras_prepare(&invalid,shooter,LOS_CONTROL_ARMOR) && !invalid.armor && !invalid.total);
    *(u32 *)(shooter_spatial+0xE4) = 2;
    set_hull_heading(1,0);
    front_threshold = 2;
    CHECK(los_extras_prepare(&invalid,shooter,LOS_CONTROL_ARMOR) && !invalid.armor);
    front_threshold = .70710678118f;
    missing_terrain = 1; f->header = h; los_extras_sample(f,0); CHECK(f->points[0].state == 3);
    missing_terrain = 0;

    /* Fully exercise the cursor -> bounded producer -> owned renderer path
     * with no Alt and no optics mode. Rotation updates without a LOS sweep. */
    memset(&f->header,0,sizeof f->header);
    *(u32 *)(selection+0x30) = 1; static u32 selected_unit; selected_unit = (u32)shooter;
    *(u32 *)(selection+0x2C) = (u32)&selected_unit; cursor[0x70] = 1;
    u32 queries = ground_queries, snapshots = snapshot_calls;
    for (u32 i = 0; i < 10; i++) { tick += 10; los_update(cursor,0); }
    CHECK(f->header.next == f->header.total && f->header.armor);
    CHECK(!g_los_overlay_work.header.active && ground_queries == queries && snapshot_calls == snapshots);
    emitted = 0; los_render_extras(batch); CHECK(emitted == 40+60+30);
    /* Named weapons add a caption per ring: plate and glyph runs in the ring's
     * gray (checked per vertex in batch_commit). */
    {
        static const unsigned short gun[] = {'G','u','n',0};
        set_weapon_name(0,gun);
        for (u32 i = 0; i < 20; i++) { tick += 10; los_update(cursor,0); }
        CHECK(f->header.next == f->header.total && same_text(f->header.names[0],"Gun"));
        emitted = 0; los_render_extras(batch); CHECK(emitted > 40+60+30+2*3);
        set_weapon_name(0,0);
        for (u32 i = 0; i < 20; i++) { tick += 10; los_update(cursor,0); }
        CHECK(f->header.next == f->header.total && !f->header.names[0][0]);
    }
    /* Moving keeps the finished rings on screen until their replacement is
     * complete, instead of publishing each restart's empty points. */
    {
        float *x = (float *)(shooter_spatial+0x30), old = g_los_extras_published.header.origin[0];
        height_cost = 400; *x += 5000;
        for (u32 i = 0; i < 3; i++) {
            tick += 10; los_update(cursor,0);
            CHECK(f->header.next < f->header.total && f->header.origin[0] == *x);
            CHECK(g_los_extras_published.header.origin[0] == old);
            emitted = 0; los_render_extras(batch); CHECK(emitted == 40+60+30);
        }
        height_cost = 4;
        for (u32 i = 0; i < 10 && f->header.next < f->header.total; i++) { tick += 10; los_update(cursor,0); }
        CHECK(f->header.next == f->header.total && g_los_extras_published.header.origin[0] == *x);
        emitted = 0; los_render_extras(batch); CHECK(emitted == 40+60+30);
        /* The stationary refresh swaps the same way. */
        for (u32 i = 0; i < 20; i++) { tick += 100; los_update(cursor,0); }
        height_cost = 400; tick += 100; los_update(cursor,0);
        CHECK(f->header.next < f->header.total);
        emitted = 0; los_render_extras(batch); CHECK(emitted == 40+60+30);
        height_cost = 4; *x -= 5000;
        for (u32 i = 0; i < 20; i++) { tick += 10; los_update(cursor,0); }
        CHECK(f->header.next == f->header.total && g_los_extras_published.header.origin[0] == old);
    }
    los_toggle_weapons(); emitted = 0; los_render_extras(batch); CHECK(!emitted);
    tick += 10; los_update(cursor,0);
    CHECK(f->header.armor && !f->header.count && f->header.next == LOS_ARMOR_POINTS);
    set_hull_heading(0,1);
    tick += 10; los_update(cursor,0);
    CHECK(f->header.forward[1] == 1 && f->header.next == LOS_ARMOR_POINTS);
    emitted = 0; los_render_extras(batch); CHECK(emitted == 40);
    tick += 251; emitted = 0; los_render_extras(batch); CHECK(!emitted);
    /* Turning in place is independent of optics preparation; identification
     * still hides previously published geometry if publication loses its lock. */
    visibility_module[0x28] = 1; g_los_extras_exchange = 1;
    los_update(cursor,0); emitted = 0; los_render_extras(batch); CHECK(!emitted);
    g_los_extras_exchange = 0; emitted = 0; los_render_extras(batch); CHECK(!emitted);
    visibility_module[0x28] = 2;
    *(u32 *)(selection+0x30) = 2; los_update(cursor,0);
    CHECK(g_los_extras_authorized_id == 0xFFFFFFFFu);
    *(u32 *)(selection+0x30) = 1;
    /* Slow terrain keeps the extra producer under its time/slot budget. */
    los_toggle_weapons(); height_cost = 400;
    long long before = counter;
    tick += 10; los_update(cursor,0);
    CHECK(counter-before <= g_los_overlay_budget+400 && f->header.next < f->header.total);
    height_cost = 4;
    los_toggle_weapons(); los_toggle_front_armor();
    CHECK(los_controls_state() == held && los_input_active() && !los_input_mode());
    memset(shooter_spatial+0x30,0,12);
    los_toggle_optics(); tick += 10; los_update(cursor,0);
    CHECK(g_los_overlay_work.header.active && g_los_overlay_work.header.detection.mode == LOS_MODE_SPOTTING);
    los_toggle_stealth(); tick += 10; los_update(cursor,0);
    CHECK(g_los_overlay_work.header.active && g_los_overlay_work.header.detection.mode == LOS_MODE_EXPOSURE);
    CHECK(los_controls_state() == (held|LOS_CONTROL_STEALTH));
    los_toggle_front_armor();
    float visibility = *(float *)(visibility_module+0x24);
    *(float *)(visibility_module+0x24) = 0; tick += 10; los_update(cursor,0);
    CHECK(!g_los_overlay_work.header.active && g_los_extras_authorized_id == 7);
    emitted = 0; los_render_extras(batch); CHECK(emitted == 40);
    *(float *)(visibility_module+0x24) = visibility;
    /* No ground optics (FOBs, supply helicopters): not even the FA cone. */
    *(float *)(optics+0x30) = 0; tick += 10; los_update(cursor,0);
    CHECK(g_los_extras_authorized_id == 0xFFFFFFFFu && !g_los_overlay_work.header.active);
    emitted = 0; los_render_extras(batch); CHECK(!emitted);
    /* Planes have no ground optics either, but keep their weapon rings. */
    *(u32 *)(shooter_spatial+0xE4) = 5; los_toggle_weapons(); tick += 10; los_update(cursor,0);
    CHECK(g_los_extras_authorized_id == 7 && !g_los_overlay_work.header.active);
    CHECK(los_controls_state() == (held|LOS_CONTROL_WEAPONS|LOS_CONTROL_ARMOR));
    /* Stealth back on replaces the weapon rings. */
    los_toggle_stealth(); CHECK(los_controls_state() == (held|LOS_CONTROL_STEALTH|LOS_CONTROL_ARMOR));
    *(u32 *)(shooter_spatial+0xE4) = 2; *(float *)(optics+0x30) = 80;
    tick += 10; los_update(cursor,0); CHECK(g_los_extras_authorized_id == 7);
    los_toggle_front_armor();
    los_toggle_stealth(); los_update(cursor,0); CHECK(!g_los_overlay_work.header.active);
    hold_mode(1);
}

/* Exercise the real producer/consumer paths, including switches between a unit
 * and the value-only observer and render-side toggles before the next update. */
/* Double-tapping left Alt latches the session; another double tap unlatches it. */
static void alt_tap(u32 hold, u32 gap)
{ alt = 1; los_controls_sync(); tick += hold; alt = 0; los_controls_sync(); tick += gap; }

static void check_alt_double_tap(void)
{
    u32 saved = los_controls_raw();
    g_los_alt_double_tap = 1;
    tick += 1000; alt = 0; los_controls_sync();
    CHECK(!los_input_active());
    /* Too slow: a long hold is not a tap, and taps far apart are not a double tap. */
    alt_tap(400,100); alt_tap(100,0); CHECK(!los_input_active());
    tick += 1000; alt_tap(100,500); alt_tap(100,0); CHECK(!los_input_active());
    /* Latch: the second press starts within the window, and the session survives its release. */
    tick += 1000; alt_tap(100,200); alt_tap(100,0);
    CHECK(los_input_active() && (los_controls_raw() & LOS_CONTROL_LATCHED));
    u32 latched = los_controls_state();
    tick += 5000; CHECK(los_input_active() && los_controls_state() == latched);
    /* Rail toggles work in a latched session and are saved when it ends. */
    los_toggle_weapons(); CHECK(los_controls_state() & LOS_CONTROL_WEAPONS);
    /* A single tap while latched changes nothing. */
    alt_tap(100,0); CHECK(los_input_active());
    /* Unlatch: the session lasts while Alt is still down, then ends on release. */
    tick += 1000; alt_tap(100,200);
    alt = 1; los_controls_sync(); CHECK(los_input_active() && !(los_controls_raw() & LOS_CONTROL_LATCHED));
    tick += 100; alt = 0; los_controls_sync(); CHECK(!los_input_active());
    CHECK(los_controls_raw() & (LOS_CONTROL_WEAPONS << LOS_CONTROL_SAVED_SHIFT));
    /* Triple tap toggles once: the flipping press cannot start the next double tap. */
    tick += 1000; alt_tap(100,200); alt_tap(100,200); alt_tap(100,0); CHECK(los_input_active());
    tick += 1000; alt_tap(100,200); alt_tap(100,0); CHECK(!los_input_active());
    /* Match teardown (rail.h rh_reset) drops a latch along with the session. */
    tick += 1000; alt_tap(100,200); alt_tap(100,0); CHECK(los_input_active());
    __sync_fetch_and_and(&g_los_controls,LOS_CONTROL_SAVED); CHECK(!los_input_active());
    /* Switched off, quick taps are only brief sessions. */
    g_los_alt_double_tap = 0;
    tick += 1000; alt_tap(100,200); alt_tap(100,0); CHECK(!los_input_active());
    g_los_controls = saved;
}

static u8 order_state[0x20];
static u8 *const order_state_slot = order_state;

static void check_follow_switching(float *position)
{
    u32 selection_data = *(u32 *)(selection+0x2C);
    u32 selection_unit = *(u32 *)selection_data;
    /* Terrain click detaches without editing the selection. The selected native
     * callback still runs, but only one producer chunk uses the raw mouse XYZ. */
    hover_count = 0;
    los_follow_click(1,0); input_cursor(position);
    CHECK(g_los_authorized_id == LOS_CURSOR_ID && g_los_extras_authorized_id == 0xFFFFFFFFu);
    CHECK(*(u32 *)(selection+0x30) == 1 && *(u32 *)(selection+0x2C) == selection_data &&
          *(u32 *)selection_data == selection_unit);
    CHECK(g_los_overlay_work.header.origin[0] == position[0]);
    position[0] += 1000; input_cursor(position);
    CHECK(g_los_motion_position[0] == position[0]);
    /* Hover, release, and right clicks cannot reattach. A press the HUD consumed
     * is ignored, even with a stale hovered unit in the list. */
    hover_count = 1;
    los_follow_click(0,0); input_cursor(position); CHECK(g_los_authorized_id == LOS_CURSOR_ID);
    los_follow_click(2,0); input_cursor(position); CHECK(g_los_authorized_id == LOS_CURSOR_ID);
    los_follow_click(1,1); input_cursor(position); CHECK(g_los_authorized_id == LOS_CURSOR_ID);
    /* Clicking the already-selected unit reattaches; moving over empty ground
     * afterwards leaves it attached. The hover list is refreshed inside native input. */
    u32 snapshots = snapshot_calls;
    los_follow_click(1,0); input_cursor(position);
    CHECK(g_los_authorized_id == 7 && snapshot_calls == snapshots+1);
    CHECK(g_los_overlay_work.header.origin[0] == *(float *)(shooter_spatial+0x30));
    hover_count = 0; input_cursor(position); CHECK(g_los_authorized_id == 7);
    /* A rail or panel button press with no unit under the mouse keeps the unit. */
    los_follow_click(1,1); CHECK(!(los_controls_raw() & (LOS_CONTROL_FOLLOW_MOUSE | LOS_FOLLOW_CLICK)));
    input_cursor(position); CHECK(g_los_authorized_id == 7);
    los_follow_click(1,0); input_cursor(position); CHECK(g_los_authorized_id == LOS_CURSOR_ID);
    /* A press that places an armed order (order panel or hotkey) keeps the unit,
     * also when the launch cleared the order just before the press was read. */
    hover_count = 0; los_follow_click(1,0); input_cursor(position); /* back to unit */
    hover_count = 1; los_follow_click(1,0); input_cursor(position); CHECK(g_los_authorized_id == 7);
    hover_count = 0;
    *(u32 *)(order_state+0x10) = 1; los_follow_click(0,0);
    los_follow_click(1,0); CHECK(!(los_controls_raw() & (LOS_CONTROL_FOLLOW_MOUSE | LOS_FOLLOW_CLICK)));
    input_cursor(position); CHECK(g_los_authorized_id == 7);
    los_follow_click(0,0); *(u32 *)(order_state+0x10) = 0;
    los_follow_click(1,0); input_cursor(position); CHECK(g_los_authorized_id == 7);
    /* Once an event has seen the order gone, a ground press detaches again. */
    los_follow_click(2,0);
    los_follow_click(1,0); input_cursor(position); CHECK(g_los_authorized_id == LOS_CURSOR_ID);
    hover_count = 1; los_follow_click(1,0); input_cursor(position); CHECK(g_los_authorized_id == 7);
    hover_count = 0; los_follow_click(1,0); input_cursor(position); CHECK(g_los_authorized_id == LOS_CURSOR_ID);
    /* Native selection changes (including keyboard selection) restore the unit
     * observer and all its identification checks. */
    *(u32 *)(shooter+0x20) = 8; optics_array[8] = (u32)optics;
    input_cursor(position); CHECK(g_los_authorized_id == 8);
    visibility_module[0x28] = 1;
    input_cursor(position); CHECK(g_los_authorized_id == 0xFFFFFFFFu);
    visibility_module[0x28] = 2;
    *(u32 *)(shooter+0x20) = 7; input_cursor(position); CHECK(g_los_authorized_id == 7);
    /* A session-local mouse override and a pending click never survive closing
     * and reopening LoS, even if the query worker missed the closed interval. */
    los_follow_click(1,0);
    alt = 0; los_controls_sync();
    los_follow_click(1,0); /* LoS off: ignored. */
    alt = 1; input_cursor(position); CHECK(g_los_authorized_id == 7);
    los_follow_click(1,0); input_cursor(position); CHECK(g_los_authorized_id == LOS_CURSOR_ID);
    *(u32 *)(selection+0x30) = 0; input_cursor(position); CHECK(g_los_authorized_id == LOS_CURSOR_ID);
    *(u32 *)(selection+0x30) = 1; input_cursor(position); CHECK(g_los_authorized_id == 7);
}

static void check_cursor_and_mesh(void)
{
    orig_cursor_input = normal_cursor_input;
    alt = 1; g_los_controls = LOS_CONTROL_HELD | LOS_CONTROL_MESH;
    counter_step = height_cost = 0; missing_terrain = terrain_hit = 0;
    endpoint_oracle = district_obstacles = run_count = 0; shooter_kind = 2;
    distance_multiplier = .35f; minimum_range = 0; g_los_overlay_cells = 16;
    float position[3] = {1000,2000,123};
    *(u32 *)(selection+0x30) = 0; cursor[0x70] = 1;
    los_overlay_clear(); g_los_motion_id = 0xFFFFFFFFu;
    u32 snapshots = snapshot_calls;
    u32 feedback_calls = forward_calls;
    input_cursor(position);
    CHECK(cursor_inputs == 1 && forward_calls == feedback_calls);
    CHECK(g_los_overlay_work.header.active && g_los_authorized_id == LOS_CURSOR_ID);
    CHECK(g_los_overlay_work.header.radius == g_los_reference_ground_sight);
    CHECK(g_los_overlay_work.header.mesh && los_input_mode() == LOS_MODE_SPOTTING);
    CHECK(g_los_overlay_work.header.origin[0] == position[0]);
    CHECK(g_los_overlay_work.header.origin[2] == terrain_z(position[0],position[1]));
    CHECK(g_los_overlay_work.header.eye[2] == terrain_z(position[0],position[1])+520);
    CHECK(!g_los_sweep_garrison.count && snapshot_calls == snapshots);
    /* A competing producer still forwards native input and preserves its result. */
    u32 sequence = g_los_overlay_work.header.sequence;
    g_los_overlay_worker = 1; input_cursor(0); g_los_overlay_worker = 0;
    CHECK(cursor_inputs == 2 && g_los_overlay_work.header.sequence == sequence && g_los_authorized_id == LOS_CURSOR_ID);
    CHECK(!g_los_overlay_work.header.detection.count);
    for (u32 i = 0; i < 30 && !g_los_overlay_work.header.complete; i++) { tick += 16; input_cursor(position); }
    /* Open ground is clear: only the observer's centre marker, white dot then dark rim. */
    emitted = 0; los_render_overlay(batch); CHECK(emitted == 2*LOS_MARKER_SEGMENTS);
    const los_overlay_point *rim = g_los_overlay_render.header.marker;
    CHECK(g_los_overlay_render.header.shooter_id == LOS_CURSOR_ID && rim[0].state == 1);
    CHECK(los_close(rim[0].position[0]-position[0],LOS_MARKER_RADIUS*los_units_per_metre(),1));
    CHECK(rim[0].position[2] == terrain_z(rim[0].position[0],rim[0].position[1]));
    /* The free observer never draws rings: OPT, SLT, WPN and FA neither
     * restart its sweep nor add anything to the mesh and centre marker. */
    sequence = g_los_overlay_work.header.sequence;
    los_toggle_optics(); los_toggle_stealth(); los_toggle_weapons(); los_toggle_front_armor();
    for (u32 i = 0; i < 10; i++) { tick += 16; input_cursor(position); }
    CHECK(g_los_overlay_work.header.sequence == sequence && g_los_overlay_work.header.complete);
    CHECK(g_los_overlay_work.header.detection.mode == LOS_MODE_SPOTTING &&
          !g_los_overlay_work.header.detection.count && g_los_overlay_work.header.mesh);
    CHECK(g_los_overlay_work.header.radius == g_los_reference_ground_sight);
    emitted = 0; los_render_overlay(batch); CHECK(emitted == 2*LOS_MARKER_SEGMENTS);
    CHECK(g_los_extras_authorized_id == 0xFFFFFFFFu);
    emitted = 0; los_render_extras(batch); CHECK(!emitted);
    /* With MESH off it draws nothing at all, whichever ring toggles are on. */
    los_toggle_mesh(); tick += 16; input_cursor(position);
    CHECK(!g_los_overlay_work.header.active && g_los_extras_authorized_id == 0xFFFFFFFFu);
    emitted = 0; los_render_overlay(batch); los_render_extras(batch); CHECK(!emitted);
    los_toggle_mesh(); tick += 16; input_cursor(position);
    CHECK(g_los_overlay_work.header.active && g_los_overlay_work.header.mesh);
    position[0] += 50000; tick += 16; input_cursor(position);
    CHECK(g_los_motion_position[0] == position[0] && g_los_motion_id == LOS_CURSOR_ID);
    /* Selecting a unit immediately restores its observer and identification checks. */
    *(u32 *)(selection+0x30) = 1; tick += 16; input_cursor(position);
    CHECK(g_los_authorized_id == 7 && g_los_overlay_work.header.shooter_id == 7);
    CHECK(g_los_overlay_work.header.origin[0] == *(float *)(shooter_spatial+0x30));
    g_los_controls = LOS_CONTROL_HELD | LOS_CONTROL_MESH;
    tick += 16; input_cursor(position);
    float mesh_radius = g_los_overlay_work.header.radius;
    CHECK(!g_los_overlay_work.header.detection.count);
    los_toggle_optics(); tick += 16; input_cursor(position);
    CHECK(g_los_overlay_work.header.radius == mesh_radius && g_los_overlay_work.header.detection.count == 5);
    check_follow_switching(position);
    /* A stack uses the cursor observer, even after a click on a unit; back to one unit
     * restores unit tracking. */
    *(u32 *)(selection+0x30) = 2; tick += 16; input_cursor(position);
    CHECK(g_los_authorized_id == LOS_CURSOR_ID && g_los_extras_authorized_id == 0xFFFFFFFFu &&
          g_los_overlay_work.header.shooter_id == LOS_CURSOR_ID);
    hover_count = 1; los_follow_click(1,0); tick += 16; input_cursor(position); hover_count = 0;
    CHECK(g_los_authorized_id == LOS_CURSOR_ID && !(g_los_controls & LOS_CONTROL_FOLLOW_MOUSE));
    *(u32 *)(selection+0x30) = 1; tick += 16; input_cursor(position);
    CHECK(g_los_authorized_id == 7);
    *(u32 *)(selection+0x30) = 0; tick += 16; input_cursor(position);
    CHECK(g_los_authorized_id == LOS_CURSOR_ID);
    g_los_extras_exchange = 1; missing_terrain = 1; input_cursor(position); g_los_extras_exchange = 0;
    CHECK(!g_los_overlay_work.header.active && g_los_extras_authorized_id == 0xFFFFFFFFu);
    emitted = 0; los_render_extras(batch); CHECK(!emitted);
    missing_terrain = 0; input_cursor(0); CHECK(!g_los_overlay_work.header.active);
    input_cursor(position); CHECK(g_los_authorized_id == LOS_CURSOR_ID);
    cursor[0x70] = 0; input_cursor(position);
    CHECK(!g_los_overlay_work.header.active && g_los_extras_authorized_id == 0xFFFFFFFFu);
    cursor[0x70] = 1; input_cursor(position); CHECK(g_los_authorized_id == LOS_CURSOR_ID);
    position[0] = 0.0f/0.0f; input_cursor(position); CHECK(!g_los_overlay_work.header.active);
    alt = 0; input_cursor(position); CHECK(!los_input_active());
    alt = 1; CHECK(los_input_active());
    CHECK(los_controls_state() == (LOS_CONTROL_HELD | LOS_CONTROL_MESH | LOS_CONTROL_OPTICS));
    alt = 0; los_controls_sync();
    check_alt_double_tap();
}

/* The shortened query must answer as the full one: over random relief hits, obstacles, forest and minimum ranges, a
 * point is visible exactly when the full range reaches it. And it must spare the obstacle walk where relief decides. */
static void check_query_shortcut(void)
{
    los_ground_context context;
    memset(&context,0,sizeof context);
    context.relief = context.obstacles = 1; context.kind = 2; context.range = 13000; shooter_kind = 2;
    context.eye[2] = 520;
    float endpoint[3] = {0,0,0};
    u32 rng = 12345, visible = 0, hidden = 0, spared = 0;
    float saved = terrain_distance;
    for (u32 i = 0; i < 20000; i++) {
        #define ROLL(n) ((rng = rng*1103515245u+12345u) >> 16)%(n)
        terrain_hit = ROLL(3) != 0; terrain_distance = (float)(ROLL(14000));
        minimum_range = ROLL(4) ? 0 : (float)(ROLL(6000));
        run_count = ROLL(4);
        for (u32 k = 0; k < run_count; k++) { run_lengths[k] = (float)(ROLL(4000)); run_types[k] = ROLL(3); }
        endpoint[0] = (float)(ROLL(14000));
        u8 blocked;
        float range = los_ground_test_from(&context,context.eye,endpoint,g_los_ground_offset,&blocked);
        if (minimum_range > range) range = minimum_range;
        u32 full = endpoint[0]*endpoint[0] <= (range+2)*(range+2) ? 1 : 2, before = ground_queries;
        CHECK(los_ground_classify_from(&context,context.eye,endpoint,g_los_ground_offset) == full);
        if (full == 1) visible++; else hidden++;
        spared += before == ground_queries;
    }
    CHECK(visible > 3000 && hidden > 3000 && spared > 3000);
    terrain_hit = run_count = 0; terrain_distance = saved; minimum_range = 0;
    #undef ROLL
}

/* Lattice heights outlive a sweep: the next one over the same ground asks for none, also from a few cells away, and gets
 * the same values. Another spacing or battle starts afresh. Visibility is always asked again. */
static void check_height_reuse(void)
{
    los_ground_context ground;
    CHECK(los_ground_prepare(&ground,shooter,0,LOS_MODE_SPOTTING));
    los_unit unit; los_capture_unit(&unit,shooter,ground.snapshot);
    los_overlay_frame *frame = &g_los_overlay_work;
    static float first[65*65];
    float origin[13]; memcpy(origin,ground.snapshot,sizeof origin);
    height_cost = 4;
    g_los_heights_of.step = 0;
    for (u32 sweep = 0; sweep < 4; sweep++) {
        if (sweep == 2) origin[0] += frame->header.step*3;
        if (sweep == 3) g_los_battle = (u8 *)g_los_battle+4;
        los_overlay_begin(&unit,origin,3000,64,tick,0,0,1);
        u32 inside = 0, asked = 0, queries = ground_queries;
        for (u32 i = 0; i < 65*65; i++) {
            float x, y; los_overlay_lattice(frame,i%65,i/65,&x,&y);
            if (x*x+y*y > 2900*2900) continue;   /* past the rim a second height is needed */
            long long before = counter; u32 walks = ground_queries;
            los_overlay_sample(frame,i,&ground);
            inside++; asked += counter-before-(ground_queries-walks)*10 != 0;
            if (!sweep) first[i] = frame->points[i].position[2];
            else if (sweep == 1) CHECK(frame->points[i].position[2] == first[i]);
            CHECK(los_close(frame->points[i].position[2],terrain_z(frame->points[i].position[0],frame->points[i].position[1]),.05f));
        }
        CHECK(inside > 2000 && inside-(ground_queries-queries) <= 1);   /* the eye itself needs no ray */
        CHECK(sweep == 1 ? !asked : sweep == 2 ? asked > 0 && asked < inside/8 : asked == inside);
    }
    g_los_battle = (u8 *)g_los_battle-4;
}

/* A recorded mesh is replayed until something it was made of changes, and leaves out what the camera cannot see. */
static void check_recorded_mesh(void)
{
    check_contour_islands();   /* leaves a finished frame with fill, grid and strokes on screen */
    short_indices = 0;
    emitted = 0; los_render_overlay(batch);
    u32 all = emitted, tick_before = g_los_record.tick;
    CHECK(all > 500 && g_los_record.valid && !g_los_record.overflow && g_los_record.count == all && !g_los_record.on);
    u32 built = g_los_overlay_cache_sequence;
    emitted = 0; los_render_overlay(batch);
    CHECK(emitted == all && g_los_record.tick == tick_before && g_los_overlay_cache_sequence == built);
    /* Settings apply at once. */
    g_los_overlay_grid_metres = 0; emitted = 0; los_render_overlay(batch); u32 bare = emitted;
    CHECK(bare < all && g_los_record.count == bare);
    g_los_overlay_grid_metres = 100;
    /* A camera looking elsewhere: clip x = x-5000, w = 1 puts everything far off the left edge. */
    float m[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, -5000,0,0,1};
    for (u32 i = 0; i < 16; i++) g_view_clip[i] = m[i];
    g_view_eye_set = 1; g_view_eye_tick = tick;
    emitted = 0; los_render_overlay(batch); CHECK(!emitted);
    m[0] = m[5] = .001f; m[12] = 0; for (u32 i = 0; i < 16; i++) g_view_clip[i] = m[i];
    emitted = 0; los_render_overlay(batch); CHECK(emitted == all);
    g_view_clip[12] = -5000; g_view_eye_tick = tick-1000;   /* an old camera hides nothing */
    emitted = 0; los_render_overlay(batch); CHECK(emitted == all);
    g_view_eye_set = 0;
    /* A fault left a recording open: the next frame's other quads still reach the screen. */
    g_los_record.on = g_los_grid_joining = 1; g_los_record.valid = 0;
    CHECK(los_render_enter() && !g_los_record.on && !g_los_grid_joining); g_los_overlay_render_busy = 0;
    emitted = 0; los_render_overlay(batch); CHECK(emitted == all);
}

/* Joining: pieces in any order become one line while its chord stays by the joints, and never bridge a gap. */
static u32 joined; static float joined_length, joined_from[64][2], joined_to[64][2];
static int joined_line(void *b, const los_overlay_frame *f, u32 axis, float c, const float *from, const float *to, u32 *quads)
{
    (void)b; (void)f; (void)quads;
    CHECK(axis == 0 && c == 300 && joined < 64);
    memcpy(joined_from[joined],from,8); memcpy(joined_to[joined],to,8);
    joined++; joined_length += to[0]-from[0]; return 1;
}
static void check_grid_joining(void)
{
    los_overlay_header h;
    memset(&h,0,sizeof h);
    h.radius = 4000; h.origin[0] = h.origin[1] = 0;
    static const float bends[4] = {0,3,30,400};   /* how far every other joint dips */
    for (u32 test = 0; test < 5; test++) {
        los_grid_begin(&h,100); joined = 0; joined_length = 0;
        for (u32 i = 0; i < 40; i++) {
            u32 k = i*17%40;   /* shuffled; test 4 leaves a hole */
            if (test == 4 && k == 20) continue;
            los_overlay_point p[2];
            for (u32 e = 0; e < 2; e++) {
                p[e].position[0] = 300; p[e].position[1] = -2000+(float)(k+e)*100;
                p[e].position[2] = (k+e)&1 ? 1000-bends[test%4] : 1000;
            }
            CHECK(los_grid_add(0,3,&p[i&1],&p[!(i&1)]));
        }
        u32 quads = 0;
        CHECK(los_grid_flush(0,0,joined_line,&quads) && !g_los_grid.count);
        CHECK(los_close(joined_length,test == 4 ? 3900 : 4000,.1f));
        CHECK(test < 3 ? joined <= 2 : test == 3 ? joined > 20 : joined == 2);
        for (u32 i = 0; test < 3 && i < joined; i++)
            for (float t = joined_from[i][0]; t <= joined_to[i][0]+.01f; t += 100) {
                float z = joined_from[i][1]+(joined_to[i][1]-joined_from[i][1])*(t-joined_from[i][0])/(joined_to[i][0]-joined_from[i][0]);
                int odd = (int)((t+2000)/100+.5f) & 1;
                float ground_z = odd ? 1000-bends[test] : 1000;
                CHECK(z >= ground_z-LOS_GRID_UNDER-.01f && z <= ground_z+LOS_GRID_OVER+.01f);
            }
    }
}

static int los_test_main(void)
{
    g_los_overlay = alt = 1;
    g_los_stealth_distance_scale = &stealth_distance_scale;
    *(u32 *)(shooter+0x140) = (u32)visibility_module;
    *(float *)(visibility_module+0x24) = 2*stealth_distance_scale;
    *(float *)(optics+0x30) = 80;
    *(float *)(optics+0x34) = 120;
    g_los_distance_multiplier = &distance_multiplier;
    g_los_overlay_minimum_range = &minimum_range;
    g_los_key_state = key_state; g_los_frequency = 1000000;
    g_los_battle = world;   /* any battle */
    check_battle_only();
    g_los_terrain_manager = &manager;
    g_los_order_state = &order_state_slot;
    *(u32 *)(world+0x64) = (u32)viewing_player;
    visibility_module[0x28] = 2;
    *(u32 *)(shooter+0xE4) = (u32)shooter_spatial;
    *(u32 *)(shooter_spatial+4) = (u32)descriptor;
    *(u32 *)(cursor+0x3C) = (u32)selection;
    batch[0] = (u32)mesh_vtable;
    mesh_vtable[0] = (u32)overlay_allocate; mesh_vtable[2] = (u32)overlay_commit;

    check_progressive_order();
    counter_step = 0; height_cost = 4; minimum_range = 0; missing_terrain = 0;
    distance_multiplier = 1; g_los_overlay_cells = 128;
    *(u32 *)(shooter+0x20) = 7; *(u32 *)(shooter_spatial+0xE4) = 2;
    memset(shooter_spatial+0x30,0,12); *(float *)(shooter_spatial+0x7C) = 0;
    *(float *)(descriptor+0x3C) = 520;
    module_tables[0] = (u32)table; table[0] = (u32)table_vtable;
    table_vtable[0x3C/4] = (u32)ground_table; optics_array[7] = (u32)optics;
    *(u32 *)(module_descriptor+0x1A4) = 4096;
    g_module_keys = &module_descriptor_ptr; g_module_tables = module_tables;
    g_los_snapshot = ground_snapshot; g_los_ground_range = ground_range;
    g_los_kind = ground_kind; g_los_altitude = ground_altitude;
    g_los_relief_enabled = &relief_enabled; g_los_obstacles_enabled = &obstacles_enabled;
    g_los_cells_manager = g_los_types_manager = &manager;
    g_los_terrain = ground_terrain; g_los_cells = ground_cells; g_los_walk = ground_walk;
    g_los_type = ground_type; g_los_type_blocks = ground_blocks; g_los_forest_cost = ground_forest;
    g_los_map_add = ground_map_add; g_los_map_cleanup = ground_map_cleanup;
    g_los_vector_free = ground_free; g_los_allocator = ground_allocator; g_los_allocator_free = ground_allocator_free;
    check_extra_features();
    check_supply_radius();
    check_garrison();
    los_ground_context context;
    CHECK(los_ground_prepare(&context,shooter,0,LOS_MODE_SPOTTING) && context.range == 13000 && context.eye[2] == 520);
    float endpoint[3] = {1000,0,0}, offset[3] = {0,0,520}; u8 blocked;
    CHECK(los_ground_test_from(&context,context.eye,endpoint,offset,&blocked) == 13000 && !blocked);
    context.obstacles = 0; terrain_hit = 1;
    u32 prior_queries = ground_queries;
    CHECK(los_ground_test_from(&context,context.eye,endpoint,offset,&blocked) == 13000 && !blocked && ground_queries == prior_queries);
    context.obstacles = 1; terrain_hit = 0;
    /* Hills cap the range and set blocked. Without relief checks they do neither. */
    terrain_hit = 1;
    CHECK(los_ground_test_from(&context,context.eye,endpoint,offset,&blocked) == 100 && blocked);
    context.relief = relief_enabled = 0;
    CHECK(los_ground_test_from(&context,context.eye,endpoint,offset,&blocked) == 13000 && !blocked);
    context.relief = relief_enabled = 1; terrain_hit = 0;
    /* A town between clear stretches blocks at its entry. Cover at the two ends
     * is allowed, just as AEDB90 and B3BCCE..B3BCDB prescribe. */
    run_count = 3; run_lengths[0] = 30; run_lengths[1] = 40; run_lengths[2] = 50;
    run_types[0] = 0; run_types[1] = 1; run_types[2] = 0; terrain_types[1][0x56] = 1;
    CHECK(los_ground_test_from(&context,context.eye,endpoint,offset,&blocked) == 30 && blocked);
    run_types[0] = 1; run_types[1] = 0; run_types[2] = 1;
    CHECK(los_ground_test_from(&context,context.eye,endpoint,offset,&blocked) == 13000 && !blocked);
    /* Forest cost aggregates repeated types, independently of hard blockage. */
    terrain_types[1][0x55] = 1; *(float *)(terrain_types[1]+0xC) = 2;
    CHECK(los_ground_test_from(&context,context.eye,endpoint,offset,&blocked) == 12840 && !blocked);
    minimum_range = 12900;
    CHECK(los_ground_test_from(&context,context.eye,endpoint,offset,&blocked) == 12900 && !blocked); minimum_range = 0;
    use_heap_vectors = 1;
    los_ground_test_from(&context,context.eye,endpoint,offset,&blocked);
    CHECK(frees == 5 && allocator_frees == 1); use_heap_vectors = 0;
    *(u32 *)(shooter_spatial+0xE4) = shooter_kind = 4;
    CHECK(los_ground_prepare(&context,shooter,0,LOS_MODE_SPOTTING) && context.forest == 0.75f);
    CHECK(los_ground_test_from(&context,context.eye,endpoint,offset,&blocked) == 12840);
    *(u32 *)(shooter_spatial+0xE4) = 5; CHECK(!los_ground_prepare(&context,shooter,0,LOS_MODE_SPOTTING));
    *(u32 *)(shooter_spatial+0xE4) = shooter_kind = 2;
    optics_array[7] = 0; CHECK(!los_ground_prepare(&context,shooter,0,LOS_MODE_SPOTTING)); optics_array[7] = (u32)optics;
    optics_range = 0; CHECK(!los_ground_prepare(&context,shooter,0,LOS_MODE_SPOTTING)); optics_range = 13000;
    optics_range = 0; minimum_range = 200;
    CHECK(los_ground_prepare(&context,shooter,0,LOS_MODE_SPOTTING) && context.range == 200);
    optics_range = 13000; minimum_range = 0;
    run_count = 0; terrain_types[1][0x55] = terrain_types[1][0x56] = 0;
    *(float *)(shooter_spatial+0x38) = terrain_z(0,0);
    /* Normal cursor, no game LOS call, no target object, and continuous movement. */
    orig_cursor_feedback = normal_cursor; cursor[0x70] = 1;
    static u32 selected_data[1]; selected_data[0] = (u32)shooter;
    *(u32 *)(selection+0x2C) = (u32)selected_data; *(u32 *)(selection+0x30) = 1;
    los_overlay_clear(); g_los_motion_id = 0xFFFFFFFFu;
    u32 first_complete = 0, published_id = 0;
    for (u32 i = 0; i < 200; i++) {
        *(float *)(shooter_spatial+0x30) += 1; /* .038m per update: accumulated motion must be detected. */
        update_cursor();
        if (g_los_overlay_work.header.complete) first_complete++;
        if (g_los_overlay_published.header.active && g_los_overlay_published.header.next > los_overlay_decoration_points(&g_los_overlay_published)) published_id = g_los_overlay_published.header.shooter_id;
    }
    CHECK(first_complete > 1 && published_id == 7 && g_los_overlay_work.header.cells == 128 &&
          g_los_overlay_work.header.adaptive && forward_calls >= 200);
    CHECK(g_los_overlay_work.header.origin[0] > 50 && ground_queries > 1000);
    /* Stop: sample the full configured grid, retaining geometry while it fills. */
    u32 resumed = 0;
    for (u32 i = 0; i < 700 && (i < 30 || !g_los_overlay_work.header.complete); i++) {
        u32 started = g_los_overlay_work.header.started_tick, was_adaptive = g_los_overlay_work.header.adaptive;
        update_cursor(); CHECK(g_los_overlay_published.header.active);
        if (was_adaptive && g_los_overlay_work.header.incremental) {
            resumed++;
            CHECK(g_los_overlay_work.header.started_tick == started);
        }
    }
    CHECK(resumed == 1);
    CHECK(g_los_overlay_work.header.cells == 128 && g_los_overlay_work.header.complete &&
          !g_los_overlay_work.header.adaptive);
    CHECK(los_close(g_los_overlay_work.header.origin[0],200,0.1f));
    check_stationary_refresh();
    check_obstacle_watch();
    check_render_races();
    check_firing_rings();
    check_mesh_off();
    alt = 0; update_cursor(); CHECK(!g_los_overlay_published.header.active);
    /* A stack's feedback samples the mouse (cursor+0C) for the cursor observer. */
    alt = 1; update_cursor(); *(u32 *)(selection+0x30) = 2;
    update_cursor(); CHECK(g_los_authorized_id == LOS_CURSOR_ID &&
                           g_los_overlay_work.header.shooter_id == LOS_CURSOR_ID);
    *(u32 *)(selection+0x30) = 1;
    optics_array[8] = (u32)optics; *(u32 *)(shooter+0x20) = 8; update_cursor();
    CHECK(g_los_overlay_published.header.shooter_id == 8 && g_los_overlay_published.header.next == 0);
    *(u32 *)(shooter+0x20) = 7; update_cursor();
    /* Independent task is registered once, renders without Fire Pos. target gfx,
     * and is destroyed before its proxy is freed. */
    orig_los_proxy_update = proxy_update; orig_los_proxy_destroy = proxy_destroy;
    g_los_task_allocate = task_allocate; g_los_task_construct = task_construct;
    g_los_task_register = task_register; g_los_task_destroy = task_destroy; g_los_task_manager = &task_manager;
    g_los_task_reschedule = task_reschedule;
    *(u32 *)(proxy+0x98) = (u32)task_resources; *(u32 *)(task_resources+0x10) = (u32)task_resource;
    *(u32 *)(task_resource+0x2C) = (u32)batch;
    hk_los_proxy_update(proxy); hk_los_proxy_update(proxy);
    CHECK(tasks_registered == 1 && tasks_allocated == 1 && proxy_updates == 2);
    /* First callbacks usually run before Alt is pressed. They must stay scheduled. */
    alt = 0; emitted = 0;
    dispatch_task(tasks[0]); dispatch_task(tasks[0]);
    CHECK(task_callbacks == 2 && tasks_rescheduled == 2 && emitted == 0);
    alt = 1;
    for (u32 i = 0; i < 700 && !g_los_overlay_work.header.complete; i++) update_cursor();
    emitted = 0; dispatch_task(tasks[0]); CHECK(emitted >= LOS_OVERLAY_RING && task_callbacks == 3);
    alt = 0; u32 prior_emitted = emitted; dispatch_task(tasks[0]); CHECK(emitted == prior_emitted);
    alt = 1; dispatch_task(tasks[0]); CHECK(emitted > prior_emitted && task_callbacks == 5);
    CHECK(hk_los_proxy_destroy(proxy,5) == proxy && proxy_destroys == 1 && tasks_removed == 1);
    dispatch_task(tasks[0]); CHECK(task_callbacks == 5 && !tasks_pending[0]);
    hk_los_proxy_update(proxy); CHECK(tasks_registered == 2); hk_los_proxy_destroy(proxy,5);
    CHECK(tasks_removed == 2 && !g_los_overlay_worker && !g_los_overlay_render_busy);
    check_whole_level_refinement();
    check_mesh_reduction();
    /* Stock tactical conversion and radius still use live optics. */
    distance_multiplier = .35f; optics_range = 260000;
    CHECK(los_close(optics_range/los_units_per_metre(),3500,.01f));
    alt = 1; g_los_overlay_cells = 64;
    los_overlay_clear(); update_cursor();
    CHECK(los_close(g_los_overlay_work.header.radius,LOS_DETECTION_CALIBRATION*207792.203f,1));
    optics_range = 312000; update_cursor();
    CHECK(los_close(g_los_overlay_work.header.radius,LOS_DETECTION_CALIBRATION*207792.203f,1));
    distance_multiplier = 0; update_cursor(); CHECK(!g_los_overlay_published.header.active);
    distance_multiplier = 1; optics_range = 13000;
    /* Query budget remains bounded when terrain calls become expensive. */
    height_cost = 400; g_los_overlay_budget = 1000; los_overlay_clear(); update_cursor();
    CHECK(g_los_overlay_work.header.next < 4);
    height_cost = 4; g_los_overlay_budget = 3000;
    los_overlay_clear(); missing_terrain = 1; update_cursor();
    for (u32 i=0;i<20 && !g_los_overlay_work.header.complete;i++) update_cursor();
    for (u32 i=0;i<los_overlay_point_count(&g_los_overlay_work);i++)
        CHECK(g_los_overlay_work.points[i].state == 3 || g_los_overlay_work.points[i].state == 4);
    missing_terrain = 0; los_overlay_clear(); update_cursor();
    for (u32 i=0;i<100 && !g_los_overlay_work.header.complete;i++) update_cursor();
    CHECK(g_los_overlay_work.header.complete);
    /* Render bounds, both index formats, missing allocations and stale suppression. */
    for (short_indices=0;short_indices<2;short_indices++) {
        emitted=0; los_render_overlay(batch); CHECK(emitted >= LOS_OVERLAY_RING);
    }
    /* A busy exchange (the producer mid-copy) draws this thread's previous copy
     * instead of nothing, and never releases the producer's lock. */
    u32 drawn=emitted;
    g_los_overlay_exchange=1; emitted=0; los_render_overlay(batch);
    CHECK(emitted==drawn && g_los_overlay_exchange==1);
    g_los_overlay_exchange=0;
    u32 prior_allocations=allocations;
    missing_vertices=1; los_render_overlay(batch); CHECK(allocations==prior_allocations+1);
    missing_vertices=0; excessive_base=1; los_render_overlay(batch); CHECK(allocations==prior_allocations+2);
    excessive_base=0;
    tick+=2001; prior_allocations=allocations; los_render_overlay(batch); CHECK(allocations==prior_allocations);

    /* Full-density producer and renderer, checked against a separate visibility oracle. */
    endpoint_oracle = 1; terrain_types[2][0x55] = 1; *(float *)(terrain_types[2]+0xC) = 1;
    g_los_overlay_cells = 512; los_overlay_clear(); update_cursor();
    for (u32 i=0;i<3000 && !g_los_overlay_work.header.complete;i++) update_cursor();
    CHECK(g_los_overlay_work.header.complete && g_los_overlay_published.header.complete);
    u32 visible=0, hidden=0, outside=0;
    const los_overlay_frame *frame = &g_los_overlay_work;
    for (u32 i=0;i<los_overlay_point_count(frame);i++) {
        const los_overlay_point *point = &frame->points[i];
        if (point->state == 3 || point->state == 4) continue;
        /* Guard-band points outside the radius take the rim's visibility. */
        float target[3] = {point->position[0],point->position[1],point->position[2]};
        float rx = target[0]-frame->header.origin[0], ry = target[1]-frame->header.origin[1];
        float rim = rx*rx+ry*ry, radius = frame->header.radius;
        if (rim > radius*radius) {
            float length; __asm__("sqrtss %1, %0" : "=x"(length) : "x"(rim));
            target[0] = frame->header.origin[0]+rx*(radius*.99999988f/length);
            target[1] = frame->header.origin[1]+ry*(radius*.99999988f/length);
            target[2] = terrain_z(target[0],target[1]);
            outside++;
        }
        float squared=0;
        for (u32 axis=0;axis<3;axis++) {
            float d=target[axis]+g_los_ground_offset[axis]-frame->header.eye[axis];
            squared+=d*d;
        }
        float range=oracle_hidden(target[0],target[1]) ? 2 : optics_range+2;
        CHECK((point->state==1) == (squared<=range*range));
        visible+=point->state==1; hidden+=point->state==2;
    }
    CHECK(visible && hidden && outside); /* The guard band samples real rim terrain. */
    short_indices=1; emitted=0; los_render_overlay(batch);
    CHECK(emitted>LOS_OVERLAY_RING && allocations==commits);
    check_adaptive_boundaries();
    check_fast_motion();
    check_identification();
    check_detection_modes();
    check_transition_refinement();
    check_coarse_transitions();
    check_dense_continuation();
    check_moving_ring_outline();
    check_terrain_reuse_and_profile();
    check_contour_clipping();
    check_transition_capacity();
    check_world_lattice_and_grid();
    check_contour_islands();
    check_recorded_mesh();
    check_grid_joining();
    check_height_reuse();
    check_query_shortcut();

    /* Garrison changes refresh a stationary squad immediately, and the sweep
     * owns its coordinates after the engine vector has been released. */
    hold_mode(1); los_overlay_clear(); g_los_motion_id = 0xFFFFFFFFu;
    *(u32 *)(viewing_player+0x5C) = 0; visibility_module[0x28] = 2;
    cursor[0x70] = 1; *(u32 *)(selection+0x30) = 1;
    g_los_overlay_cells = 64;
    update_cursor();
    CHECK(g_los_overlay_work.header.active && !g_los_sweep_garrison.count);
    *(u32 *)(module_descriptor+0x1A4) = 1;
    district_array[7] = (u32)district_link; *(u32 *)(district_link+0x10) = 42;
    update_cursor();
    CHECK(g_los_sweep_garrison.count == 2 && g_los_overlay_work.header.adaptive);
    CHECK(g_los_overlay_work.header.started_tick == tick);
    float old_eye = g_los_sweep_garrison.eye[1][0];
    district_points[1][0] += 10;
    CHECK(g_los_sweep_garrison.eye[1][0] == old_eye);
    update_cursor();
    CHECK(g_los_sweep_garrison.eye[1][0] == old_eye+10 && g_los_overlay_work.header.started_tick == tick);
    *(u32 *)(district_link+0x10) = 0xFFFFFFFFu;
    update_cursor();
    CHECK(!g_los_sweep_garrison.count && g_los_overlay_work.header.started_tick == tick);
    *(u32 *)(module_descriptor+0x1A4) = 4096; district_points[1][0] = 100;

    check_cursor_and_mesh();

    if (failed) { printf("LOS regression tests FAILED at line %d\n",failed); return 1; }
    puts("LOS regression tests passed"); return 0;
}

/* Engine vectors round-trip stack addresses
 * through u32 fields. Give this harness a real below-4GB stack, avoiding changes
 * to production layouts or pointer-reconstruction shortcuts in the mocks. */
static ucontext_t host_context, test_context;
static int test_result;
static void on_test_stack(void) { test_result = los_test_main(); }
int main(void)
{
    void *stack = mmap(0,1024*1024,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_32BIT,-1,0);
    if (stack == MAP_FAILED || (unsigned long)stack+1024*1024 > 0x100000000UL) return 2;
    getcontext(&test_context);
    test_context.uc_stack.ss_sp = stack; test_context.uc_stack.ss_size = 1024*1024;
    test_context.uc_link = &host_context;
    makecontext(&test_context,on_test_stack,0);
    swapcontext(&host_context,&test_context);
    munmap(stack,1024*1024);
    return test_result;
}
