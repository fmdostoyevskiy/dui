/* Current LOS query, producer, mesh and owned-task regression tests.
 * Engine/Win32 calls are mocked; this does not prove the Windows ABI or game layouts. */
#define _GNU_SOURCE
#include <sys/mman.h>
#include <ucontext.h>
#include <pthread.h>
#include <semaphore.h>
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
static void *manager = world, *no_floor;   /* no_floor: no border known */
static void *memset(void *d,int c,u32 n) { u8 *p=d; while(n--) *p++=(u8)c; return d; }
static void *memcpy(void *d,const void *s,u32 n) { u8 *p=d; const u8 *q=s; while(n--) *p++=*q++; return d; }
static int memcmp(const void *a,const void *b,u32 n) { const u8 *p=a,*q=b; for (; n--; p++,q++) if (*p!=*q) return *p-*q; return 0; }
static char logged[16384]; static u32 logged_length;   /* what the mod wrote to its log, newest run of checks */
static void log_s(const char *s) { for (; *s && logged_length < sizeof logged-1; s++) logged[logged_length++] = *s; logged[logged_length] = 0; }
static void log_hex(const char *s,u32 v) { (void)s; (void)v; }
#define IMAGE_LO 0x00400000u
#define IMAGE_HI 0x08000000u   /* this program stands in for the image, and is larger */
static int heap_ptr(const void *p) { return (u32)p >= 0x10000; }
/* The game's class tables lie in its image and are no heap_ptr there. Only the marked one is told apart here: this
 * program's own data lies at the same addresses as the game's image. */
static const void *image_table;
static int mapped_ptr(const void *p, u32 n) { (void)n; return heap_ptr(p) && p != image_table; }
static int probe_copy(void *dst, const void *src, u32 n) { if (!heap_ptr(src)) return 0; memcpy(dst,src,n); return 1; }
static int probe_readable(const void *p, u32 n) { (void)n; return heap_ptr(p); }
static u32 WINAPI GetTickCount(void) { return tick; }
static BOOL WINAPI QueryPerformanceCounter(long long *out) { *out=counter; counter+=counter_step; return 1; }
static BOOL WINAPI QueryPerformanceFrequency(long long *out) { *out=1000000; return 1; }
static void *WINAPI VirtualAlloc(void *at,u32 n,u32 kind,u32 protect)
{ (void)at; (void)kind; (void)protect; void *p = mmap(0,n,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_32BIT,-1,0); return p == MAP_FAILED ? 0 : p; }
static BOOL WINAPI VirtualFree(void *p,u32 n,u32 kind) { (void)p; (void)n; (void)kind; return 1; }
/* Real threads, but only for the test that asks for them: everything else runs without. */
static int mock_threads, mock_started;
static sem_t mock_wake;
static struct { u32 (WINAPI *run)(void *); void *with; } mock_thread[8];
static void *mock_thread_run(void *at) { mock_thread[(unsigned long)at].run(mock_thread[(unsigned long)at].with); return 0; }
static HANDLE WINAPI CreateThread(void *a,u32 stack,u32 (WINAPI *run)(void *),void *with,u32 flags,u32 *id)
{
    (void)a; (void)stack; (void)flags; (void)id;
    if (mock_started >= mock_threads) return 0;
    mock_thread[mock_started].run = run; mock_thread[mock_started].with = with;
    pthread_t thread;
    if (pthread_create(&thread,0,mock_thread_run,(void *)(unsigned long)mock_started)) return 0;
    mock_started++;
    return (HANDLE)1;
}
static BOOL WINAPI SetThreadPriority(HANDLE h,int p) { (void)h; (void)p; return 1; }
static BOOL WINAPI CloseHandle(HANDLE h) { (void)h; return 1; }
static HANDLE WINAPI CreateSemaphoreA(void *a,int first,int most,const char *name) { (void)a; (void)most; (void)name; sem_init(&mock_wake,0,(unsigned)first); return &mock_wake; }
static BOOL WINAPI ReleaseSemaphore(HANDLE h,int n,int *before) { (void)before; while (n--) sem_post(h); return 1; }
static u32 WINAPI WaitForSingleObject(HANDLE h,u32 ms) { (void)ms; while (sem_wait(h)) {} return 0; }
static void WINAPI GetSystemInfo(void *out) { ((u32 *)out)[5] = 16; }
static HANDLE WINAPI GetModuleHandleA(const char *s) { (void)s; return 0; }
static void *WINAPI GetProcAddress(HANDLE h,const char *s) { (void)h; (void)s; return 0; }
#include "patch-stub.h"
typedef struct { u32 at, n, hash; } wg_fingerprint;
static int images_match(const wg_fingerprint *guards, u32 n) { (void)guards; (void)n; return 0; }
static int g_los_overlay;
static u32 g_los_overlay_cells=512, g_los_overlay_budget=3000, g_los_overlay_opacity=100, g_los_overlay_grid_metres=100;
static int g_los_profile, g_los_check, g_los_sweep, g_los_alt_double_tap;
static int g_artillery;
static u32 g_salvo_text_size = 100, g_salvo_text_scaling = 100;
static int g_orders, g_orders_always, g_orders_incoming;
static u32 g_orders_always_opacity = 100;
#define WG_HOST_NOGUARD   /* guards run their body once: the asm is i386 (tests/crash-log.c covers it) */
#include "lib/fault_guard.h"
#include "modules/los/los.h"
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
static struct { u32 before; gd_mesh_vertex v[256]; u32 after; } vertices;
static struct { u32 before; u32 v[384]; u32 after; } indices;
static u32 batch[1], mesh_vtable[3], short_indices, allocated_quads, allocated_vertices, copied_vertices, allocations, commits, emitted;
static int missing_vertices, excessive_base;
static int capture_contours;
static float ring_slack; /* fast sweeps interpolate ring heights between 60 sampled angles */
static u32 contour_pixels[512*512];
static void capture_triangle(const gd_mesh_vertex *, const gd_mesh_vertex *, const gd_mesh_vertex *);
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
        world_overlay_point *p = &frame->points[y*513+x];
        p->state = 2; p->position[0] = (float)x; p->position[1] = (float)y;
        p->position[2] = terrain_z((float)x,(float)y);
    }
    los_overlay_cache_mesh(&g_los_render_build,frame);
    CHECK(g_los_render_build.patches == 32*32); /* 256 flat fine faces become one. */
    u32 island = 4*513+4;
    frame->points[island].state = 1;
    los_overlay_cache_mesh(&g_los_render_build,frame); CHECK(g_los_render_build.patches > 32*32);
    frame->points[island].state = 2;
    frame->points[island].position[2] += 100;
    los_overlay_cache_mesh(&g_los_render_build,frame); CHECK(g_los_render_build.patches > 32*32); /* Preserve a ridge. */
    frame->points[island].position[2] -= 100;
    for (u32 i = 0; i < LOS_OVERLAY_MAX_POINTS; i++) frame->points[i].state = 1;
    los_overlay_cache_mesh(&g_los_render_build,frame); CHECK(!g_los_render_build.patches);
    frame->points[island].state = 2;
    los_overlay_cache_mesh(&g_los_render_build,frame); CHECK(g_los_render_build.patches == 4); /* Hidden interior, clear corners. */
    frame->points[island].state = 3;
    los_overlay_cache_mesh(&g_los_render_build,frame); CHECK(!g_los_render_build.patches);
    /* Only coarse samples available: display a preview instead of waiting for fine samples. */
    for (u32 i = 0; i < LOS_OVERLAY_MAX_POINTS; i++) frame->points[i].state = 0;
    const u32 corners[4] = {0,16,16*513,16*513+16};
    frame->header.next = los_overlay_decoration_points(frame)+33*33;
    for (u32 i = 0; i < 4; i++) frame->points[corners[i]].state = 2;
    los_overlay_cache_mesh(&g_los_render_build,frame); CHECK(g_los_render_build.patches == 1);
    frame->points[island].state = 3;
    los_overlay_cache_mesh(&g_los_render_build,frame); CHECK(!g_los_render_build.patches);
    frame->header.next = los_overlay_decoration_points(frame)+513*513;
    /* Worst case: every cell crosses a visibility boundary, plus a full ring. */
    for (u32 y = 0; y <= 512; y++) for (u32 x = 0; x <= 512; x++)
        frame->points[y*513+x].state = (x+y)%2 ? 1 : 2;
    for (u32 i = 0; i < los_overlay_ring_points(frame); i++) frame->ring[i].state = 1;
    los_overlay_cache_mesh(&g_los_render_build,frame); CHECK(g_los_render_build.patches == 512*512);
    for (u32 i = 0; i < g_los_render_build.patches; i++) {
        const los_overlay_quad *p = &g_los_render_build.patch[i];
        CHECK(p->a < LOS_OVERLAY_MAX_POINTS+los_overlay_ring_points(frame) && p->b < LOS_OVERLAY_MAX_POINTS+los_overlay_ring_points(frame) &&
              p->c < LOS_OVERLAY_MAX_POINTS+los_overlay_ring_points(frame) && p->d < LOS_OVERLAY_MAX_POINTS+los_overlay_ring_points(frame));
    }
}

static void THISCALL overlay_allocate(void *b, gd_mesh_allocation *out, u32 v, u32 n, u32 a, u32 c)
{
    /* Four corners a quad, or fewer where a layer's neighbours share them. */
    CHECK(b == batch && v && v <= 256 && n && n <= 384 && n % 6 == 0 && v <= n/6*4 && !a && !c);
    allocated_quads = n/6; allocated_vertices = v; copied_vertices += v; allocations++;
    memset(&vertices,0xCC,sizeof vertices); memset(&indices,0xCC,sizeof indices);
    vertices.before = vertices.after = 0x12345678; indices.before = indices.after = 0x87654321;
    out->vertices = missing_vertices ? 0 : (u32)vertices.v;
    out->indices = (u32)indices.v; out->short_indices = short_indices;
    out->base_vertex = excessive_base ? 65535 : 100; out->handle = 123;
}
static int fading;           /* the moving picture, or a mesh on its way: any strength of its colours */
static int soft_measure; static float soft_area, soft_low[2], soft_high[2], soft_far; static u32 soft_wrong;   /* soft_far: from 0,0 */
static int ground_measure; static float ground_off[2];       /* how far under and over the picture's ground corners lie */
static void measure_ground(const gd_mesh_vertex *v);
static int viewed;           /* there is a camera: lines are drawn nearer to it, with clear edges */
static int drawn_on_map;     /* the stand-in map is hilly: a vertex between its points is only near the ground there */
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
        CHECK(n >= 100 && n < 100 + allocated_vertices);
    }
    u32 index_words = allocated_quads * (short_indices ? 3 : 6);
    if (index_words < 384) CHECK(indices.v[index_words] == 0xCCCCCCCC);
    for (u32 i = 0; i < allocated_vertices; i++) {
        const gd_mesh_vertex *v = &vertices.v[i];
        u32 rgb = v->colour & 0xFFFFFF;
        int weapon = rgb == 0xFFFFFF || rgb == 0xBABABA || rgb == 0x878787 || rgb == 0xD6D6D6 || rgb == 0xCDD700;
        int caption = rgb == 0xFF5454 || rgb == 0xFFA845 || rgb == 0x7FFF75 || rgb == 0x75FFFF ||
                      (weapon && rgb != 0xCDD700);
        float height = terrain_z(v->position[0],v->position[1]);
        int grid = v->colour == 0xA0FFFFFF || v->colour == 0x50FFFFFF;
        CHECK(viewed ? world_close(v->position[2],height+32,height*.003f) : drawn_on_map ? v->position[2] > 2400 && v->position[2] < 6700 :
              world_close(v->position[2],height+26,.02f+ring_slack) ||
              (v->colour == 0xFFFFFFFF && world_close(v->position[2],height+39,world_units_per_metre()*.02f+.02f)) ||
              (grid && world_close(v->position[2],height+32,world_units_per_metre()*.02f+.02f)) ||
              (caption && world_close(v->position[2],height+52,.02f)) ||
              /* Cursor observer marker: white dot and dark rim, lifted like the captions. */
              ((v->colour == 0xFFFAFFFF || v->colour == 0xB3222426) && world_close(v->position[2],height+52,.02f)));
        CHECK(v->u == 13000 && v->v == 0.5f && !v->extrude[0] && !v->extrude[1]);
        CHECK(fading || (viewed && rgb == 0xFFFFFF) || (weapon && (v->colour >> 24) == 255) ||
              (caption && (v->colour >> 24)%17 == 0) || v->colour == 0xB3222426 ||
              v->colour == 0xFFFFFFFF || v->colour == 0xFFFAFFFF || grid || v->colour == 0x30FFFFFF || v->colour == 0x18FFFFFF);
    }
    if (capture_contours) for (u32 i = 0; i < allocated_quads; i++) {
        const gd_mesh_vertex *v[6];
        for (u32 k = 0; k < 6; k++) v[k] = &vertices.v[(short_indices ? ((unsigned short *)indices.v)[i*6+k] : indices.v[i*6+k])-100];
        capture_triangle(v[0],v[1],v[2]); capture_triangle(v[3],v[4],v[5]);
    }
    if (ground_measure) for (u32 i = 0; i < allocated_vertices; i++) measure_ground(&vertices.v[i]);
    if (soft_measure) for (u32 i = 0; i < allocated_quads*2; i++) {
        const gd_mesh_vertex *v[3];
        for (u32 k = 0; k < 3; k++) {
            v[k] = &vertices.v[(short_indices ? ((unsigned short *)indices.v)[i*3+k] : indices.v[i*3+k])-100];
            for (u32 a = 0; a < 2; a++) {
                if (v[k]->position[a] < soft_low[a]) soft_low[a] = v[k]->position[a];
                if (v[k]->position[a] > soft_high[a]) soft_high[a] = v[k]->position[a];
            }
            float away = wg_sqrt(v[k]->position[0]*v[k]->position[0]+v[k]->position[1]*v[k]->position[1]);
            if (away > soft_far) soft_far = away;
        }
        float twice = (v[1]->position[0]-v[0]->position[0])*(v[2]->position[1]-v[0]->position[1])-
                      (v[1]->position[1]-v[0]->position[1])*(v[2]->position[0]-v[0]->position[0]);
        soft_wrong += twice > .01f;
        soft_area -= twice*.5f*(float)((v[0]->colour >> 24)+(v[1]->colour >> 24)+(v[2]->colour >> 24))/3/48;
    }
    if (allocated_vertices < 256) CHECK(vertices.v[allocated_vertices].colour == 0xCCCCCCCC);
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

static float triangle_area(const gd_mesh_vertex *a, const gd_mesh_vertex *b, const gd_mesh_vertex *c)
{
    return ((b->position[0]-a->position[0])*(c->position[1]-a->position[1])-
            (b->position[1]-a->position[1])*(c->position[0]-a->position[0]))*.5f;
}

static int triangle_contains(const gd_mesh_vertex *a, const gd_mesh_vertex *b,
                              const gd_mesh_vertex *c, float x, float y)
{
    float area = triangle_area(a,b,c);
    if (area > -.000001f && area < .000001f) return 0;
    const gd_mesh_vertex *p[3] = {a,b,c};
    for (u32 i = 0; i < 3; i++) {
        const float *v = p[i]->position, *w = p[(i+1)%3]->position;
        float side = (w[0]-v[0])*(y-v[1])-(w[1]-v[1])*(x-v[0]);
        if ((area < 0 && side > .000001f) || (area > 0 && side < -.000001f)) return 0;
    }
    return 1;
}

/* Orthographic diagnostic image from the production mesh submission buffers.
 * It verifies topology, not the game's camera, depth or material/shader output. */
static void capture_triangle(const gd_mesh_vertex *a, const gd_mesh_vertex *b, const gd_mesh_vertex *c)
{
    const gd_mesh_vertex *v[3] = {a,b,c};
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

/* What the builder puts into a layer, as the quads a batch would get. */
#define FRONT g_los_sets[g_los_set.front]
static u32 set_quads(const los_record_set *set) { return set->layer[0].quads+set->layer[1].quads+set->layer[2].quads; }
static los_layer probe_layer;
static los_layer *probe_begin(void)
{
    static los_record_point point[1024]; static u8 quad[256][4]; static los_record_chunk chunk[8];
    probe_layer.point = point; probe_layer.quad = quad; probe_layer.chunk = chunk;
    probe_layer.point_room = 1024; probe_layer.quad_room = 256; probe_layer.chunk_room = 8;
    probe_layer.opacity = g_los_overlay_opacity; probe_layer.metres = g_los_overlay_grid_metres; probe_layer.grid = 0;
    los_layer_empty(&probe_layer);
    return &probe_layer;
}
static int probe_end(int built, u32 *quads)
{
    CHECK(probe_layer.quads <= 64);
    for (u32 c = 0; c < probe_layer.chunks; c++) for (u32 i = 0; i < probe_layer.chunk[c].quads; i++) for (u32 k = 0; k < 4; k++) {
        const float *p = probe_layer.point[probe_layer.chunk[c].point+probe_layer.quad[probe_layer.chunk[c].quad+i][k]].p;
        gd_mesh_point(&g_gd_overlay_vertices[(*quads+i)*4+k],p[0],p[1],p[2]+26,probe_layer.chunk[c].colour);
    }
    *quads += probe_layer.quads;
    return built;
}
static int probe_patch(const los_overlay_frame *frame, const los_overlay_quad *patch, int pass, u32 *quads)
{ return probe_end(los_contour_draw_patch(probe_begin(),frame,patch,pass),quads); }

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
            frame->points[i] = (world_overlay_point){{xy[i][0],xy[i][1],0},(mask & (1u<<i)) ? 2 : 1};
        }
        u32 quads = 0;
        CHECK(probe_patch(frame,&patch,LOS_DRAW_FILL,&quads));
        float expected_area = 0, area = 0;
        u32 expected_strokes = 0;
        for (u32 t = 0; t < 2; t++) {
            u32 hidden = 0;
            for (u32 i = 0; i < 3; i++) hidden += frame->points[triangles[t][i]].state == 2;
            const float areas[4] = {0,.125f,.375f,.5f}; expected_area += areas[hidden];
            expected_strokes += hidden == 1 || hidden == 2;
        }
        for (u32 q = 0; q < quads; q++) {
            const gd_mesh_vertex *v = &g_gd_overlay_vertices[q*4];
            float a = triangle_area(v,v+3,v+1), b = triangle_area(v,v+2,v+3);
            CHECK(a <= 0 && b <= 0); area -= a+b;
            for (u32 i = 0; i < 4; i++) CHECK(v[i].colour == 0x30FFFFFF);
        }
        CHECK(world_close(area,expected_area,.00001f));
        for (u32 y = 1; y < 50; y++) for (u32 x = 1; x < 50; x++) {
            float px = x/50.0f, py = y/50.0f, density;
            if (x+y == 50) continue; /* Shared triangle edge has inclusive coverage. */
            float h[4];
            for (u32 i = 0; i < 4; i++) h[i] = frame->points[i].state == 2 ? 1 : 0;
            if (px+py <= 1) density = h[0]*py+h[1]*(1-px-py)+h[3]*px;
            else density = h[0]*(1-px)+h[2]*(px+py-1)+h[3]*(1-py);
            if (world_close(density,.5f,.00001f)) continue;
            u32 covered = 0;
            for (u32 q = 0; q < quads; q++) {
                const gd_mesh_vertex *v = &g_gd_overlay_vertices[q*4];
                covered += triangle_contains(v,v+3,v+1,px,py) || triangle_contains(v,v+2,v+3,px,py);
            }
            CHECK(covered == (u32)(density > .5f));
        }
        quads = 0;
        CHECK(probe_patch(frame,&patch,LOS_DRAW_STROKE,&quads));
        CHECK(quads == expected_strokes);
        for (u32 i = 0; i < quads*4; i++) CHECK(g_gd_overlay_vertices[i].colour == 0xFFFFFFFF);
    }
    /* An absent surface suppresses affected triangles, without manufacturing
     * a visibility boundary around the hole. */
    frame->points[0].state = 3;
    u32 quads = 0;
    CHECK(probe_patch(frame,&patch,LOS_DRAW_FILL,&quads) && !quads);
    CHECK(probe_patch(frame,&patch,LOS_DRAW_STROKE,&quads) && !quads);
    CHECK(ground_queries == queries); /* Rendering must never query simulation. */
    /* A projected outer guard-band cell must not fold into an extra face. */
    frame->header.cells = 16; frame->header.step = 1; frame->header.radius = 7; /* 16-cell lattice */
    const los_overlay_quad outside = {17,0,18,1};
    frame->points[0].state = frame->points[1].state = 2;
    frame->points[17] = frame->points[18] = frame->points[0];
    CHECK(probe_patch(frame,&outside,LOS_DRAW_FILL,&quads) && !quads);
    /* A coarse rim patch with real corners past the radius is filled out to
     * the arc, not dropped or cut along a chord; grid lines stop at the circle. */
    frame->header.cells = 0; frame->header.radius = 100; frame->header.units_per_metre = 1;
    const float rim[4][2] = {{50,30},{50,-30},{120,30},{120,-30}};
    for (u32 i = 0; i < 4; i++) frame->points[i] = (world_overlay_point){{rim[i][0],rim[i][1],rim[i][0]*.5f},2};
    for (int pass = LOS_DRAW_FILL; pass <= LOS_DRAW_GRID; pass += LOS_DRAW_GRID-LOS_DRAW_FILL) {
        quads = 0;
        CHECK(probe_patch(frame,&patch,pass,&quads) && quads);
        float covered = 0;
        for (u32 q = 0; q < quads; q++) {
            const gd_mesh_vertex *v = &g_gd_overlay_vertices[q*4];
            covered -= triangle_area(v,v+3,v+1)+triangle_area(v,v+2,v+3);
            for (u32 i = 0; i < 4; i++) {
                CHECK(v[i].position[0]*v[i].position[0]+v[i].position[1]*v[i].position[1] <= 100*100*1.0001f);
                /* Arc points lie on the source face's plane. */
                if (pass == LOS_DRAW_FILL) CHECK(world_close(v[i].position[2],v[i].position[0]*.5f+26,.01f));
            }
        }
        /* Square [50,120]x[-30,30] AND the r=100 disk: 2908.7 square units. */
        if (pass == LOS_DRAW_FILL) CHECK(covered > 2900 && covered < 2909);
    }
    /* A visibility boundary through the rim is stroked only inside the disk. */
    frame->points[2].state = frame->points[3].state = 1;
    quads = 0;
    CHECK(probe_patch(frame,&patch,LOS_DRAW_STROKE,&quads) && quads == 2);
    for (u32 i = 0; i < quads*4; i++) {
        const float *v = g_gd_overlay_vertices[i].position;
        CHECK(v[0]*v[0]+v[1]*v[1] <= 100*100*1.0001f);
    }
    quads = 0;
    /* Stroke colour/width is independent of fill opacity and clipped at radius. */
    frame->header.radius = 1; g_los_overlay_opacity = 1;
    world_overlay_point a = {{1,0,0},2}, b = {{0,1,0},2};
    CHECK(probe_end(los_contour_stroke(probe_begin(),frame,&a,&b),&quads) && quads == 1);
    for (u32 i = 0; i < 4; i++) {
        const gd_mesh_vertex *v = &g_gd_overlay_vertices[i];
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
    world_overlay_point coarse, refined, reverse;
    CHECK(los_contour_crossing(frame,a,b,&coarse) && coarse.position[0] == 16);
    u32 probes = 0;
    while (frame->header.edge_next < frame->header.edge_count && probes++ < 8)
        los_contour_sample(frame,&ground);
    CHECK(probes == 5 && frame->header.edge_next == 1);
    CHECK(los_contour_crossing(frame,a,b,&refined) && los_contour_crossing(frame,b,a,&reverse));
    CHECK(world_close(refined.position[0],17.25f,1));
    CHECK(refined.position[0] > coarse.position[0]);
    CHECK(refined.position[0] == reverse.position[0] && refined.position[2] == reverse.position[2]);
    CHECK(world_close(refined.position[2],terrain_z(refined.position[0],refined.position[1]),.01f));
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
        world_overlay_point before, after;
        CHECK(los_contour_crossing(frame,a,b,&before));
        u32 jobs = 0;
        while (frame->header.edge_next < frame->header.edge_count && jobs++ < 8)
            los_contour_sample(frame,&ground);
        CHECK(frame->header.edge_next == frame->header.edge_count);
        CHECK(los_contour_crossing(frame,a,b,&after));
        CHECK(world_close(after.position[0],17.25f,1));
        CHECK(!world_close(before.position[0],after.position[0],.5f));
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
    static world_overlay_point saved[LOS_OVERLAY_MAX_RINGS*WORLD_OVERLAY_RING*2];
    /* Known missing terrain must survive promotion, including the second ring. */
    frame->ring[7].state = frame->ring[segments*2+11].state = 3;
    memcpy(saved,frame->ring,sizeof saved);
    world_overlay_point point = {{1,2,3},2};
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
    for (u32 ring = 0; ring < detection.count; ring++) for (u32 angle = 0; angle < WORLD_OVERLAY_RING; angle++)
    for (u32 side = 0; side < 2; side++) {
        const world_overlay_point *out = &frame->ring[(ring*WORLD_OVERLAY_RING+angle)*2+side];
        if (angle%6) CHECK(!out->state);
        else {
            const world_overlay_point *old = &saved[(ring*segments+angle/6)*2+side];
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
    los_build_rings(frame,&g_los_ring_layer);
    CHECK(g_los_ring_layer.quads == 60*6 && g_los_ring_layer.points < 60*6*2+2*6+1);   /* neighbours share their corners */
    u32 queries = ground_queries, quads = 0;
    long long time = counter;
    CHECK(probe_end(los_overlay_draw_ring(probe_begin(),frame,0,0,0xFFFFFFFF),&quads) && quads == 6);
    float radii[2];
    for (u32 side = 0; side < 2; side++) {
        float x = frame->ring[side].position[0]-frame->header.origin[0];
        float y = frame->ring[side].position[1]-frame->header.origin[1];
        radii[side] = x*x+y*y;
    }
    for (u32 i = 0; i < quads*4; i++) {
        const gd_mesh_vertex *v = &g_gd_overlay_vertices[i];
        float x = v->position[0]-frame->header.origin[0], y = v->position[1]-frame->header.origin[1];
        CHECK(world_close(x*x+y*y,radii[i%2],.02f));
        CHECK(is_finite(v->position[2]));
        if (i >= 4 && i%4 < 2) for (u32 axis = 0; axis < 3; axis++)
            CHECK(v->position[axis] == g_gd_overlay_vertices[i-2].position[axis]);
    }
    CHECK(ground_queries == queries && counter == time); /* No render-side terrain queries. */
    frame->ring[1].state = 3;
    los_build_rings(frame,&g_los_ring_layer);
    CHECK(g_los_ring_layer.quads == 58*6); /* Never bridge a missing endpoint. */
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
        CHECK(world_close(step,6000.0f/62,.001f));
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
        CHECK(world_close(cells,rounded,.01f) && rounded != 0);
    }
    /* Grid strips cross a hidden quad on world multiples of the spacing. */
    memset(&frame->header,0,sizeof frame->header);
    frame->header.units_per_metre = 1; frame->header.radius = 1000000;
    const float xy[4][2] = {{150,450},{150,150},{450,450},{450,150}};
    for (u32 i = 0; i < 4; i++) frame->points[i] = (world_overlay_point){{xy[i][0],xy[i][1],0},2};
    const los_overlay_quad patch = {0,1,2,3};
    u32 quads = 0;
    CHECK(probe_patch(frame,&patch,LOS_DRAW_STROKE,&quads) && !quads);
    CHECK(probe_patch(frame,&patch,LOS_DRAW_GRID,&quads));
    /* Lines 200..400 on each axis, each split once by the mesh diagonal. */
    CHECK(quads == 3*2*2);
    for (u32 q = 0; q < quads; q++) {
        const gd_mesh_vertex *v = &g_gd_overlay_vertices[q*4];
        CHECK(v->colour == 0xA0FFFFFF && world_close(v->position[2],32,.01f));
        float x = (v[0].position[0]+v[1].position[0])*.5f, y = (v[0].position[1]+v[1].position[1])*.5f;
        int vertical = world_close(v[0].position[0],v[2].position[0],.01f);
        float line = vertical ? x : y;
        CHECK(world_close(line,200,.01f) || world_close(line,300,.01f) || world_close(line,400,.01f));
    }
    quads = 0; g_los_overlay_grid_metres = 0;
    CHECK(probe_patch(frame,&patch,LOS_DRAW_GRID,&quads) && !quads);
    g_los_overlay_grid_metres = 100;
}

static void check_transition_capacity(void)
{
    los_overlay_frame *frame = &g_los_overlay_work;
    memset(&frame->header,0,sizeof frame->header);
    memset(frame->edge_hash,0,sizeof frame->edge_hash);
    frame->header.cells = 512;
    for (u32 y = 0; y <= 512; y++) for (u32 x = 0; x <= 512; x++)
        frame->points[y*513+x] = (world_overlay_point){{(float)x,(float)y,0},(x+y)%2 ? 1 : 2};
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
    world_overlay_point point;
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
    const world_overlay_point *edge = &frame->points[9*17+16];
    float step = frame->header.step, guard = 256+step*1.414214f;
    float squared = edge->position[0]*edge->position[0]+edge->position[1]*edge->position[1];
    CHECK(edge->state == 1 && squared > 256*256 && squared <= guard*guard);
    CHECK(world_close(edge->position[2],terrain_z(edge->position[0],edge->position[1]),.01f));
    for (u32 i = 0; i < count; i++) {
        const world_overlay_point *p = &frame->points[i];
        float level = (float)los_overlay_point_level(frame,i%17,i/17), reach = 256+step*level*1.414214f;
        squared = p->position[0]*p->position[0]+p->position[1]*p->position[1];
        if (gd_overlay_surface(p)) CHECK(squared <= reach*reach+.1f);
        else CHECK(p->state == 4);
    }
    /* Instrumentation records measured engine work only when explicitly on. */
    before = counter;
    long long start = los_profile_begin(); los_profile_end(start,0,0);
    CHECK(before == counter);
    g_los_profile = 1;
    memset(&g_los_profile_query,0,sizeof g_los_profile_query);
    world_overlay_point point = {{100,0,0},0}; los_overlay_classify(&point,&ground);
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
    u32 hidden = 0, white = 0, grid = 0, edge = 0;
    for (u32 y = 0; y < 512; y++) for (u32 x = 0; x < 512; x++) {
        float wx = (x+.5f)*560/512-280, wy = (y+.5f)*560/512-280;
        float squared = wx*wx+wy*wy;
        u32 colour = contour_pixels[y*512+x];
        if (squared > 253*253 && squared < 259*259) {                      /* the line where the range of 256 ends */
            edge += colour == 0xFFFFFF; CHECK(colour == 0xFFFFFF || (squared-256*256 > 2*500) || (squared-256*256 < -2*500)); continue;
        }
        /* Hidden ground is washed lighter than the background; grid lines lighter still. */
        hidden += (colour >> 16) > 0x40 && colour != 0xFFFFFF;
        grid += (colour >> 16) > 0xA0 && colour != 0xFFFFFF;
        white += colour == 0xFFFFFF;
        if (squared < 77*77 || squared > 163*163) CHECK(colour == 0x20372B);
        if (squared > 83*83 && squared < 157*157) CHECK((colour >> 16) > 0x40);
    }
    CHECK(hidden > 40000 && white > 4000 && edge > 4500 && grid > 1000 && grid < hidden/4);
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
    CHECK(kind == shooter_kind && target_kind == 3);
    CHECK(altitude == (kind == 4 ? 0.75f : 0) || altitude == 0 || altitude == 1);     /* the copy of the rules asks for both ends */
    const float *cost = (const float *)((u8 *)type+0xC);
    return kind == 4 ? (cost[1]-cost[0])*altitude+cost[0] : cost[0];
}
static u8 THISCALL ground_map_add(void *out,const u32 *type,u32 **pair)
{
    u32 *map = out, *data = (u32 *)map[1], count = map[0];
    CHECK(data == map+2 && count <= 3);
    for (u32 i = 0; i < count; i++) if (data[i*2] == *type) { *pair = data+i*2; return 0; }
    CHECK(count < 3);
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
    world_overlay_point point = {{1000,0,0},0};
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
    CHECK(self == task_manager && enabled == 1 && *(u32 *)task == (u32)g_render_task_vtable);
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
    battlefield_task_render(task);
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
        world_overlay_point *p = &frame->points[y*129+x];
        p->position[0] = x; p->position[1] = y; p->position[2] = 0;
        p->state = (x+y)%2 ? 1 : 2;
    }
    /* Ready fine points alone must not make individual patches change level. */
    frame->header.next = los_overlay_decoration_points(frame)+33*33; los_overlay_cache_mesh(&g_los_render_build,frame);
    CHECK(g_los_render_build.patches == 32*32);
    frame->header.next = los_overlay_decoration_points(frame)+65*65; los_overlay_cache_mesh(&g_los_render_build,frame);
    CHECK(g_los_render_build.patches == 64*64);
    frame->header.next = los_overlay_decoration_points(frame)+129*129; los_overlay_cache_mesh(&g_los_render_build,frame);
    CHECK(g_los_render_build.patches == 128*128);
    /* Adaptive sweeps may refine a ready boundary patch without a whole level. */
    frame->header.next = los_overlay_decoration_points(frame)+33*33; frame->header.adaptive = 1;
    los_overlay_cache_mesh(&g_los_render_build,frame); CHECK(g_los_render_build.patches == 128*128);
    frame->header.adaptive = 0;
    /* Its stationary continuation keeps the same ready children, even before
     * dense enumeration has revisited the rest of their lattice level. */
    frame->header.incremental = 1;
    los_overlay_cache_mesh(&g_los_render_build,frame); CHECK(g_los_render_build.patches == 128*128);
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
    emitted = 0; los_render_overlay(batch); CHECK(emitted >= WORLD_OVERLAY_RING);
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
        CHECK(world_close(published->header.radius,g_los_overlay_work.header.radius,1));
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
    CHECK(emitted >= WORLD_OVERLAY_RING && !g_los_render_build.patches && g_los_ring_layer.quads == frame->header.detection.count*WORLD_OVERLAY_RING);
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
        const world_overlay_point *a = &frame->points[256*513+x], *b = a+1;
        CHECK(a->state == (oracle_hidden(left,row) ? 2u : 1u));
        CHECK(b->state == (oracle_hidden(right,row) ? 2u : 1u));
        transitions++;
    }
    CHECK(transitions == 2);
    /* Worst case: curved hidden terrain and fine visibility stripes force
     * every patch to subdivide, filling both FIFO ends. The queue must fit,
     * and duplicate midpoint jobs must not query the engine. */
    for (u32 y = 0; y <= 512; y++) for (u32 x = 0; x <= 512; x++) {
        world_overlay_point *p = &frame->points[y*513+x];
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
    float units = world_units_per_metre();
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
    u8 *const *game_adapter = g_input_adapter;
    g_input_adapter = &adapter_slot;
    CHECK(!game_key_state(0xA4));
    adapter[0x18+1+0xA5] = 1; CHECK(!game_key_state(0xA4) && game_key_state(0xA5));
    adapter[0x18+1+0xA4] = 1; CHECK(game_key_state(0xA4) == (short)0x8000);
    CHECK(!game_key_state(0) && !game_key_state(256) && !game_key_state(-1));
    g_input_adapter = &no_adapter; CHECK(!game_key_state(0xA4));
    g_input_adapter = game_adapter;
    alt = 1;
    endpoint_oracle = 0; run_count = 0; optics_range = 260000;
    distance_multiplier = .35f; g_los_overlay_cells = 16;
    *(float *)(optics+0x30) = 80;
    CHECK(los_ground_prepare(&context,shooter,0,LOS_MODE_SPOTTING));
    CHECK(los_detection_prepare(&profile,LOS_MODE_SPOTTING,shooter,&context));
    const float expected[5] = {LOS_DETECTION_CALIBRATION*207792.203f,LOS_DETECTION_CALIBRATION*138528.141f,LOS_DETECTION_CALIBRATION*103896.102f,LOS_DETECTION_CALIBRATION*83116.883f,LOS_DETECTION_CALIBRATION*69264.070f};
    CHECK(profile.count == 5);
    for (u32 i = 0; i < 5; i++) CHECK(world_close(profile.ranges[i],expected[i],1));
    CHECK(world_close(profile.ranges[0]/world_units_per_metre(),2997.003f,.01f));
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
    CHECK(profile.count == 5 && world_close(los_detection_radius(&profile),expected[0],1));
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
    for (u32 i = 0; i < 6; i++) CHECK(world_close(profile.ranges[i],exposure[i],1));
    /* A forest cover bonus and a firing penalty are already combined by the
     * live visibility module; never apply cover a second time in the overlay. */
    *(float *)(visibility_module+0x24) = 2*3.75f*stealth_distance_scale;
    CHECK(los_detection_prepare(&profile,LOS_MODE_EXPOSURE,shooter,&context));
    CHECK(world_close(profile.ranges[0],LOS_DETECTION_CALIBRATION*13852.814f,1));
    *(float *)(visibility_module+0x24) = 2*3.75f*stealth_distance_scale/2;
    CHECK(los_detection_prepare(&profile,LOS_MODE_EXPOSURE,shooter,&context));
    CHECK(world_close(profile.ranges[0],LOS_DETECTION_CALIBRATION*27705.628f,1));
    *(float *)(visibility_module+0x24) = 2*stealth_distance_scale;
    optics_array[7] = saved_optics; optics_range = 260000;
    los_overlay_clear(); update_cursor();
    for (u32 i = 0; i < 100 && !g_los_overlay_work.header.complete; i++) update_cursor();
    CHECK(g_los_overlay_published.header.complete && g_los_overlay_published.header.detection.count == 5);
    CHECK(world_close(g_los_overlay_work.header.radius,expected[0],1));
    CHECK(g_los_sweep_range == 260000);
    for (u32 i = 0; i < los_overlay_ring_points(&g_los_overlay_work); i++) {
        const world_overlay_point *point = &g_los_overlay_work.ring[i];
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
    emitted = 0; los_render_overlay(batch); CHECK(emitted >= 6*WORLD_OVERLAY_RING);
    /* Check each sampled circle at its actual radius, including ring wrap. */
    los_overlay_frame *frame = &g_los_overlay_work;
    for (u32 ring = 0; ring < 6; ring++) {
        const world_overlay_point *p = &frame->ring[ring*WORLD_OVERLAY_RING*2];
        CHECK(world_close(p->position[0]-frame->header.origin[0],
            exposure[ring]-2*world_units_per_metre(),1));
        CHECK(p->state == 1);
        for (u32 i = 0; i < 4; i++) {
            const world_overlay_point *corner = &frame->labels[ring*4+i];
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
        CHECK(world_close(g_view_right[0],0,1e-6f) && world_close(g_view_right[1],1,1e-6f));
        update_cursor();
        los_render_overlay(batch);
        CHECK(g_los_overlay_published.header.sequence == shown);
        const los_overlay_frame *copies[3] = {frame,&g_los_overlay_published,&g_los_overlay_render};
        for (u32 k = 0; k < 3; k++) for (u32 i = 0; i < 24; i++) {
            const world_overlay_point *p = &copies[k]->labels[i];
            CHECK(p->state == 1 &&
                  world_close(p->position[0]-copies[k]->header.origin[0],-before[i][1],1) &&
                  world_close(p->position[1]-copies[k]->header.origin[1],before[i][0],1));
        }
        view_set_angle(0);
        CHECK(g_view_right[0] == 1 && g_view_right[1] == 0);
        update_cursor();
        for (u32 i = 0; i < 24; i++)
            CHECK(world_close(frame->labels[i].position[0]-frame->header.origin[0],before[i][0],1) &&
                  world_close(frame->labels[i].position[1]-frame->header.origin[1],before[i][1],1));
    }
    u32 queries = ground_queries, snapshots = snapshot_calls, before_labels = emitted;
    u32 label_quads = 0;
    CHECK(los_overlay_draw_labels(batch,frame,(const float [2]){0,0},&label_quads));
    if (label_quads) CHECK(gd_overlay_flush(batch,label_quads));
    CHECK(emitted > before_labels+6 && queries == ground_queries && snapshots == snapshot_calls);
    for (u32 i = 0; i < 24; i++) frame->labels[i].state = 3;
    u32 prior = allocations; label_quads = 0;
    CHECK(los_overlay_draw_labels(batch,frame,(const float [2]){0,0},&label_quads) && !label_quads && allocations == prior);
    /* Cover changes must refresh inner rings even though the outer sight
     * radius stays fixed; the last rings stay up until the new ones are done. */
    u32 sequence = frame->header.sequence;
    *(float *)(visibility_module+0x24) *= 3.75f; update_cursor();
    CHECK(frame->header.sequence != sequence && g_los_overlay_published.header.active);
    CHECK(world_close(frame->header.radius,LOS_DETECTION_CALIBRATION*220/(2*3.75f*stealth_distance_scale),1) &&
          world_close(frame->header.detection.ranges[0],LOS_DETECTION_CALIBRATION*13852.814f,1));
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
    world_overlay_point clear = {{0,0,0},1};
    u32 quads = 0; g_los_overlay_opacity = 50;
    CHECK(los_contour_fill_colour(50) == 0x18FFFFFF && los_contour_fill_colour(100) == 0x30FFFFFF);
    for (u32 i = 0; i < 6; i++) {
        quads = 0;
        CHECK(gd_overlay_add_quad(batch,&clear,&clear,&clear,&clear,
            los_detection_colour(LOS_MODE_EXPOSURE,i),&quads));
        const u32 colours[6] = {0xFFFF5454u,0xFFFF5454u,0xFFFFA845u,0xFF7FFF75u,0xFF7FFF75u,0xFF75FFFFu};
        CHECK(g_gd_overlay_vertices[0].colour == colours[i]);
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
            const world_overlay_point *p = &g_los_extras_work.points[los_extras_ring_base(h)];
            CHECK(world_close(p[0].position[0]-h->origin[0],radii[k]-h->units*2,.1f));
            if (!armor) CHECK(g_gd_soft_out.colour[0] == yellow);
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
        world_overlay_ring_direction(los_extras_label_angle(0),&ax,&ay);
        for (u32 corner = 0; corner < 4; corner++) {
            const world_overlay_point *p = &g_los_extras_work.points[los_extras_label_base(h)+corner];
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
    CHECK(x > 0 && y < 0 && world_close(x,-y,.01f));
    CHECK(world_close(f->points[48].position[0]-h.origin[0],
                    f->points[48].position[1]-h.origin[1],.01f));
    /* The weapon ring is not capped by the existing 13,000-unit optics limit. */
    CHECK(world_close(f->points[LOS_ARMOR_POINTS].position[0]-h.origin[0],30000-h.units*2,.1f));
    /* Caption corners sit inside their ring, each ring at its own angle. */
    for (u32 ring = 0; ring < h.count; ring++) {
        float centre[2] = {0,0};
        for (u32 corner = 0; corner < 4; corner++) {
            const world_overlay_point *p = &f->points[los_extras_label_base(&h)+ring*4+corner];
            float dx = p->position[0]-h.origin[0], dy = p->position[1]-h.origin[1];
            CHECK(p->state == 1 && dx*dx+dy*dy < h.rings[ring].radius*h.rings[ring].radius);
            centre[0] += dx/4; centre[1] += dy/4;
        }
        float ax, ay;
        world_overlay_ring_direction(los_extras_label_angle(ring),&ax,&ay);
        CHECK(centre[0]*ax+centre[1]*ay > .5f*h.rings[ring].radius);
    }
    /* Turning the camera half round re-lays only the captions, mirrored through
     * the ring's centre and reading the other way along the ground. */
    {
        u32 base = los_extras_label_base(&h);
        static world_overlay_point rings[LOS_EXTRA_MAX_POINTS];
        memcpy(rings,f->points,sizeof rings);
        f->header.next = h.total;   /* all sampled above */
        float turned[4] = {-1,0,0,-1};
        los_extras_relabel(f,turned);
        for (u32 i = 0; i < base; i++) CHECK(rings[i].state == f->points[i].state &&
            rings[i].position[0] == f->points[i].position[0] && rings[i].position[1] == f->points[i].position[1]);
        for (u32 i = base; i < h.total; i++)
            CHECK(world_close(f->points[i].position[0]-h.origin[0],-(rings[i].position[0]-h.origin[0]),1) &&
                  world_close(f->points[i].position[1]-h.origin[1],-(rings[i].position[1]-h.origin[1]),1));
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
        CHECK(world_close(invalid.forward[0],headings[i][0],.0001f) &&
              world_close(invalid.forward[1],headings[i][1],.0001f));
        f->header = invalid; los_extras_sample(f,24);
        float r = h.units*(LOS_ARMOR_LENGTH-2);
        CHECK(world_close(f->points[24].position[0]-h.origin[0],r*headings[i][0],.02f) &&
              world_close(f->points[24].position[1]-h.origin[1],r*headings[i][1],.02f));
    }
    /* Pitch on a slope changes the projected length, not the ground heading. */
    const float pitched[12] = {.36f,.48f,.8f,0, -.8f,.6f,0,0, -.48f,-.64f,.6f,0};
    memcpy(shooter_spatial+0xA0,pitched,sizeof pitched);
    CHECK(los_extras_prepare(&invalid,shooter,LOS_CONTROL_ARMOR) && invalid.armor);
    CHECK(world_close(invalid.forward[0],.6f,.0001f) && world_close(invalid.forward[1],.8f,.0001f));
    set_hull_heading(0,1);
    CHECK(los_extras_prepare(&invalid,shooter,LOS_CONTROL_ARMOR) && invalid.armor);
    f->header = invalid; los_extras_sample(f,24);
    CHECK(world_close(f->points[24].position[0],h.origin[0],.01f) && f->points[24].position[1] > h.origin[1]);
    front_threshold = .5f;
    CHECK(los_extras_prepare(&invalid,shooter,LOS_CONTROL_ARMOR));
    f->header = invalid; los_extras_sample(f,0);
    CHECK(world_close(f->points[0].position[0]-h.origin[0],(LOS_ARMOR_LENGTH*h.units-2*h.units)*.5f,.02f));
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
    /* On the move, a step every 66 ms: the rings go along evenly in every frame, whenever their new ground is ready. */
    {
        float *x = (float *)(shooter_spatial+0x30), kept = *x, kept_slack = ring_slack, pace = world_units_per_metre()*3, last = 0, least = 1e9f, most = 0;
        long long now = counter;
        u32 began = tick;
        ring_slack = 5;
        for (u32 ms = 0; ms < 1200; ms++) {
            tick = began+ms; if (counter < now+ms*1000) counter = now+ms*1000;
            if (ms%66 == 0 && ms < 900) *x += pace;
            if (ms%11 == 0) los_update(cursor,0);
            if (ms%5) continue;
            emitted = 0; los_render_extras(batch); CHECK(emitted == 40+60+30);
            const world_overlay_point *ring = &g_los_extras_shown[LOS_ARMOR_POINTS];
            float centre = (ring[0].position[0]+ring[LOS_EXTRA_SEGMENTS].position[0])*.5f, d = centre-last;      /* opposite inner points */
            if (ms > 400 && ms < 900) { if (d < least) least = d; if (d > most) most = d; }
            last = centre;
        }
        printf("Weapon rings on the move: %.2f to %.2f of an even pace\n",least/(pace*5/66),most/(pace*5/66));
        CHECK(least > pace*5/66*.6f && most < pace*5/66*1.4f && world_close(last,*x,.1f));
        *x = kept;
        for (u32 i = 0; i < 40; i++) { tick += 10; counter += 10000; los_update(cursor,0); }
        emitted = 0; los_render_extras(batch); counter += 200000; los_render_extras(batch); ring_slack = kept_slack;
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
    g_world_tick_busy = 1; input_cursor(0); g_world_tick_busy = 0;
    CHECK(cursor_inputs == 2 && g_los_overlay_work.header.sequence == sequence && g_los_authorized_id == LOS_CURSOR_ID);
    CHECK(!g_los_overlay_work.header.detection.count);
    for (u32 i = 0; i < 30 && !g_los_overlay_work.header.complete; i++) { tick += 16; input_cursor(position); }
    /* Open ground is clear: only the line around the range and the observer's centre marker, white dot then dark rim. */
    emitted = 0; los_render_overlay(batch); CHECK(emitted == LOS_EDGE_PIECES+2*LOS_MARKER_SEGMENTS);
    const world_overlay_point *rim = g_los_overlay_render.header.marker;
    CHECK(g_los_overlay_render.header.shooter_id == LOS_CURSOR_ID && rim[0].state == 1);
    CHECK(world_close(rim[0].position[0]-position[0],LOS_MARKER_RADIUS*world_units_per_metre(),1));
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
    emitted = 0; los_render_overlay(batch); CHECK(emitted == LOS_EDGE_PIECES+2*LOS_MARKER_SEGMENTS);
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

/* ---- the cached world (los_world.h), its loader, the tracer's verdict and the comparison check ---- */
#define CW_SIDE 60000.0f     /* a map of 7.3 x 7.3 tiles */
#define CW_GRID 8
/* The terrain as every map has it: an alias of a union of the ground, the objects and the water. */
static u8 cw_floor[0xB8], cw_union[0xB8], cw_ground_part[0xB8], cw_objects_part[0xB8], cw_water_part[0xB8], cw_left_out[3];
static u32 cw_parts[3];
static u8 cw_manager[0x130], cw_scene[0x30], cw_root[0x20], cw_zone_root[0x24], cw_entry[2][0x6C];
static u8 cw_types[LOS_TYPES][0x60];
static void *cw_floor_root = cw_root, *cw_zones_root = cw_zone_root;
static u32 cw_corner[64][3], cw_type[64], cw_cells[CW_GRID*CW_GRID], cw_list[CW_GRID*CW_GRID][64];
static u8 cw_cell[CW_GRID*CW_GRID][0x20], cw_smoke[LOS_WORLD_OBSTACLES+1][0x10];
static u32 cw_smoke_type[LOS_WORLD_OBSTACLES+1];
static float cw_vertex[64*3][2], cw_hills, cw_zone_scale = 1;
static float cw_ground(float x, float y)
{
    int i = (int)((x+CW_SIDE)/700), j = (int)((y+CW_SIDE)/900);
    return 4000+x*.01f+y*.02f+cw_hills*(float)((u32)(i*7919+j*104729)*2654435761u >> 22)/1024;
}
/* The terrain as the game keeps it: two trees of triangles in pages, packed (here: only their numbers of indices, where
 * the loader looks for them) and unpacked on request. The ground is a lattice of CW_NODES x CW_NODES corners, the objects
 * are flat plates. */
#define CW_NODES 81
#define CW_PITCH (2*CW_SIDE/(CW_NODES-1))
#define CW_PAGES 8
#define CW_PLATES 6
static u8 cw_tree[2][0x18C];
static u32 cw_blob[2][64], cw_vertices[2][CW_PAGES][2], cw_bytes[2][CW_PAGES][2];
static u32 cw_page_object[2][CW_PAGES][0x30/4], cw_wide[2][CW_PAGES][CW_NODES*12*6], cw_unpacked;
static unsigned short cw_corners[2][CW_PAGES][CW_NODES*12][5];
static void cw_vertex_at(u32 tree, u32 page, float x, float y, float z)
{
    unsigned short *v = cw_corners[tree][page][cw_vertices[tree][page][0]++];
    v[0] = v[1] = 0xFFFF; v[2] = (unsigned short)((x+CW_SIDE)/4+.5f); v[3] = (unsigned short)((y+CW_SIDE)/4+.5f); v[4] = (unsigned short)(z*4+.5f);
}
static void cw_index(u32 tree, u32 page, u32 corner)
{
    u32 n = cw_blob[tree][page*2]++;
    if (page & 1) ((unsigned short *)cw_wide[tree][page])[n] = (unsigned short)corner; else cw_wide[tree][page][n] = corner;
}
static void cw_floors(float water)
{
    *(u32 *)cw_floor = LOS_FLOOR_ALIAS; *(u32 *)(cw_floor+0x90) = (u32)cw_union;
    *(u32 *)cw_union = LOS_FLOOR_UNION; *(u32 *)(cw_union+0x98) = (u32)cw_parts; *(u32 *)(cw_union+0x9C) = 3;
    *(u32 *)(cw_union+0xA8) = (u32)cw_left_out; *(u32 *)(cw_union+0xB4) = (u32)cw_ground_part;
    *(u32 *)cw_ground_part = *(u32 *)cw_objects_part = LOS_FLOOR_MESH; *(u32 *)cw_water_part = LOS_FLOOR_FLAT;
    *(float *)(cw_water_part+0x98) = water;
    /* The ground is not the first here, so that the loader has to look it up. */
    cw_parts[0] = (u32)cw_objects_part; cw_parts[1] = (u32)cw_ground_part; cw_parts[2] = (u32)cw_water_part;
    memset(cw_left_out,0,sizeof cw_left_out);
}
static void cw_mesh(void)
{
    cw_floors(100);
    memset(cw_vertices,0,sizeof cw_vertices); memset(cw_blob,0,sizeof cw_blob); memset(cw_page_object,0,sizeof cw_page_object);
    for (u32 page = 0; page < CW_PAGES; page++) {
        for (u32 y = page*10; y <= page*10+10; y++) for (u32 x = 0; x < CW_NODES; x++) {
            float px = -CW_SIDE+(float)x*CW_PITCH, py = -CW_SIDE+(float)y*CW_PITCH;
            cw_vertex_at(0,page,px,py,cw_ground(px,py));
        }
        for (u32 y = 0; y < 10; y++) for (u32 x = 0; x+1 < CW_NODES; x++) {
            u32 a = y*CW_NODES+x, corner[6] = {a,a+1,a+CW_NODES,a+1,a+CW_NODES+1,a+CW_NODES};
            for (u32 k = 0; k < 6; k++) cw_index(0,page,corner[k]);
        }
    }
    for (u32 i = 0; i < CW_PLATES; i++) {
        float x = (float)i*17000-47000, y = 38000-(float)i*15000, z = cw_ground(x,y)+cw_hills+900;
        for (u32 k = 0; k < 4; k++) cw_vertex_at(1,i&1,x+(k&1 ? 6000 : 0),y+(k&2 ? 2500 : 0),z);
        static const u8 corner[6] = {0,1,2,1,3,2};
        for (u32 k = 0; k < 6; k++) cw_index(1,i&1,i/2*4+corner[k]);
    }
    for (u32 t = 0; t < 2; t++) {
        u32 pages = t ? 2 : CW_PAGES, *at = (u32 *)(cw_tree[t]+0xD8);
        *(u32 *)((t ? cw_objects_part : cw_ground_part)+0xA8) = (u32)cw_tree[t]; *(u32 *)(cw_tree[t]+0x18) = (u32)cw_blob[t]; cw_tree[t][0x145] = 1;
        /* A vertex table (never read), a section of index lists, their table, the next section. */
        u32 table = 0x90; at[6] = 0; at[3] = pages*4; at[7] = table; at[0] = table+pages*4;
        u8 *blob = (u8 *)cw_blob[t];
        u32 count[CW_PAGES];
        for (u32 p = 0; p < pages; p++) count[p] = cw_blob[t][p*2];
        memset(blob,0,sizeof cw_blob[t]);
        for (u32 p = 0; p < pages; p++) {
            *(u32 *)(blob+at[3]+p*12) = count[p]; *(u32 *)(blob+table+p*4) = p*12;
            cw_vertices[t][p][1] = (u32)cw_corners[t][p]; cw_bytes[t][p][0] = count[p]*(p & 1 ? 2 : 4); cw_bytes[t][p][1] = (u32)cw_wide[t][p];
            cw_page_object[t][p][1] = (u32)cw_vertices[t][p]; cw_page_object[t][p][2] = (u32)cw_bytes[t][p];
        }
        float *base = (float *)(cw_tree[t]+0x80), *scale = (float *)(cw_tree[t]+0xA0);
        base[0] = base[1] = -CW_SIDE; base[2] = 0; scale[0] = scale[1] = 4; scale[2] = .25f;
    }
}
static void *THISCALL cw_page(void *cache, u32 page, void *handle, void *memo)
{
    u32 *h = handle, tree = (u8 *)cache == cw_tree[1]+0x158;
    CHECK((u8 *)cache == cw_tree[tree]+0x158 && !memo && h[2] == 0xFFFFFFFFu && !h[5] && page < (tree ? 2 : CW_PAGES));
    h[1] = (u32)cache; h[2] = page; h[3] = (u32)cw_page_object[tree][page];
    cw_page_object[tree][page][0x28/4]++;
    return 0;
}
static void THISCALL cw_unpack(void *cache, void *handle)
{
    u32 *h = handle, tree = (u8 *)cache == cw_tree[1]+0x158;
    CHECK(h[1] == (u32)cache);
    h[4] = cw_vertices[tree][h[2]][1]; h[5] = cw_bytes[tree][h[2]][1]; h[6] = h[2] & 1; cw_unpacked++;
}
static void THISCALL cw_unpin(void *reference) { ((u32 *)((u32 *)reference)[2])[0x28/4]--; }
static u32 cw_pinned(void)
{ u32 n = 0; for (u32 t = 0; t < 2; t++) for (u32 p = 0; p < CW_PAGES; p++) n += cw_page_object[t][p][0x28/4]; return n; }
/* The map as it now is, copied whatever was there before. */
static void cw_load(void)
{
    cw_mesh();
    cw_floor_root = 0; los_world_begin(); cw_floor_root = cw_root;
    CHECK(los_world_begin() && los_world_load(0,1000000000) && !g_los_world_of.failed);
}
static u8 *THISCALL cw_type_of(void *self, u32 type) { CHECK(self == cw_manager); return cw_types[los_type_index(type)]; }
/* n triangles, each listed in every grid cell its box touches; every fifth has a type the mask leaves out. */
static void cw_zones(u32 n, u32 seed)
{
    #define CW_ROLL(n) ((seed = seed*1103515245u+12345u) >> 16)%(n)
    memset(cw_cell,0,sizeof cw_cell);
    for (u32 c = 0; c < CW_GRID*CW_GRID; c++) { cw_cells[c] = (u32)cw_cell[c]; *(u32 *)(cw_cell[c]+0x18) = (u32)cw_list[c]; }
    for (u32 i = 0; i < n; i++) {
        float x = (float)(CW_ROLL(110000))-55000, y = (float)(CW_ROLL(110000))-55000, size = (float)(1000+CW_ROLL(9000))*cw_zone_scale;
        const float corner[3][2] = {{x,y},{x+size*.2f,y+size},{x+size,y}};
        cw_type[i] = i % 5 == 4 ? 16 : i & 1 ? 2 : 4;
        int low[2], high[2];
        for (u32 k = 0; k < 3; k++) {
            cw_corner[i][k] = i*3+2-k;   /* indexed, not in vertex order */
            memcpy(cw_vertex[i*3+2-k],corner[k],8);
        }
        low[0] = (int)((x+CW_SIDE)*CW_GRID/(2*CW_SIDE)); low[1] = (int)((y+CW_SIDE)*CW_GRID/(2*CW_SIDE));
        high[0] = (int)((x+size+CW_SIDE)*CW_GRID/(2*CW_SIDE)); high[1] = (int)((y+size+CW_SIDE)*CW_GRID/(2*CW_SIDE));
        for (int r = low[1]; r <= high[1] && r < CW_GRID; r++) for (int c = low[0]; c <= high[0] && c < CW_GRID; c++) {
            u8 *cell = cw_cell[r*CW_GRID+c];
            cw_list[r*CW_GRID+c][(*(u32 *)(cell+0x1C))++] = i;
        }
    }
    for (u32 c = 0; c < CW_GRID*CW_GRID; c++) if (!*(u32 *)(cw_cell[c]+0x1C)) cw_cells[c] = 0;   /* as the game leaves empty ones */
    *(u32 *)(cw_entry[1]+4+0x1C) = n;
}
static void cw_smoke_at(u32 slot, float x, float y, float radius)
{
    cw_smoke[slot][0] = radius > 0; float *f = (float *)cw_smoke[slot]; f[1] = x; f[2] = y; f[3] = radius;
    cw_smoke_type[slot] = 8;
}
static void cw_begin(void)
{
    manager = cw_manager;
    *(u32 *)(cw_manager+0xCC) = 0xF;
    *(u32 *)(cw_manager+0x14) = (u32)cw_smoke; *(u32 *)(cw_manager+0x18) = 0; *(u32 *)(cw_manager+0x128) = (u32)cw_smoke_type;
    g_world_floor_root = &cw_floor_root; g_los_zones_root = &cw_zones_root;
    g_los_page = cw_page; g_los_unpack = cw_unpack; g_los_unpin = cw_unpin; g_los_type = cw_type_of;
    *(u32 *)(cw_root+0x1C) = (u32)cw_scene; *(u32 *)(cw_scene+0x2C) = (u32)cw_floor;
    float edge[2] = {-CW_SIDE,-CW_SIDE}, far[2] = {CW_SIDE,CW_SIDE}, size[2] = {2*CW_SIDE/CW_GRID,2*CW_SIDE/CW_GRID};
    float inverse[2] = {1/size[0],1/size[1]};
    memcpy(cw_floor+0x20,edge,8); memcpy(cw_floor+0x30,far,8);
    *(u32 *)(cw_zone_root+0x1C) = (u32)cw_entry; *(u32 *)(cw_zone_root+0x20) = 2;
    *(u32 *)cw_entry[0] = 3; *(u32 *)cw_entry[1] = 0x1F;      /* only the second covers the whole mask */
    u8 *engine = cw_entry[1]+4;
    memcpy(engine,edge,8); memcpy(engine+8,far,8); memcpy(engine+0x48,size,8); memcpy(engine+0x50,inverse,8);
    *(u32 *)(engine+0x18) = (u32)cw_corner; *(u32 *)(engine+0x28) = (u32)cw_type; *(u32 *)(engine+0x38) = (u32)cw_vertex;
    *(u32 *)(engine+0x40) = *(u32 *)(engine+0x44) = CW_GRID; *(u32 *)(engine+0x60) = (u32)cw_cells;
    memset(cw_types,0,sizeof cw_types);
    *(float *)(cw_types[los_type_index(2)]+0x48) = 700; cw_types[los_type_index(2)][0x55] = 1; *(float *)(cw_types[los_type_index(2)]+0xC) = 2; *(float *)(cw_types[los_type_index(2)]+0x10) = 3;
    *(float *)(cw_types[los_type_index(4)]+0x48) = 500; cw_types[los_type_index(4)][0x56] = 1;
    *(float *)(cw_types[los_type_index(8)]+0x48) = 2000; cw_types[los_type_index(8)][0x55] = 1; *(float *)(cw_types[los_type_index(8)]+0xC) = 5; *(float *)(cw_types[los_type_index(8)]+0x10) = 6;
    cw_hills = 600;
}
static void cw_end(void) { manager = world; g_los_type = ground_type; g_world_floor_root = &no_floor; }

/* The loader: which zones, lists and heights are copied, when a copy is kept, and what refuses one. */
static void check_cached_world(void)
{
    cw_begin(); cw_zones(40,7);
    CHECK(los_world_begin() && !g_los_world_of.failed);
    const los_zones *z = &g_los_world.zones;
    CHECK(z->count == 40 && z->types == 6);
    for (u32 i = 0; i < 40; i++) for (u32 k = 0; k < 3; k++)
        CHECK(z->zone[i].x[k] == cw_vertex[i*3+2-k][0] && z->zone[i].y[k] == cw_vertex[i*3+2-k][1] && z->zone[i].type == cw_type[i]);
    for (u32 c = 0; c < CW_GRID*CW_GRID; c++) {
        u32 at = z->start[c];
        if (cw_cells[c]) for (u32 k = 0; k < *(u32 *)(cw_cell[c]+0x1C); k++)
            if (cw_list[c][k] % 5 != 4) CHECK(z->list[at++] == cw_list[c][k]);
        CHECK(at == z->start[c+1]);
    }
    /* Kept while nothing changed; copied anew for another battle, and when the map had gone in between. */
    u32 maps = g_los_world_of.maps;
    CHECK(los_world_begin() && g_los_world_of.maps == maps);
    void *battle = g_los_battle;
    g_los_battle = cw_scene; CHECK(los_world_begin() && g_los_world_of.maps == maps+1);
    g_los_battle = battle; CHECK(los_world_begin() && g_los_world_of.maps == maps+2);
    cw_floor_root = 0; CHECK(!los_world_begin() && g_los_world_of.failed);
    cw_floor_root = cw_root; CHECK(los_world_begin() && !g_los_world_of.failed && g_los_world_of.maps == maps+3);
    /* A layout that is not what we expect is refused, and stays refused without another copy. */
    u32 kept = cw_type[3];
    cw_type[3] = 6; *(u32 *)(cw_entry[1]+4+0x1C) = 39; maps = g_los_world_of.maps;
    CHECK(!los_world_begin() && !los_world_begin() && g_los_world_of.failed && g_los_world_of.maps == maps+1);
    cw_type[3] = kept; *(u32 *)(cw_entry[1]+4+0x1C) = 40; CHECK(los_world_begin());
    /* The terrain: every page once and let go again, both trees, in slices when time is short. */
    cw_mesh(); g_los_battle = cw_scene; CHECK(los_world_begin()); cw_unpacked = 0;
    CHECK(!los_world_load(counter,0) && !cw_unpacked && !g_los_world_of.failed);
    u32 slices = 0;
    counter_step = 5;
    for (long long from = counter; !los_world_load(from,100); from = counter) { CHECK(!g_los_world_of.failed && slices < 100000); slices++; }
    counter_step = 0;
    const los_faces *f = &g_los_world.faces;
    CHECK(slices > 2 && cw_unpacked == CW_PAGES+2 && !cw_pinned() && los_world_load(0,0));
    CHECK(f->ground == 80*80*2 && f->count == f->ground+CW_PLATES*2 && f->columns == 30 && f->rows == 30);
    /* Its lookup grid: every face in every cell where it has a point, in ascending order. */
    for (u32 i = 0; i < f->count; i += 7) for (u32 k = 0; k < 40; k++) {
        const los_face *t = &f->face[i];
        float a = (float)(k%8)/7, c = (1-a)*(float)(k/8)/4, x = t->x[0]+(t->x[1]-t->x[0])*a+(t->x[2]-t->x[0])*c, y = t->y[0]+(t->y[1]-t->y[0])*a+(t->y[2]-t->y[0])*c;
        u32 cell = los_grid_clamp((int)((y+CW_SIDE)/LOS_FACE_CELL),30)*30+los_grid_clamp((int)((x+CW_SIDE)/LOS_FACE_CELL),30), found = 0;
        for (u32 n = f->start[cell]; n < f->start[cell+1]; n++) { found += f->list[n] == i; CHECK(n == f->start[cell] || f->list[n] > f->list[n-1]); }
        CHECK(found == 1);
    }
    /* Heights: a corner's own, a triangle's in between, the plate's over the ground, the edge's beyond it. */
    for (u32 y = 0; y < CW_NODES; y += 5) for (u32 x = 0; x < CW_NODES; x += 3) {
        float px = -CW_SIDE+(float)x*CW_PITCH, py = -CW_SIDE+(float)y*CW_PITCH, off = los_world_height(&g_los_world,px,py)-cw_ground(px,py);
        CHECK(off < .2f && off > -.2f);
    }
    float third = (cw_ground(0,0)+cw_ground(CW_PITCH,0)+cw_ground(0,CW_PITCH))/3-los_world_height(&g_los_world,500,500);
    CHECK(third < .3f && third > -.3f);
    float plate = cw_ground(-47000,38000)+cw_hills+900-los_world_height(&g_los_world,-44000,39000);
    CHECK(plate < .2f && plate > -.2f);
    CHECK(los_world_height(&g_los_world,CW_SIDE+5000,-CW_SIDE-10) == los_world_height(&g_los_world,CW_SIDE,-CW_SIDE));
    CHECK(world_close(los_world_height(&g_los_world,CW_SIDE+5000,-CW_SIDE-10),cw_ground(CW_SIDE,-CW_SIDE),.2f));
    /* Of layers above one another the topmost counts, whichever comes first (water over the sea floor). */
    static los_world layers;
    los_face layer[2] = {{{0,4000,0},{0,0,4000},{700,700,700}},{{0,4000,0},{0,0,4000},{300,300,300}}};
    u32 layer_start[2] = {0,2}, layer_list[2] = {0,1};
    layers.max[0] = layers.max[1] = 4000;
    layers.faces = (los_faces){{0,0},1,1,layer,2,2,layer_start,layer_list};
    for (u32 i = 0; i < 2; i++) {
        CHECK(world_close(los_world_height(&layers,1000,1000),700,.01f) && !los_world_height(&layers,3500,3500));
        layer_list[0] = 1; layer_list[1] = 0;
    }
    /* A terrain that is not what we expect: refused, with nothing held, until the next map. */
    for (u32 i = 0; i < 16; i++) {
        cw_mesh();
        u32 *at = (u32 *)(cw_tree[0]+0xD8);
        if (i == 0) *(u32 *)cw_ground_part = LOS_FLOOR_MESH+4;
        if (i == 1) cw_tree[0][0x145] = 0;
        if (i == 2) at[0] += 4;                                  /* two tables of different lengths */
        if (i == 3) *(u32 *)(cw_ground_part+0xA8) = 0;
        if (i == 4) ((u32 *)((u8 *)cw_blob[0]+at[3]))[3] = 100;    /* not a multiple of three */
        if (i == 5) cw_bytes[0][3][0] += 2;
        if (i == 6) cw_wide[0][2][50] = 100000;
        if (i == 7) ((float *)(cw_tree[1]+0xA0))[1] = 0;
        if (i == 8) *(u32 *)(cw_tree[0]+0x18) = 0;
        if (i == 9) *(u32 *)cw_objects_part = 0x19569E4;
        if (i == 10) *(u32 *)(cw_floor+0x90) = (u32)cw_floor;      /* an alias of itself */
        if (i == 11) *(u32 *)(cw_union+0x9C) = 17;
        if (i == 12) cw_parts[1] = (u32)cw_objects_part;         /* the ground is not one of the parts */
        if (i == 13) cw_left_out[1] = 1;
        if (i == 14) ((u32 *)(cw_water_part+0x98))[0] = 0x7FC00000;
        if (i == 15) *(u32 *)(cw_union+0xB4) = 0;
        cw_floor_root = 0; los_world_begin(); cw_floor_root = cw_root;
        CHECK(los_world_begin() && !los_world_load(0,1000000000) && g_los_world_of.failed && !cw_pinned());
        CHECK(!los_world_begin());
        CHECK(g_los_world_of.refused_class == (i == 0 ? LOS_FLOOR_MESH+4 : i == 9 ? 0x19569E4 : i == 10 ? LOS_FLOOR_ALIAS : 0));
    }
    /* A map without objects. */
    cw_mesh(); cw_left_out[0] = 1; *(u32 *)(cw_objects_part+0xA8) = 0;
    cw_floor_root = 0; los_world_begin(); cw_floor_root = cw_root;
    CHECK(los_world_begin() && los_world_load(0,1000000000) && f->count == f->ground);
    /* One mesh with both trees and no water, as other TWorldFloors allow: the same triangles. */
    cw_mesh(); *(u32 *)(cw_ground_part+0xAC) = (u32)cw_tree[1];
    *(u32 *)(cw_scene+0x2C) = (u32)cw_ground_part; memcpy(cw_ground_part+0x20,cw_floor+0x20,0x20);
    CHECK(los_world_begin() && los_world_load(0,1000000000) && f->ground == 80*80*2 && f->count == f->ground+CW_PLATES*2 && !g_los_world.water);
    *(u32 *)(cw_scene+0x2C) = (u32)cw_floor; *(u32 *)(cw_ground_part+0xAC) = 0;
    /* Water over part of the ground: heights stop at it. */
    cw_mesh(); cw_floors(4200);
    CHECK(los_world_begin() && los_world_load(0,1000000000) && g_los_world.water == 4200);
    u32 wet = 0;
    for (u32 y = 0; y < CW_NODES; y += 5) for (u32 x = 0; x < CW_NODES; x += 3) {
        float px = -CW_SIDE+(float)x*CW_PITCH, py = -CW_SIDE+(float)y*CW_PITCH, dry = cw_ground(px,py), z = los_world_height(&g_los_world,px,py);
        if (dry < 4199) { CHECK(z == 4200); wet++; } else if (dry > 4201) CHECK(world_close(z,dry,.2f));
    }
    CHECK(wet > 20);
    g_los_battle = battle;
    /* Smoke: used entries only; the epoch moves with any change and rests without one. */
    cw_smoke_at(0,1,2,0); cw_smoke_at(1,10,20,300); cw_smoke_at(2,30,40,500); *(u32 *)(cw_manager+0x18) = 3;
    CHECK(los_world_begin() && los_world_obstacles() && g_los_world.obstacles == 2 && g_los_world.obstacle[1].radius == 500);
    u32 epoch = g_los_world_of.obstacle_epoch;
    CHECK(los_world_obstacles() && g_los_world_of.obstacle_epoch == epoch);
    cw_smoke_at(2,30,40,501); CHECK(los_world_obstacles() && g_los_world_of.obstacle_epoch == epoch+1);
    cw_smoke_at(2,30,40,0); CHECK(los_world_obstacles() && g_los_world_of.obstacle_epoch == epoch+2 && g_los_world.obstacles == 1);
    for (u32 i = 0; i <= LOS_WORLD_OBSTACLES; i++) cw_smoke_at(i,0,0,5);
    *(u32 *)(cw_manager+0x18) = LOS_WORLD_OBSTACLES; CHECK(los_world_obstacles() && g_los_world.obstacles == LOS_WORLD_OBSTACLES);
    *(u32 *)(cw_manager+0x18) = LOS_WORLD_OBSTACLES+1; CHECK(!los_world_obstacles());   /* more than the copy holds */
    *(u32 *)(cw_manager+0x18) = 0; CHECK(los_world_obstacles() && !g_los_world.obstacles);
    cw_end();
}

/* The first face between two points, as a share of the way, by trying them all; above 1 when there is none. */
static double cw_first_face(const float *eye, const float *to)
{
    double best = 2, d[3] = {(double)to[0]-eye[0],(double)to[1]-eye[1],(double)to[2]-eye[2]};
    for (u32 i = 0; i < g_los_world.faces.count; i++) {
        const los_face *f = &g_los_world.faces.face[i];
        double e[3] = {(double)f->x[1]-f->x[0],(double)f->y[1]-f->y[0],(double)f->z[1]-f->z[0]}, g[3] = {(double)f->x[2]-f->x[0],(double)f->y[2]-f->y[0],(double)f->z[2]-f->z[0]};
        double p[3] = {d[1]*g[2]-d[2]*g[1],d[2]*g[0]-d[0]*g[2],d[0]*g[1]-d[1]*g[0]}, det = e[0]*p[0]+e[1]*p[1]+e[2]*p[2];
        if (det < 1e-6 && det > -1e-6) continue;
        double s[3] = {eye[0]-f->x[0],eye[1]-f->y[0],eye[2]-f->z[0]}, u = (s[0]*p[0]+s[1]*p[1]+s[2]*p[2])/det;
        if (u < 0 || u > 1) continue;
        double q[3] = {s[1]*e[2]-s[2]*e[1],s[2]*e[0]-s[0]*e[2],s[0]*e[1]-s[1]*e[0]}, v = (d[0]*q[0]+d[1]*q[1]+d[2]*q[2])/det;
        if (v < 0 || u+v > 1) continue;
        double t = (g[0]*q[0]+g[1]*q[1]+g[2]*q[2])/det;
        if (t >= 0 && t < best) best = t;
    }
    return best;
}
/* The terrain ray against every face, one by one: rays along the axes, short ones, ones that leave the map, and ones under
 * and over the plates. */
static void check_relief_ray(void)
{
    cw_begin(); cw_zones(0,1); cw_hills = 2500; cw_load();
    u32 seed = 99, hits = 0, clear = 0, objects = 0, graze = 0;
    for (u32 i = 0; i < 4000; i++) {
        float eye[3], to[3];
        for (u32 k = 0; k < 2; k++) { eye[k] = (float)(CW_ROLL(120000))-60000; to[k] = (float)(CW_ROLL(126000))-63000; }
        if (i % 9 == 0) to[0] = eye[0];
        if (i % 9 == 1) to[1] = eye[1];
        if (i % 9 == 2) { to[0] = eye[0]+(float)(CW_ROLL(900))-450; to[1] = eye[1]+(float)(CW_ROLL(900))-450; }
        eye[2] = los_world_height(&g_los_world,eye[0],eye[1])+20+(float)(CW_ROLL(1500));
        to[2] = los_world_height(&g_los_world,to[0],to[1])+20+(float)(CW_ROLL(1500));
        if (i % 9 == 3) eye[2] += 4000;
        if (i % 9 == 4) {                                       /* through a plate: from below it to above it */
            u32 n = i/9%CW_PLATES; float x = (float)n*17000-47000, y = 38000-(float)n*15000, z = cw_ground(x,y)+cw_hills+900;
            eye[0] = x+3000-(float)(CW_ROLL(4000)); eye[1] = y+(float)(CW_ROLL(2500)); eye[2] = z-400;
            to[0] = x+3000+(float)(CW_ROLL(4000)); to[1] = y+(float)(CW_ROLL(2500)); to[2] = z+400;
        }
        float nearest = los_trace_relief(&g_los_world,eye,to), x = to[0]-eye[0], y = to[1]-eye[1], length = wg_sqrt(x*x+y*y);
        double exact = cw_first_face(eye,to), off = (exact-nearest)*length;
        if ((exact < 1) != (nearest < 1)) { graze++; continue; }
        if (exact >= 1) { clear++; continue; }
        hits++; CHECK(off < 1 && off > -1);
        u32 all = g_los_world.faces.count; g_los_world.faces.count = g_los_world.faces.ground;
        objects += cw_first_face(eye,to) > exact; g_los_world.faces.count = all;
    }
    CHECK(hits > 1000 && clear > 300 && objects > 100 && graze < 3);
    cw_end();
}

/* An engine that sees the world as the tracer does, behind the calls los_ground_trace makes: what is compared is
 * everything from there to the verdict. cw_wrong: 1 misses all terrain, 2 all zones. */
static los_tracer cw_mirror;
static u32 cw_wrong;
static los_type_rules cw_rules;
static float cw_high[LOS_TYPES];
static u8 THISCALL cw_terrain(void *self,const float *from,const float *to,float *hit,int flag)
{
    (void)self; (void)flag;
    if (cw_wrong == 1) return 0;
    if (from[2] == 1000000) { hit[0] = from[0]; hit[1] = from[1]; hit[2] = los_world_height(&g_los_world,from[0],from[1]); return 1; }
    float nearest = los_trace_relief(&g_los_world,from,to);
    for (u32 i = 0; i < 3; i++) hit[i] = from[i]+(to[i]-from[i])*nearest;
    return nearest < 1;
}
static void THISCALL cw_cells_of(void *self,void *cells,const float *from,const float *to) { (void)self; (void)cells; (void)from; (void)to; }
static void __attribute__((cdecl)) cw_walk(void *scratch,const float *from,const float *to,void *runs,
    int relief,int ground,int zero,int flags,void *extra,void *cells)
{
    (void)scratch; (void)ground; (void)zero; (void)flags; (void)extra; (void)cells;
    int done;
    cw_mirror.stamp = g_los_tracer.stamp; cw_mirror.now = g_los_tracer.now;
    done = los_trace_walk(&cw_mirror,&g_los_world,&cw_rules,from,to,relief);
    g_los_tracer.now = cw_mirror.now;
    CHECK(done == LOS_TRACE_OK);
    static u32 none[2];
    *(u32 *)((u8 *)runs+0x8C) = cw_wrong == 2 ? 0 : cw_mirror.stretches;
    *(u32 *)((u8 *)runs+0x88) = cw_wrong == 2 ? (u32)none : (u32)cw_mirror.stretch;
}
static fn_los_terrain cw_kept_terrain; static fn_los_cells cw_kept_cells; static fn_los_walk cw_kept_walk;
static void cw_mirror_engine(int on)
{
    if (on) {
        cw_kept_terrain = g_world_terrain; cw_kept_cells = g_los_cells; cw_kept_walk = g_los_walk;
        g_world_terrain = cw_terrain; g_los_cells = cw_cells_of; g_los_walk = cw_walk;
    } else { g_world_terrain = cw_kept_terrain; g_los_cells = cw_kept_cells; g_los_walk = cw_kept_walk; }
}
static void cw_context(los_ground_context *c)
{
    memset(c,0,sizeof *c);
    c->relief = c->obstacles = 1; c->kind = shooter_kind; c->range = 40000;
}
static void cw_point(u32 *state, los_ground_context *c, float *endpoint)
{
    u32 seed = *state;
    for (u32 k = 0; k < 2; k++) { c->eye[k] = (float)(CW_ROLL(100000))-50000; endpoint[k] = c->eye[k]+(float)(CW_ROLL(60000))-30000; }
    c->eye[2] = los_world_height(&g_los_world,c->eye[0],c->eye[1]);
    endpoint[2] = los_world_height(&g_los_world,endpoint[0],endpoint[1]);
    c->eye[2] += (float)(CW_ROLL(2500));
    *state = seed;
}
static void check_tracer_verdicts(void)
{
    cw_begin(); cw_zones(60,3); cw_hills = 250; cw_smoke_at(0,5000,-3000,6000); cw_smoke_at(1,-20000,9000,8000);
    *(u32 *)(cw_manager+0x18) = 2;
    cw_load(); CHECK(los_world_obstacles());
    los_world_rules(&cw_rules,cw_high,shooter_kind);
    CHECK(cw_rules.canopy[los_type_index(2)] == 700 && cw_rules.costly[los_type_index(2)] && cw_rules.hard[los_type_index(4)]);
    CHECK(cw_rules.cost[los_type_index(8)] == 5 && !cw_rules.canopy[los_type_index(16)]);
    cw_mirror_engine(1);
    los_ground_context c; cw_context(&c);
    u32 seed = 5, seen = 0, hidden = 0, by_zones = 0;
    for (u32 i = 0; i < 6000; i++) {
        float endpoint[3]; u8 blocked;
        cw_point(&seed,&c,endpoint);
        c.relief = i % 7 != 0; minimum_range = i % 5 ? 0 : 9000;
        los_trace_query q = {{c.eye[0],c.eye[1],c.eye[2]},{endpoint[0],endpoint[1],endpoint[2]+520},c.range,minimum_range,c.relief};
        los_trace_result r;
        int done = los_trace(&g_los_tracer,&g_los_world,&cw_rules,&q,0,&r);
        CHECK(done == LOS_TRACE_OK);
        u32 state = los_ground_classify_from(&c,c.eye,endpoint,g_los_ground_offset);
        CHECK(state == r.state);
        float range = los_ground_trace(&c,c.eye,endpoint,g_los_ground_offset,&blocked,1), off = range-r.range;
        CHECK(blocked == r.blocked && off < .5f && off > -.5f);
        if (state == 1) seen++; else { hidden++; by_zones += r.relief < 0; }
    }
    CHECK(seen > 800 && hidden > 800 && by_zones > 200);
    minimum_range = 0;
    cw_mirror_engine(0); cw_end();
}

/* The check end to end: it agrees with an engine that sees the same world, and tells apart one that misses hills from one
 * that misses zones. The queue keeps what the budget leaves, and drops what smoke has overtaken. */
static void check_comparison(void)
{
    cw_begin(); cw_zones(60,3); cw_hills = 1200; *(u32 *)(cw_manager+0x18) = 0;
    los_ground_context c; cw_context(&c);
    float endpoint[3];
    u32 seed = 11;
    counter_step = 0; g_los_check = 0;
    cw_load(); CHECK(los_world_obstacles());
    los_world_rules(&cw_rules,cw_high,shooter_kind);
    cw_mirror_engine(1);
    cw_point(&seed,&c,endpoint); los_ground_classify_from(&c,c.eye,endpoint,g_los_ground_offset); los_check_run();
    CHECK(!g_los_checks.head && !g_los_check_stats.game_calls);   /* off: nothing noted */
    g_los_check = 1;
    los_ground_classify_from(&c,c.eye,endpoint,g_los_ground_offset); los_check_run();
    CHECK(g_los_checks.head == g_los_checks.tail && g_los_check_stats.map == g_los_world_of.maps && !g_los_check_stats.points);
    logged_length = 0;
    for (cw_wrong = 0; cw_wrong < 3; cw_wrong++) {
        u32 points = g_los_check_stats.points, agree = g_los_check_stats.agree;
        u32 terrain = g_los_check_stats.terrain, zones = g_los_check_stats.zones;
        for (u32 i = 0; i < 3000; i++) {
            cw_point(&seed,&c,endpoint);
            los_ground_classify_from(&c,c.eye,endpoint,g_los_ground_offset);
            if (i % 300 == 299) { tick += 400; los_check_run(); }
        }
        CHECK(g_los_check_stats.points == points+3000 && g_los_checks.tail == g_los_checks.head);
        u32 differ = 3000-(g_los_check_stats.agree-agree);
        if (!cw_wrong) CHECK(!differ && !g_los_check_stats.only_game && !g_los_check_stats.only_tracer);
        if (cw_wrong == 1) CHECK(differ > 200 && g_los_check_stats.terrain-terrain == differ && g_los_check_stats.zones == zones);
        if (cw_wrong == 2) CHECK(differ > 200 && g_los_check_stats.zones-zones == differ && g_los_check_stats.terrain == terrain);
    }
    cw_wrong = 0;
    CHECK(g_los_check_stats.only_game && !g_los_check_stats.only_tracer && g_los_check_stats.details >= 6 && g_los_check_stats.details <= 9);   /* 8 s: one a second */
    CHECK(g_los_check_stats.height_worst < .1f);
    CHECK(!g_los_check_stats.skipped && !g_los_check_stats.stale && logged_length > 1000);
    /* Out of time: the rest waits. */
    for (u32 i = 0; i < 600; i++) { cw_point(&seed,&c,endpoint); los_ground_classify_from(&c,c.eye,endpoint,g_los_ground_offset); }
    counter_step = 20; los_check_run(); counter_step = 0;
    u32 left = g_los_checks.head-g_los_checks.tail;
    CHECK(left > 100 && left < 600);
    /* Smoke appears: what waited was answered without it. */
    cw_smoke_at(0,5000,-3000,6000); *(u32 *)(cw_manager+0x18) = 1;
    los_check_run(); CHECK(g_los_check_stats.stale == left && g_los_checks.tail == g_los_checks.head);
    /* More than the queue holds is counted, not kept. */
    for (u32 i = 0; i < LOS_CHECK_QUEUE+50; i++) los_ground_classify_from(&c,c.eye,endpoint,g_los_ground_offset);
    CHECK(g_los_check_stats.waiting == 50 && !g_los_check_stats.skipped);
    /* The next map starts from nothing; a map that cannot be copied says so once. */
    void *battle = g_los_battle;
    g_los_battle = cw_scene; los_check_run();
    CHECK(!g_los_check_stats.points && !g_los_check_stats.skipped && g_los_checks.tail == g_los_checks.head);
    g_los_battle = battle; cw_floor_root = 0; u32 length = 0;
    for (u32 i = 0; i < 3; i++) {
        g_los_check = 0; g_los_check = 1; los_check_note(&c,c.eye,endpoint,g_los_ground_offset,1,0);
        los_check_run(); if (!i) length = logged_length; else CHECK(logged_length == length);
    }
    cw_floor_root = cw_root;
    g_los_check = 0; cw_mirror_engine(0); cw_end();
}

/* Beyond the border a ray down meets only the water: the ground asked for there is the edge's. */
static u32 cw_past_edge;
static u8 THISCALL cw_edge_terrain(void *self,const float *from,const float *to,float *hit,int flag)
{
    (void)self; (void)to; (void)flag;
    int past = from[0] <= -CW_SIDE || from[0] >= CW_SIDE || from[1] <= -CW_SIDE || from[1] >= CW_SIDE;
    cw_past_edge += (u32)past;
    hit[0] = from[0]; hit[1] = from[1]; hit[2] = past ? -40000 : 1000+from[0]*.01f+from[1]*.02f;
    return 1;
}
static void check_border(void)
{
    cw_begin(); cw_past_edge = 0; tick += 1000;
    fn_los_terrain kept = g_world_terrain; g_world_terrain = cw_edge_terrain;
    float z;
    CHECK(los_ground_height(100,-300,&z) && world_close(z,995,.01f));
    CHECK(los_ground_height(CW_SIDE+70000,0,&z) && world_close(z,1600,.1f));
    CHECK(los_ground_height(-CW_SIDE-1,CW_SIDE+5,&z) && world_close(z,1600,.1f));
    CHECK(los_ground_height(CW_SIDE,-CW_SIDE,&z) && world_close(z,400,.1f) && !cw_past_edge);
    /* Another map at the same addresses is noticed in time; without a readable border the game's own answer stands. */
    *(float *)(cw_floor+0x30) = 20000; tick += WORLD_EDGES_MS;
    CHECK(los_ground_height(50000,0,&z) && world_close(z,1200,.1f));
    *(float *)(cw_floor+0x30) = -CW_SIDE; tick += WORLD_EDGES_MS;
    CHECK(los_ground_height(50000,0,&z) && world_close(z,1500,.1f) && !cw_past_edge);
    *(float *)(cw_floor+0x30) = CW_SIDE; cw_floor_root = 0; tick += WORLD_EDGES_MS;
    CHECK(los_ground_height(CW_SIDE+70000,0,&z) && z == -40000 && cw_past_edge == 1);
    cw_floor_root = cw_root; g_world_terrain = kept;
    cw_end();
}

/* The radial sweep against the tracer, one ray per lattice point: every point needed is answered, and no other; the
 * answers differ only here and there, next to a boundary, since a point may lie a quarter of a cell beside its spoke. */
static u8 cw_swept[LOS_OVERLAY_MAX_POINTS], cw_again[LOS_OVERLAY_MAX_POINTS], cw_traced[LOS_OVERLAY_MAX_POINTS];
static los_sweep_scratch cw_scratch[2];
static los_tracer cw_second;
static void cw_sweep_query(los_sweep_query *q, u32 cells, float x, float y, float up, float radius)
{
    memset(q,0,sizeof *q);
    q->density = LOS_SWEEP_DENSITY; q->cells = cells; q->stride = 4; q->radius = q->range = radius; q->relief = 1; q->step = 2*radius/(float)(cells-2);
    q->origin[0] = q->eye[0] = x; q->origin[1] = q->eye[1] = y;
    for (u32 i = 0; i < 2; i++) q->grid[i] = (float)los_world_floor(q->origin[i]/q->step+.5f)*q->step;
    q->eye[2] = los_world_height(&g_los_world,x,y)+up;
}
static struct { u32 points, differ, inside, seen, hidden, outside; } cw_found;
/* What every lattice point should be, by one ray each. 0: not needed. */
static void cw_reference(const los_sweep_query *q, u8 *state)
{
    u32 width = q->cells+1;
    for (u32 i = 0; i < width*width; i++) {
        u32 x = i%width, y = i/width, level = 1;
        float p[2] = {q->grid[0]+(float)((int)x-(int)q->cells/2)*q->step,q->grid[1]+(float)((int)y-(int)q->cells/2)*q->step}, h;
        float rx = p[0]-q->origin[0], ry = p[1]-q->origin[1], far = rx*rx+ry*ry;
        while (level < q->stride && x%(level*2) == 0 && y%(level*2) == 0) level *= 2;
        float guard = q->radius+q->step*(float)level*1.414214f;
        state[i] = 0;
        if (far > guard*guard) continue;
        if (far > q->radius*q->radius) { float s = q->radius*.99999988f/wg_sqrt(far); p[0] = q->origin[0]+rx*s; p[1] = q->origin[1]+ry*s; }
        /* Beyond the border the ground goes on at the edge's height. */
        cw_found.outside += p[0] < -CW_SIDE || p[0] > CW_SIDE || p[1] < -CW_SIDE || p[1] > CW_SIDE;
        h = los_world_height(&g_los_world,p[0],p[1]);
        los_trace_query ray = {{q->eye[0],q->eye[1],q->eye[2]},{p[0],p[1],h+520},q->range,q->minimum,q->relief};
        los_trace_result r; int done = los_trace(&g_los_tracer,&g_los_world,&cw_rules,&ray,0,&r);
        CHECK(done == LOS_TRACE_OK);
        state[i] = (u8)r.state;
    }
}
static void cw_sweep(const los_sweep_query *q, u8 *state)
{
    cw_scratch[0].tracer = &g_los_tracer;
    for (u32 i = 0; i < los_sweep_spokes(q); i++) CHECK(los_sweep_spoke(&cw_scratch[0],&g_los_world,&cw_rules,q,i,state));
    los_sweep_centre(&g_los_tracer,&g_los_world,&cw_rules,q,state);
}
static void cw_compare_sweep(const los_sweep_query *q, int orders)
{
    u32 width = q->cells+1;
    cw_reference(q,cw_traced);
    memset(cw_swept,0,sizeof cw_swept); cw_sweep(q,cw_swept);
    if (orders) {
        /* Any order, with scratch of their own: the same answers. */
        memset(cw_again,0,sizeof cw_again);
        cw_second.stamp = VirtualAlloc(0,300*4,0,0); cw_scratch[1].tracer = &cw_second; cw_second.now = 0;
        for (u32 i = los_sweep_spokes(q); i-- > 0;)
            CHECK(los_sweep_spoke(&cw_scratch[i%3 == 0],&g_los_world,&cw_rules,q,i,cw_again));
        los_sweep_centre(&cw_second,&g_los_world,&cw_rules,q,cw_again);
        CHECK(!memcmp(cw_swept,cw_again,width*width));
    }
    for (u32 i = 0; i < width*width; i++) {
        CHECK((cw_traced[i] == 0) == (cw_swept[i] == 0));
        if (cw_traced[i] != 1 && cw_traced[i] != 2) continue;
        cw_found.points++; if (cw_traced[i] == 1) cw_found.seen++; else cw_found.hidden++;
        if (cw_traced[i] == cw_swept[i]) continue;
        cw_found.differ++;
        int boundary = 0;
        for (int v = -1; v < 2; v++) for (int u = -1; u < 2; u++) {
            int n = (int)i+v*(int)width+u;
            boundary |= n >= 0 && n < (int)(width*width) && cw_traced[n] == 3-cw_traced[i];
        }
        cw_found.inside += !boundary;
    }
}
static void cw_sweep_map(u32 zones, float hills)
{
    cw_begin(); cw_zones(zones,3); cw_hills = hills; cw_smoke_at(0,5000,-3000,6000); cw_smoke_at(1,-20000,9000,8000);
    *(u32 *)(cw_manager+0x18) = 2;
    cw_load(); CHECK(los_world_obstacles() && los_world_rules(&cw_rules,cw_high,shooter_kind));
}
/* Forest costs a helicopter more the higher it flies, and a vehicle always the same. */
static void check_height_cost(void)
{
    u32 kept = shooter_kind;
    cw_sweep_map(40,300);
    for (shooter_kind = 2; shooter_kind <= 4; shooter_kind += 2) for (u32 i = 0; i <= 4; i++) {
        const los_type_rules *r = los_world_rules_for(shooter_kind,(float)i/4);
        CHECK(r && world_close(r->cost[los_type_index(2)],shooter_kind == 4 ? 2+(float)i/4 : 2,.0001f) && r->canopy[los_type_index(2)] == 700);
    }
    shooter_kind = kept; cw_end();
}
static void check_sweep(void)
{
    static const struct { u32 cells; float x, y, up, radius; } cases[] = {
        {256,1234,-777,520,40000}, {256,-14000,9100,3000,55000}, {256,300,200,9000,75000},   /* the last two past 700 m */
        {256,8000,8000,2500,40000}, {128,-52000,41000,2500,30000}, {256,59000,-59000,6000,60000}, {64,0,0,2500,40000}};
    los_sweep_query q;
    memset(&cw_found,0,sizeof cw_found);
    cw_sweep_map(60,500);
    for (u32 c = 0; c < 4*sizeof cases/sizeof cases[0]; c++) {
        u32 at = c%(sizeof cases/sizeof cases[0]), variant = c/(sizeof cases/sizeof cases[0]);
        cw_sweep_query(&q,cases[at].cells,cases[at].x,cases[at].y,cases[at].up,cases[at].radius);
        if (at == 3) { q.eye[0] = q.origin[0] = q.grid[0]; q.eye[1] = q.origin[1] = q.grid[1]; }   /* right on a lattice point */
        if (variant == 1) { q.eye[0] += 700; q.eye[1] -= 400; }   /* a garrison sees from beside the disk's centre */
        if (variant == 2) q.relief = 0;
        if (variant == 3) { q.minimum = 9000; q.range *= .6f; }
        cw_compare_sweep(&q,1);
    }
    CHECK(cw_found.points > 500000 && cw_found.seen > cw_found.points/10 && cw_found.hidden > cw_found.points/10 && cw_found.outside > 1000);
    printf("Radial sweep: %u points, %.2f%% differ from one ray each, %.3f%% away from a boundary\n",cw_found.points,
           100.*cw_found.differ/cw_found.points,100.*cw_found.inside/cw_found.points);
    CHECK(cw_found.differ < cw_found.points/700 && cw_found.inside < cw_found.points/7000);
    /* With the spokes so close that every point is as good as on one, only the rules themselves could still differ. Each
     * group is a map and an eye where one of them decides much. */
    static const struct { const char *of; u32 zones; float hills, up, radius, range, minimum; } groups[] = {
        {"hills",0,700,520,50000,50000,0}, {"hills under a minimum range",0,700,520,40000,40000,15000},
        {"zones",60,60,520,50000,50000,0}, {"zones far off",60,900,1500,80000,80000,0}, {"eyes in cover",60,60,200,50000,50000,0},
        {"large forests past 700 m",20,1500,1800,80000,200000,0}, {"eyes under a plate",1,300,520,30000,30000,0}};
    for (u32 g = 0; g < sizeof groups/sizeof groups[0]; g++) {
        memset(&cw_found,0,sizeof cw_found);
        cw_zone_scale = groups[g].zones == 20 ? 4 : 1;
        cw_sweep_map(groups[g].zones,groups[g].hills);
        cw_zone_scale = 1;
        for (u32 i = 0; i < 6; i++) {
            /* Eyes in the open, in forest and in a town alike. */
            float x = i < 2 ? (float)i*9000-4000 : cw_vertex[i*9+2][0]+900, y = i < 2 ? 3000-(float)i*7000 : cw_vertex[i*9+2][1]+200;
            if (groups[g].zones == 1) { x = (float)i*17000-44500; y = 39200-(float)i*15000; }
            else if (i >= 2 && !groups[g].zones) { x = (float)i*8000-30000; y = (float)i*5000-11000; }
            cw_sweep_query(&q,64,x,y,groups[g].up,groups[g].radius);
            if (groups[g].zones == 1) q.eye[2] = cw_ground((float)i*17000-47000,38000-(float)i*15000)+cw_hills+900-250;
            q.density = 512; q.range = groups[g].range; q.minimum = groups[g].minimum;
            cw_compare_sweep(&q,0);
        }
        if (cw_found.differ > 8) printf("  closely spaced, %s: %u of %u points differ\n",groups[g].of,cw_found.differ,cw_found.points);
        CHECK(cw_found.hidden > cw_found.points/20 && cw_found.seen > cw_found.points/50);
        CHECK(cw_found.differ <= 8);
    }
    cw_end();
}

/* The comparison in game: takes the engine's finished mesh, works in slices, and reports; a mesh that smoke or another map
 * has overtaken is dropped. */
static void check_sweep_comparison(void)
{
    cw_begin(); cw_zones(60,3); cw_hills = 500; *(u32 *)(cw_manager+0x18) = 0;
    cw_load(); CHECK(los_world_obstacles() && los_world_rules(&cw_rules,cw_high,shooter_kind));
    los_sweep_query q; cw_sweep_query(&q,128,1234,-777,2500,40000);
    los_overlay_header *h = &g_los_overlay_work.header, kept = *h;
    memset(h,0,sizeof *h);
    h->cells = 128; h->step = q.step; h->radius = q.radius; h->active = h->mesh = 1; h->started_tick = 77001;
    for (u32 i = 0; i < 2; i++) { h->grid[i] = q.grid[i]; h->origin[i] = q.origin[i]; }
    memcpy(h->eye,q.eye,12);
    q.stride = los_overlay_frame_stride(&g_los_overlay_work);
    memset(cw_swept,0,sizeof cw_swept); cw_sweep(&q,cw_swept);
    for (u32 i = 0; i < 129*129; i++) g_los_overlay_work.points[i].state = cw_swept[i] ? cw_swept[i] : 4;
    los_ground_context c; cw_context(&c);
    memcpy(c.eye,q.eye,12);
    memset(&g_los_sweep_job,0,sizeof g_los_sweep_job); memset(&g_los_sweep_stats,0,sizeof g_los_sweep_stats);
    g_los_check = 1; counter_step = 0; logged_length = 0;
    los_check_note(&c,c.eye,c.eye,g_los_ground_offset,1,0); los_check_run();       /* a new map for the check */
    los_check_note(&c,c.eye,c.eye,g_los_ground_offset,1,0); los_check_run();
    CHECK(!g_los_sweep_job.active && !g_los_sweep_stats.sweeps);   /* the engine is not done */
    h->complete = 1; counter_step = 40; los_check_run();
    CHECK(g_los_sweep_job.active);                                 /* out of time: continues next time, also when nothing else waits */
    u32 calls = 1; h->started_tick = 77002; h->complete = 0;       /* meanwhile the engine starts over */
    while (g_los_sweep_job.active && calls < 500) { los_check_run(); calls++; }
    CHECK(calls > 3 && calls < 500 && g_los_sweep_stats.sweeps == 1 && g_los_sweep_stats.points > 10000);
    CHECK(g_los_sweep_stats.same == g_los_sweep_stats.points && logged_length > 100);
    /* A moving mesh: only the points the engine answered count. */
    for (u32 i = 0; i < 129*129; i++) if (i%5) g_los_overlay_work.points[i].state = 0;
    u32 full = g_los_sweep_stats.points;
    counter_step = 0; h->complete = h->adaptive = 1; h->started_tick = 77010;
    los_check_note(&c,c.eye,c.eye,g_los_ground_offset,1,0); los_check_run();
    CHECK(g_los_sweep_stats.sweeps == 2 && g_los_sweep_stats.same == g_los_sweep_stats.points);
    CHECK(g_los_sweep_stats.points-full > full/6 && g_los_sweep_stats.points-full < full/4);
    for (u32 i = 0; i < 129*129; i++) g_los_overlay_work.points[i].state = cw_swept[i] ? cw_swept[i] : 4;
    h->adaptive = 0; g_los_sweep_stats.sweeps = 1;
    /* Another answer inside an area is told with its place. */
    counter_step = 0; h->complete = 1; h->started_tick = 77003;
    los_check_note(&c,c.eye,c.eye,g_los_ground_offset,1,0);
    u32 wrong = 0;
    for (u32 i = 129*20; i < 129*100 && !wrong; i++) {
        int alone = cw_swept[i] == 2;
        for (int v = -1; v < 2; v++) for (int u = -1; u < 2; u++) alone &= cw_swept[(int)i+v*129+u] == 2;
        if (alone) wrong = i;
    }
    g_los_overlay_work.points[wrong].state = 1;
    los_check_run();
    CHECK(wrong && g_los_sweep_stats.sweeps == 2 && g_los_sweep_stats.same == g_los_sweep_stats.points-1);
    /* The changed point has hidden neighbours, so by the engine's mesh it is on a boundary. */
    CHECK(!g_los_sweep_stats.details);
    for (int v = -1; v < 2; v++) for (int u = -1; u < 2; u++) g_los_overlay_work.points[(int)wrong+v*129+u].state = 1;
    h->started_tick = 77004; los_check_note(&c,c.eye,c.eye,g_los_ground_offset,1,0); los_check_run();
    CHECK(g_los_sweep_stats.sweeps == 3 && g_los_sweep_stats.details == 1);
    /* Smoke while the engine worked on its mesh, then while the sweep did: both dropped. */
    h->started_tick = 77005; h->complete = 0; los_check_note(&c,c.eye,c.eye,g_los_ground_offset,1,0); los_check_run();
    cw_smoke_at(0,5000,-3000,6000); *(u32 *)(cw_manager+0x18) = 1;
    h->complete = 1; los_check_run(); CHECK(g_los_sweep_stats.dropped == 1 && g_los_sweep_stats.sweeps == 3);
    h->started_tick = 77006; counter_step = 40; los_check_note(&c,c.eye,c.eye,g_los_ground_offset,1,0); los_check_run();
    CHECK(g_los_sweep_job.active);
    *(u32 *)(cw_manager+0x18) = 0; los_check_run(); CHECK(!g_los_sweep_job.active && g_los_sweep_stats.dropped == 2);
    /* A garrison: seen from any of its positions. */
    counter_step = 0; h->started_tick = 77007; c.garrison.count = 2;
    memcpy(c.garrison.eye[0],q.eye,12); memcpy(c.garrison.eye[1],q.eye,12); c.garrison.eye[1][0] += 3000; c.garrison.eye[1][2] += 2000;
    los_check_note(&c,c.eye,c.eye,g_los_ground_offset,1,0); los_check_run();
    CHECK(g_los_sweep_stats.sweeps == 4);
    u32 more = 0;
    for (u32 i = 0; i < 129*129; i++) { if (cw_swept[i] == 1) CHECK(g_los_sweep_ours[i] == 1); more += cw_swept[i] == 2 && g_los_sweep_ours[i] == 1; }
    CHECK(more > 100);
    char *line = logged; for (char *p = logged; *p; p++) if (p[0] == '\n' && p[1] == 'd') { *p = 0; if (line == logged) puts(line); line = p+1; }
    g_los_check = 0; *h = kept; g_los_sweep_job.noted = 0; cw_end();
}

/* The mesh from our own copy, against the engine's sweep over the same lattice point by point (the mirrored engine: the
 * tracer, which check_tracer_verdicts holds to the engine's own rules). */
static los_unit mj_unit;
static los_ground_context mj_ground;
static los_detection_profile mj_rings;
static float mj_radius = 30000;
static void mj_at(float x, float y, float up)
{
    memset(&mj_unit,0,sizeof mj_unit); mj_unit.id = 7; mj_unit.spatial_kind = 2; mj_unit.has_position = 1;
    mj_unit.position[0] = mj_unit.eye[0] = x; mj_unit.position[1] = mj_unit.eye[1] = y;
    mj_unit.position[2] = los_world_height(&g_los_world,x,y); mj_unit.eye[2] = mj_unit.position[2]+up;
    cw_context(&mj_ground);
    memcpy(mj_ground.snapshot,mj_unit.position,12); memcpy(mj_ground.eye,mj_unit.eye,12);
}
static int mj_update(void) { tick += 16; counter += 16000; return los_mesh_update(&mj_unit,&mj_ground,&mj_rings,mj_radius,counter); }
/* Until the mesh for what is asked now is published: nothing under way, and nothing started for longer than the period. */
static void mj_settle(void)
{
    u32 calls = 0, quiet = 0;
    while (quiet*16 <= LOS_MESH_PERIOD_MS && ++calls < 5000 && !failed) {
        u32 started = g_los_mesh_job.started;
        CHECK(mj_update());
        if (g_los_work.threads) for (u32 spin = 0; LOS_GET(running) && spin < 100000000; spin++) sched_yield();
        quiet = LOS_GET(running) || g_los_mesh_job.pending || g_los_mesh_job.soft || g_los_mesh_job.started != started ? 0 : quiet+1;
    }
    CHECK(calls < 5000 && g_los_mesh_job.have && g_los_overlay_published.header.started_tick == g_los_mesh_job.started);
}
static void mj_compare(const char *of)
{
    const los_overlay_frame *ours = &g_los_overlay_published;
    los_overlay_frame *engine = &g_los_overlay_work;
    const los_overlay_header *h = &ours->header;
    CHECK(h->active && h->complete && h->mesh && !h->adaptive && h->cells == g_los_overlay_cells && h->shooter_id == 7 && !h->edge_overflow);
    los_overlay_begin(&mj_unit,mj_ground.snapshot,mj_radius,g_los_overlay_cells,tick,0,&mj_rings,1);
    CHECK(engine->header.step == h->step && !memcmp(engine->header.grid,h->grid,8) && !memcmp(engine->header.origin,h->origin,12));
    u32 count = los_overlay_point_count(engine), all = count+los_overlay_decoration_points(engine), points = 0, differ = 0, inside = 0, hidden = 0;
    for (u32 i = 0; i < all; i++) los_overlay_sample(engine,i,&mj_ground);
    for (u32 i = 0; i < count; i++) {
        const world_overlay_point *a = &ours->points[i], *b = &engine->points[i];
        CHECK((a->state == 4) == (b->state == 4) && a->state != 0 && a->state != 3);
        if (a->state == 4) continue;
        points++; hidden += a->state == 2; differ += a->state != b->state;
        if (a->state != b->state) inside += !los_mesh_boundary(ours,i) && !los_mesh_boundary(engine,i);
        CHECK(world_close(a->position[0],b->position[0],.01f) && world_close(a->position[1],b->position[1],.01f) && world_close(a->position[2],b->position[2],1.5f));
    }
    for (u32 i = 0; i < los_overlay_ring_points(engine); i++) for (u32 k = 0; k < 3; k++)
        CHECK(ours->ring[i].state == engine->ring[i].state && world_close(ours->ring[i].position[k],engine->ring[i].position[k],1.5f));
    for (u32 i = 0; i < mj_rings.count*4; i++) for (u32 k = 0; k < 3; k++)
        CHECK(ours->labels[i].state == 1 && world_close(ours->labels[i].position[k],engine->labels[i].position[k],1.5f));
    /* It is drawn by its depths: the line runs where they pass 0, and only next to where the answers change does a point show
     * as the other. No edges are traced. */
    u32 width = h->cells+1, line = 0, other = 0, far = 0, off = 0, parted = 0;
    CHECK(h->field && !h->edge_count);
    for (u32 i = 0; i < count; i++) {
        const world_overlay_point *b = &ours->points[i];
        u32 x = i%width, y = i/width, drawn = los_overlay_drawn(ours,i);
        CHECK(b->state == 4 ? drawn == 4 : drawn == (ours->depth[i] > 0 ? 2 : 1));
        float bx = b->position[0]-h->origin[0], by = b->position[1]-h->origin[1], within = h->radius-2*h->step;
        if (b->state == 4 || bx*bx+by*by > within*within) continue;
        other += drawn != b->state; far += drawn != b->state && !los_mesh_boundary(ours,i);
        for (u32 k = 0; k < 3; k++) {
            if (k == 0 ? !x : k == 1 ? !y : !y || x == width-1) continue;
            u32 n = k == 0 ? i-1 : k == 1 ? i-width : i-width+1;
            parted += (ours->points[n].state == 1 && b->state == 2) || (ours->points[n].state == 2 && b->state == 1);
            if (los_overlay_drawn(ours,n)+drawn != 3) continue;
            const world_overlay_point *a = &ours->points[n];
            world_overlay_point at;
            CHECK(los_contour_crossing(ours,n,i,&at));
            for (u32 j = 0; j < 3; j++) {
                float low = a->position[j] < b->position[j] ? a->position[j] : b->position[j], high = a->position[j]+b->position[j]-low;
                CHECK(at.position[j] >= low-.1f && at.position[j] <= high+.1f);
            }
            line++; off += !los_mesh_boundary(ours,n) && !los_mesh_boundary(ours,i);
        }
    }
    printf("Own mesh, %s: %u points, %u hidden, %u differ from the engine's, %u away from a boundary; line %u, %u drawn as the other, %u away from a boundary\n",of,points,hidden,differ,inside,line,other,far);
    CHECK(hidden > points/20 && hidden < points*19/20 && differ < parted/60 && inside < points/5000+2);
    CHECK(line > 50 && other < line/3 && far < line/100+2 && off < line/50+2);
    engine->header.active = 0;
}
/* The layers that came with the shown mesh are those the render thread would have built of it, and it builds none itself;
 * nothing of them lies beyond the map. */
static void mj_layers(void)
{
    static los_build build;
    u32 own = g_los_render_build.sequence;
    hold_mode(1); g_los_authorized_id = g_los_overlay_published.header.shooter_id;
    drawn_on_map = fading = 1;
    for (u32 i = 0; i < 4; i++) { los_render_overlay(batch); counter += 1000000; }     /* come to rest */
    fading = 0;
    emitted = copied_vertices = 0; los_render_overlay(batch); drawn_on_map = 0; CHECK(g_los_soft.on && g_los_soft.rest == 1);
    hold_mode(0); g_los_authorized_id = 0xFFFFFFFFu;
    los_record_set *front = &g_los_sets[g_los_set.front], *spare = &g_los_sets[g_los_set.back];
    CHECK(front->valid && front->key.sequence == g_los_overlay_published.header.sequence && g_los_render_build.sequence == own);
    CHECK(emitted >= front->layer[0].quads+front->layer[1].quads+front->layer[2].quads && copied_vertices < emitted*3);
    CHECK(!g_los_work.running && !g_los_mesh_job.built);
    spare->valid = 0;
    los_overlay_cache_mesh(&build,&g_los_overlay_published);
    const los_overlay_header *h = &g_los_overlay_published.header;
    CHECK(h->bordered && h->border[0][0] == -CW_SIDE && h->border[1][1] == CW_SIDE);
    for (int i = 0; i < LOS_LAYERS; i++) {
        los_layer *a = &front->layer[i], *b = &spare->layer[i];
        CHECK(los_build_layer(&build,&g_los_overlay_published,i,&front->key,b,0));
        CHECK(a->quads && a->quads == b->quads && a->points == b->points && a->chunks == b->chunks && !a->overflow);
        CHECK(!memcmp(a->point,b->point,a->points*sizeof a->point[0]) && !memcmp(a->quad,b->quad,a->quads*4) &&
              !memcmp(a->chunk,b->chunk,a->chunks*sizeof a->chunk[0]));
        for (u32 k = 0; k < a->points; k++) for (u32 x = 0; x < 2; x++) CHECK(a->point[k].p[x] >= -CW_SIDE && a->point[k].p[x] <= CW_SIDE);
    }
}
static float mj_apart(const float *a, const float *b)
{ float x = a[0]-b[0], y = a[1]-b[1], z = a[2]-b[2]; return wg_sqrt(x*x+y*y+z*z); }

/* A position that changes five times a second, looked at 100 times a second: the view moves evenly, never ahead, and ends
 * exactly on it. */
static void check_glide(void)
{
    float units = 74.2857f, at[LOS_GLIDE_VALUES] = {1000,2000,300,260000,200000,.5f}, seen[LOS_GLIDE_VALUES], before[LOS_GLIDE_VALUES];
    long long now = 5000000;
    memset(&g_los_glide,0,sizeof g_los_glide);
    CHECK(!los_glide(7,1,at,units,now,seen) && !memcmp(seen,at,12));
    float least = 1e9f, most = 0;
    for (u32 i = 1; i <= 400; i++) {
        memcpy(before,seen,12); now += 10000;
        if (i%20 == 0) { at[0] += 300; at[1] -= 100; at[2] += 10; }
        int moving = los_glide(7,1,at,units,now,seen);
        CHECK(seen[0] <= at[0] && seen[1] >= at[1] && seen[0] >= before[0]-.01f && at[0]-seen[0] < 700);
        if (i > 100) {
            float step = mj_apart(seen,before);
            CHECK(moving);
            if (step < least) least = step;
            if (step > most) most = step;
        }
    }
    float even = wg_sqrt(300*300+100*100+10*10)/20;
    CHECK(least > even*.85f && most < even*1.15f);
    u32 calls = 0;
    do { now += 10000; } while (los_glide(7,1,at,units,now,seen) && ++calls < 100);
    CHECK(calls < 30 && !memcmp(seen,at,12));
    /* A tremble is no movement; a position that changes all the time is followed closely. */
    at[0] += 5; now += 10000; CHECK(!los_glide(7,1,at,units,now,seen) && world_close(seen[0],at[0],6));
    for (u32 i = 0; i < 200; i++) { at[0] += 20; now += 10000; los_glide(7,1,at,units,now,seen); }
    CHECK(at[0]-seen[0] < 100);
    /* Another unit, another battle, a jump, or a while without being asked: there at once. */
    at[0] += 400; now += 10000; CHECK(!los_glide(8,1,at,units,now,seen) && !memcmp(seen,at,12));
    at[0] += 400; now += 10000; CHECK(!los_glide(8,2,at,units,now,seen) && !memcmp(seen,at,12));
    at[0] += 400; now += 10000; CHECK(los_glide(8,2,at,units,now,seen));
    at[1] += 9000; now += 10000; CHECK(!los_glide(8,2,at,units,now,seen) && !memcmp(seen,at,12));
    at[0] += 400; now += 600000; CHECK(!los_glide(8,2,at,units,now,seen) && !memcmp(seen,at,12));
    /* Hanging still and changing height: range, radius and forest travel as the position does, in the same time. */
    for (u32 i = 0; i < 60; i++) { now += 10000; los_glide(8,2,at,units,now,seen); }
    memcpy(before,seen,sizeof before); CHECK(!memcmp(seen,at,sizeof at));
    at[LOS_GLIDE_RANGE] += 3; at[LOS_GLIDE_FOREST] += .0002f; now += 10000;
    CHECK(!los_glide(8,2,at,units,now,seen) && !memcmp(seen,before,sizeof seen));       /* a tremble */
    at[LOS_GLIDE_RANGE] += 900; at[LOS_GLIDE_RADIUS] += 500; at[LOS_GLIDE_FOREST] += .1f; now += 10000; calls = 0;
    CHECK(los_glide(8,2,at,units,now,seen) && !memcmp(seen,before,sizeof seen));
    do {
        now += 10000; calls++;
        int moving = los_glide(8,2,at,units,now,seen);
        float part = (seen[LOS_GLIDE_RADIUS]-before[LOS_GLIDE_RADIUS])/500;
        CHECK(part > 0 && part <= 1 && (moving || part == 1));
        CHECK(world_close(seen[LOS_GLIDE_RANGE],before[LOS_GLIDE_RANGE]+903*part,.2f) && world_close(seen[LOS_GLIDE_FOREST],before[LOS_GLIDE_FOREST]+.1002f*part,.001f));
        if (!moving) break;
    } while (calls < 100);
    CHECK(calls > 3 && calls < 30 && !memcmp(seen,at,sizeof at));
    memset(&g_los_glide,0,sizeof g_los_glide); memset(&g_los_motion_stats,0,sizeof g_los_motion_stats);
}

/* What both sets cover keeps its look all the way through; what only one has comes or goes without a jump. */
static void check_fade_colours(void)
{
    static const u32 colours[4] = {0x30FFFFFF,0x08FFFFFF,0xA0FFFFFF,0xFFFFFFFF};
    for (u32 c = 0; c < 4; c++) {
        float a = (float)(colours[c] >> 24)/255, last_in = 0, last_out = a;
        CHECK(!(los_fade_colour(colours[c],0,0) >> 24) && los_fade_colour(colours[c],0,1) == colours[c]);
        CHECK(!(los_fade_colour(colours[c],1,1) >> 24) && los_fade_colour(colours[c],1,0) == colours[c]);
        for (u32 i = 0; i <= 100; i++) {
            u32 in = los_fade_colour(colours[c],(float)i/100,0), out = los_fade_colour(colours[c],(float)i/100,1);
            float x = (float)(in >> 24)/255, y = (float)(out >> 24)/255;
            CHECK((in & 0xFFFFFF) == 0xFFFFFF && world_close(1-(1-x)*(1-y),a,.006f));
            CHECK(x >= last_in && y <= last_out && x-last_in < .03f && last_out-y < .03f);
            last_in = x; last_out = y;
        }
    }
}

/* The field the workers make, from crossings of a boundary that is known: x + slope y = at, in lattice steps. */
static void soft_field_of(los_overlay_frame *f, float slope, float at)
{
    u32 cells = f->header.cells, width = cells+1;
    for (u32 y = 0; y <= cells; y++) for (u32 x = 0; x <= cells; x++) {
        u32 i = y*width+x;
        float here = (float)x+slope*(float)y-at;
        g_los_soft_work.right[i] = x < cells && here < 0 && here+1 >= 0 ? (u8)(-here*255.5f+.5f) : 0;
        g_los_soft_work.up[i] = y < cells && here < 0 && here+slope >= 0 ? (u8)(-here/slope*255.5f+.5f) : 0;
        if (f->points[i].state == 1 || f->points[i].state == 2) f->points[i].state = here < 0 ? 1 : 2;
    }
    for (u32 y = 0; y <= cells; y++) los_soft_seed(f,y);
    for (u32 r = 0; r < LOS_SOFT_SPREAD; r++) for (u32 y = 0; y <= cells; y++) los_soft_spread(f,r,y);
    for (u32 y = 0; y <= cells; y++) los_soft_row(f,y);
}
static void check_soft_field(void)
{
    los_overlay_frame *f = &g_los_overlay_work;
    los_overlay_header kept = f->header;
    memset(&f->header,0,sizeof f->header);
    f->header.cells = 20; f->header.step = 100; f->header.units_per_metre = 1; f->header.radius = 5000;
    for (u32 y = 0; y <= 20; y++) for (u32 x = 0; x <= 20; x++)
        f->points[y*21+x] = (world_overlay_point){{(float)x*100,(float)y*100,(float)x*30+(float)y*7},1};
    f->points[12*21+16].state = 4;
    soft_field_of(f,.5f,15.3f);
    /* The distance to the boundary: to a hundredth of a cell next to it, a little too long further off, where it is added up. */
    for (u32 y = 0; y <= 20; y++) for (u32 x = 0; x <= 20; x++) {
        float is = ((float)x+.5f*(float)y-15.3f)/1.118034f, depth = (float)f->depth[y*21+x]/LOS_SOFT_UNIT, off = depth-is;
        if (x < 1 || x > 19 || y < 1 || y > 19 || (x == 16 && y == 12)) continue;
        CHECK((depth > 0) == (is > 0) && depth <= LOS_SOFT_DEEP && depth >= -LOS_SOFT_DEEP);
        if (is < 0) off = -off;
        if (is > -.4f && is < .4f) CHECK(off > -.03f && off < .03f);
        else if (is > -3 && is < 3) CHECK(off > -.02f && off < .35f);
    }
    /* A lone point is as deep as the boundary round it is wide, and too little to be left after the averaging. */
    memset(&g_los_soft_work,0,sizeof g_los_soft_work);
    for (u32 i = 0; i < 21*21; i++) f->points[i].state = 1;
    f->points[5*21+4].state = 2;
    g_los_soft_work.right[5*21+4] = g_los_soft_work.up[5*21+4] = 64; g_los_soft_work.right[5*21+3] = g_los_soft_work.up[4*21+4] = 192;
    for (u32 y = 0; y <= 20; y++) los_soft_seed(f,y);
    CHECK(world_close(g_los_soft_work.far[0][5*21+4],.1768f,.001f) && world_close(g_los_soft_work.far[0][5*21+5],.75f,.001f));
    for (u32 r = 0; r < LOS_SOFT_SPREAD; r++) for (u32 y = 0; y <= 20; y++) los_soft_spread(f,r,y);
    for (u32 y = 0; y <= 20; y++) los_soft_row(f,y);
    CHECK(f->depth[5*21+4] < 0 && f->depth[15*21+15] == (short)(-LOS_SOFT_DEEP*LOS_SOFT_UNIT));
    f->points[12*21+12].position[2] = LOS_SOFT_NO_HEIGHT;
    CHECK(los_soft_blocks(20) == 3);
    for (u32 b = 0; b < 9; b++) los_soft_block(f,b%3,b/3);
    CHECK(f->ground[0].stride == 8 && f->ground[3].stride == 8 && f->ground[2].stride == 0 && f->ground[8].stride == 0);
    CHECK(world_close(f->ground[0].low,0,.01f) && world_close(f->ground[0].high,8*37,.01f));
    CHECK(f->ground[4].stride == 0);                                       /* a point without ground */
    f->points[12*21+12].position[2] = 12*37;
    f->points[4*21+4].position[2] += 20; los_soft_block(f,0,0); CHECK(f->ground[0].stride == 4);
    f->points[1*21+1].position[2] += 20; los_soft_block(f,0,0); CHECK(f->ground[0].stride == 1);
    f->points[1*21+1].position[2] -= 50; los_soft_block(f,0,0); CHECK(f->ground[0].stride == 4);
    /* All that is out of range is hidden, yet the rim is no boundary: outside is as deep as the ground within nearby. */
    f->header.radius = 700; f->header.grid[0] = f->header.grid[1] = f->header.origin[0] = f->header.origin[1] = 1000;
    for (u32 i = 0; i < 21*21; i++) {
        float dx = f->points[i].position[0]-1000, dy = f->points[i].position[1]-1000;
        f->points[i].state = dx*dx+dy*dy > 700*700 ? 2 : 1;
    }
    memset(&g_los_soft_work,0,sizeof g_los_soft_work);
    for (u32 y = 0; y <= 20; y++) los_soft_seed(f,y);
    for (u32 r = 0; r < LOS_SOFT_SPREAD; r++) for (u32 y = 0; y <= 20; y++) los_soft_spread(f,r,y);
    for (u32 y = 0; y <= 20; y++) { los_soft_row(f,y); for (u32 x = 0; x <= 20; x++) CHECK(f->depth[y*21+x] == (short)(-LOS_SOFT_DEEP*LOS_SOFT_UNIT)); }
    /* Further out, where there is ground but no answer: as the rim in that direction. Without ground: open. */
    for (u32 i = 0; i < 21*21; i++) {
        float dx = f->points[i].position[0]-1000, dy = f->points[i].position[1]-1000;
        f->points[i].state = dx*dx+dy*dy > 850*850 ? 4 : dx < 0 ? 1 : 2;
        g_los_soft_work.far[LOS_SOFT_SPREAD & 1][i] = 3;
    }
    f->points[10*21+20].position[2] = LOS_SOFT_NO_HEIGHT;
    f->points[16*21+20].state = 1;                                         /* one on its own, with an answer */
    for (u32 y = 0; y <= 20; y++) los_soft_row(f,y);
    CHECK(f->depth[10*21] == (short)(-3*LOS_SOFT_UNIT) && f->depth[9*21+20] == (short)(3*LOS_SOFT_UNIT) && f->depth[2*21+17] == (short)(3*LOS_SOFT_UNIT));
    CHECK(f->depth[16*21+20] == (short)(3*LOS_SOFT_UNIT));
    CHECK(f->depth[10*21+20] == (short)(-LOS_SOFT_DEEP*LOS_SOFT_UNIT));
    f->header = kept;
}

/* What the finished mesh leaves out: small shallow areas of either kind, not long ones, nor what hangs together with a deep one. */
static void check_soft_specks(void)
{
    los_overlay_frame *f = &g_los_overlay_work;
    los_overlay_header kept = f->header;
    static short was[21*21];
    const short deep = (short)(3*LOS_SOFT_UNIT), low = (short)(.3f*LOS_SOFT_UNIT);
    f->header.cells = 20;
    for (u32 y = 0; y <= 20; y++) for (u32 x = 0; x <= 20; x++) f->depth[y*21+x] = x < 10 ? -deep : deep;
    f->depth[2*21+2] = f->depth[2*21+3] = low;                                  /* gone: two points */
    for (u32 x = 1; x <= LOS_SOFT_SPECK; x++) f->depth[6*21+x] = low;           /* a slit long enough */
    f->depth[10*21+9] = low; f->depth[10*21+8] = low;                           /* joined to the deep side */
    f->depth[14*21+4] = deep;                                                   /* small, but deep */
    f->depth[4*21+15] = -low; f->depth[5*21+14] = 0;                            /* open ones, joined across the diagonal: gone */
    for (u32 y = 8; y < 8+LOS_SOFT_SPECK-1; y++) f->depth[y*21+16] = -low;      /* one too short */
    memcpy(was,f->depth,sizeof was);
    los_soft_specks(f);
    for (u32 i = 0; i < 21*21; i++) {
        u32 x = i%21, y = i/21;
        int gone = (y == 2 && (x == 2 || x == 3)) || (y == 4 && x == 15) || (y == 5 && x == 14) || (x == 16 && y >= 8 && y < 8+LOS_SOFT_SPECK-1);
        CHECK(gone ? (f->depth[i] > 0) != (was[i] > 0) : f->depth[i] == was[i]);
    }
    memcpy(was,f->depth,sizeof was); los_soft_specks(f); CHECK(!memcmp(was,f->depth,sizeof was));
    f->header = kept;
}

/* The depth on screen at lattice point i of the render thread's frame. */
static float soft_at(float x, float y)
{
    const los_overlay_header *h = &g_los_soft.header;
    int u = (int)((x-h->grid[0])/h->step+(float)h->cells*.5f+.5f), v = (int)((y-h->grid[1])/h->step+(float)h->cells*.5f+.5f);
    if (u < 0 || v < 0 || u > (int)h->cells || v > (int)h->cells) return -100;
    return g_los_soft.value[g_los_soft.now][(u32)v*(h->cells+1)+(u32)u];
}

/* A unit under way, as the game shows it: a step of position every few frames. The meshes lie at even distances, the
 * depth of the ground never jumps from one frame to the next, and the last mesh is the exact one, from exactly where
 * the unit stopped. */
static void mj_journey(void)
{
    enum { PROBES = 400 };
    static float probe[PROBES][2], dark[PROBES];
    float last[3], least = 1e9f, most = 0, x = -9000, jump = 0, changed = 0, centre = 0, slow = 1e9f, fast = 0;
    u32 shown = 0, soft = 0, sequence, started;
    mj_at(x,4000,900); mj_settle(); mj_layers();
    hold_mode(1); g_los_authorized_id = 7; drawn_on_map = fading = 1;
    los_render_overlay(batch); CHECK(g_los_soft.rest == 1 && !g_los_overlay_render.header.soft);
    for (u32 i = 0; i < PROBES; i++) {
        probe[i][0] = x+(float)((int)(i*7919%401)-200)*90; probe[i][1] = 4000+(float)((int)(i*104729%397)-198)*90;
        dark[i] = soft_at(probe[i][0],probe[i][1]);
    }
    sequence = g_los_overlay_published.header.sequence; started = g_los_overlay_published.header.started_tick;
    memcpy(last,g_los_overlay_published.header.origin,12);
    for (u32 i = 1; i <= 400; i++) {
        if (i%4 == 0) { x += 85; mj_at(x,4000,900); }
        CHECK(mj_update());
        const los_overlay_header *h = &g_los_overlay_published.header;
        u32 own = g_los_render_build.sequence;
        emitted = 0; los_render_overlay(batch); CHECK(emitted && g_los_render_build.sequence == own);
        CHECK(g_los_soft.on && g_los_soft.sequence == g_los_overlay_render.header.sequence);
        soft += g_los_overlay_render.header.soft && g_los_soft.rest == 0;
        /* What is on screen travels as evenly as the unit, 85 in 64 ms, whenever its meshes come. */
        float pace = (g_los_soft.centre[0]-centre)/16/1.328f;
        centre = g_los_soft.centre[0];
        if (i > 100) { if (pace < slow) slow = pace; if (pace > fast) fast = pace; }
        for (u32 k = 0; k < PROBES; k++) {
            float now = soft_at(probe[k][0],probe[k][1]), d = now-dark[k];
            if (now > -99 && dark[k] > -99) { if (d < 0) d = -d; if (d > jump) jump = d; changed += d; }
            dark[k] = now;
        }
        if (h->sequence == sequence) continue;
        CHECK(i < 20 || h->soft);
        float step = (h->origin[0]-last[0])/(float)(h->started_tick-started);   /* per ms; the unit itself: 85 in 64 */
        if (i > 100) { if (step < least) least = step; if (step > most) most = step; shown++; }
        sequence = h->sequence; started = h->started_tick; memcpy(last,h->origin,12);
    }
    printf("Under way: %u meshes, pace %.2f to %.2f of the unit's, largest change of a point in a frame %.3f, on screen %.2f to %.2f\n",
           shown,least/1.328f,most/1.328f,jump,slow,fast);
    CHECK(slow > .85f && fast < 1.15f);
    /* 16 ms of at least 30 more: about a third of the way at once, from all seen to all hidden at most. */
    CHECK(shown > 50 && soft > 350 && least > 1.328f*.8f && most < 1.328f*1.2f && jump < .36f*2*LOS_SOFT_DEEP && changed > 5);
    long long began = g_los_work.began, ended = g_los_work.ended;
    g_los_work.began = 1000; g_los_work.ended = 11000; CHECK(los_mesh_period() == LOS_MESH_PERIOD_MS);
    g_los_work.ended = 51000; CHECK(los_mesh_period() == 75);
    g_los_work.ended = 201000; CHECK(los_mesh_period() == LOS_MESH_PERIOD_MAX_MS);
    g_los_work.began = began; g_los_work.ended = ended;
    mj_settle();
    CHECK(!memcmp(g_los_overlay_published.header.origin,mj_unit.position,12) && !g_los_overlay_published.header.soft);
    /* The exact mesh takes over within a fifth of a second, and then alone costs anything. */
    u32 frames = 0;
    do { counter += 16000; los_render_overlay(batch); } while (g_los_soft.rest < 1 && ++frames < 100);
    CHECK(frames > 3 && frames < 20);
    fading = 0; emitted = 0; los_render_overlay(batch); CHECK(emitted >= set_quads(&FRONT));
    /* Alt let go and pressed elsewhere: nothing of the old picture. */
    los_overlay_clear(); g_los_authorized_id = 7; los_render_overlay(batch); CHECK(!g_los_soft.on);
    mj_at(x+20000,4000,900); mj_settle(); fading = 1; los_render_overlay(batch); fading = 0;
    CHECK(g_los_soft.rest == 1 && FRONT.valid);
    /* Off again: the last exact mesh gives way, and a change of settings shows at once. */
    fading = 1; for (u32 i = 0; i < 30; i++) { mj_at(x+20000+(float)i*85,4000,900); mj_update(); los_render_overlay(batch); }
    CHECK(g_los_overlay_render.header.soft && g_los_soft.rest == 0);
    emitted = 0; los_render_overlay(batch); u32 all = emitted;
    g_los_overlay_grid_metres = 0; emitted = 0; los_render_overlay(batch); CHECK(emitted < all); g_los_overlay_grid_metres = 100;
    fading = 0; hold_mode(0); g_los_authorized_id = 0xFFFFFFFFu; drawn_on_map = 0;
    mj_at(1234,-777,900); mj_settle();
}

/* A helicopter over uneven ground: how far it sees changes with every step, by little and by much. The picture follows
 * without a jump, through the lattices of other widths too, and comes to rest on one that shows all it sees. */
static void mj_climb(void)
{
    enum { PROBES = 400 };
    static float probe[PROBES][2], dark[PROBES];
    float whole = mj_radius, x = -9000, jump = 0, step = 0, disk = 0, rim = 0;
    u32 widths = 0, moved = 0, soft = 0;
    mj_at(x,4000,900); mj_settle();
    hold_mode(1); g_los_authorized_id = 7; drawn_on_map = fading = 1; los_render_overlay(batch);
    for (u32 i = 0; i < PROBES; i++) {
        probe[i][0] = x+(float)((int)(i*7919%401)-200)*60; probe[i][1] = 4000+(float)((int)(i*104729%397)-198)*60;
        dark[i] = soft_at(probe[i][0],probe[i][1]);
    }
    for (u32 i = 1; i <= 400; i++) {
        if (i%4 == 0) {
            u32 n = i/4;
            mj_radius = n <= 20 ? whole-(float)(n%2)*12 : whole-(float)(n <= 60 ? n-20 : 100-n)*.006f*whole;
            x += 85;
        }
        mj_at(x,4000,900); mj_ground.range = mj_radius;
        CHECK(mj_update());
        los_render_overlay(batch);
        const los_overlay_header *h = &g_los_overlay_render.header;
        CHECK(g_los_soft.on && h->radius <= h->step*(float)(h->cells-2)/2+.1f && h->radius >= h->step*(float)(h->cells-2)/2*.9f);
        if (h->step != step) { widths++; step = h->step; CHECK(i > 90 || widths <= 2); }
        if (i > 20) { float d = g_los_soft.radius-disk; if (d < 0) d = -d; if (d > rim) rim = d; }
        disk = g_los_soft.radius;
        soft += h->soft;
        for (u32 k = 0; k < PROBES; k++) {
            float now = soft_at(probe[k][0],probe[k][1]), d = now-dark[k];
            if (now > -99 && dark[k] > -99) { if (d < 0) d = -d; if (d > jump) jump = d; moved += d > 0; }
            dark[k] = now;
        }
    }
    printf("Changing height: %u lattice widths, largest change of a point in a frame %.3f, of the radius %.0f\n",widths,jump,rim);
    CHECK(widths >= 3 && widths < 20 && moved > 1000 && soft > 350 && jump < .36f*2*LOS_SOFT_DEEP && rim < whole*.006f);
    mj_radius = whole; mj_at(x,4000,900); mj_settle();
    CHECK(g_los_overlay_published.header.radius == whole && !g_los_overlay_published.header.soft);
    fading = 0; hold_mode(0); g_los_authorized_id = 0xFFFFFFFFu; drawn_on_map = 0; los_overlay_clear();
    g_los_mesh_job.asked.maps = 0; g_los_mesh_job.have = g_los_mesh_job.pending = 0;   /* the next lattice is made to measure again */
    mj_at(1234,-777,900); mj_settle();
}

/* A picture on a lattice of another width is the same picture, on the same ground; what the mesh does not reach stays. */
static void check_soft_resample(void)
{
    los_overlay_frame *f = &g_los_overlay_work;
    los_overlay_header kept = f->header, *h = &f->header;
    memset(h,0,sizeof *h);
    h->active = h->mesh = h->field = h->soft = 1; h->cells = 64; h->units_per_metre = 1;
    for (u32 turn = 0; turn < 3; turn++) {
        /* The first mesh, one on a wider lattice, and one of that width six cells on; of the last two no point has an answer. */
        static const float step[3] = {100,104,104}, grid[3][2] = {{300,-200},{312,-208},{936,-208}};
        h->step = step[turn]; h->radius = 31*h->step;
        memcpy(h->grid,grid[turn],8); memcpy(h->origin,grid[turn],8);
        for (u32 y = 0; y <= 64; y++) for (u32 x = 0; x <= 64; x++) {
            float wx = h->grid[0]+((float)x-32)*h->step, wy = h->grid[1]+((float)y-32)*h->step, d = (wx*.6f+wy*.8f-90)/h->step;
            f->points[y*65+x] = (world_overlay_point){{wx,wy,turn ? LOS_SOFT_NO_HEIGHT : 4000+wx*.1f-wy*.2f},turn ? 4 : 1};
            f->depth[y*65+x] = (short)((d > LOS_SOFT_DEEP ? LOS_SOFT_DEEP : d < -LOS_SOFT_DEEP ? -LOS_SOFT_DEEP : d)*LOS_SOFT_UNIT);
        }
        for (u32 b = 0; b < 64; b++) los_soft_block(f,b%8,b/8);
        if (!turn) g_los_soft.on = 0;
        los_soft_take(f,turn > 0);
        CHECK(g_los_soft.on && g_los_soft.header.cells == 64+2*los_soft_margin(64) && los_soft_margin(64) == 8);
        u32 near = 0, missing = 0, wide = g_los_soft.header.cells+1;
        for (u32 y = 0; y < wide; y++) for (u32 x = 0; x < wide; x++) {
            float wx = h->grid[0]+((float)x-40)*h->step, wy = h->grid[1]+((float)y-40)*h->step, d = (wx*.6f+wy*.8f-90)/h->step;
            float z = g_los_soft.ground[g_los_soft.now][y*wide+x], is = g_los_soft.value[g_los_soft.now][y*wide+x];
            int had = wx > -2900 && wx < 3500 && wy > -3400 && wy < 3000;       /* the first mesh's own square */
            if (!(z < LOS_SOFT_NO_HEIGHT)) { missing++; CHECK(!had || wx < -2795 || wy < -3295 || wx > 3395 || wy > 2895); continue; }
            CHECK(world_close(z,4000+wx*.1f-wy*.2f,.1f) && world_close(g_los_soft.target[y*wide+x],is,.01f));
            if (d > -2 && d < 2) { near++; CHECK(world_close(is,d,.02f)); }
        }
        CHECK(near > 200 && missing > 2000);
    }
    f->header = kept; g_los_soft.on = 0;
}

/* The drawn field: a straight edge becomes one unbroken line along it, the fill covers the dark side and ends at the
 * disk's rim and the map's border, and every triangle faces the same way. */
static void check_soft_shapes(void)
{
    los_overlay_frame *f = &g_los_overlay_work;
    los_overlay_header kept = f->header;
    los_overlay_header *h = &f->header;
    memset(h,0,sizeof *h);
    h->active = h->mesh = h->field = h->soft = 1; h->cells = 64; h->step = 100; h->units_per_metre = 1; h->radius = 2500;
    for (u32 y = 0; y <= 64; y++) for (u32 x = 0; x <= 64; x++)
        f->points[y*65+x] = (world_overlay_point){{((float)x-32)*100,((float)y-32)*100,4000},1};
    for (u32 border = 0; border < 2; border++) {
        h->bordered = border; h->border[0][0] = -2330; h->border[0][1] = -1270; h->border[1][0] = 1830; h->border[1][1] = 1540;
        soft_field_of(f,.4f,41.3f);
        for (u32 b = 0; b < 64; b++) los_soft_block(f,b%8,b/8);
        g_los_soft.on = 0; los_soft_take(f,0); los_soft_survey();
        u32 opacity = g_los_overlay_opacity, metres = g_los_overlay_grid_metres;
        g_los_overlay_opacity = 100; g_los_overlay_grid_metres = 300; g_view_eye_set = 0;
        for (int pass = 0; pass < LOS_LAYERS; pass++) {
            soft_area = soft_far = soft_wrong = 0; soft_low[0] = soft_low[1] = 1e9f; soft_high[0] = soft_high[1] = -1e9f;
            drawn_on_map = fading = soft_measure = 1; emitted = 0;
            CHECK(los_soft_draw(batch,pass,1) && emitted);
            drawn_on_map = fading = soft_measure = 0;
            CHECK(soft_wrong <= border);         /* a corner moved onto the map's border can turn a sliver round */
            CHECK(soft_low[0] >= (border ? -2330.01f : -2503) && soft_high[0] <= (border ? 1830.01f : 2503) &&
                  soft_low[1] >= (border ? -1270.01f : -2503) && soft_high[1] <= (border ? 1540.01f : 2503));
            /* Hidden ground up to the disk's rim, no further and no less; the line as long as the boundary, and as wide. */
            float right = 0, a = 1/1.0770330f, c = (41.3f-32-32*.4f)*100*a, half = wg_sqrt(2500*2500.f-c*c);
            CHECK(soft_far < 2500+(pass == LOS_DRAW_FILL ? .1f : 3));
            if (!border && pass == LOS_DRAW_FILL) {
                for (int y = -250; y < 250; y++) for (int x = -250; x < 250; x++)
                    right += x*x+y*y < 250*250 && (float)x+.5f+((float)y+.5f)*.4f > (41.3f-32-32*.4f)*10 ? 100 : 0;
                CHECK(world_close(soft_area,right,right*.003f));
            } else if (!border && pass == LOS_DRAW_STROKE)
                CHECK(world_close(soft_area,2*half*2*LOS_STROKE*255/48,2*half*4*255/48*.02f));
        }
        g_los_overlay_opacity = opacity; g_los_overlay_grid_metres = metres;
    }
    g_los_soft.on = 0; f->header = kept;
}
static los_overlay_frame mj_kept;

/* The line around the sight range: closed, as wide as the boundary's, on the circle and on the ground, within the map. */
static void check_edge_line(void)
{
    static los_overlay_frame f;
    los_overlay_header *h = &f.header;
    memset(h,0,sizeof *h);
    h->active = h->mesh = h->soft = 1; h->cells = 64; h->step = 100; h->units_per_metre = 1; h->radius = 2500;
    for (u32 y = 0; y <= 64; y++) for (u32 x = 0; x <= 64; x++)
        f.points[y*65+x] = (world_overlay_point){{((float)x-32)*100,((float)y-32)*100,4000+(float)x*10},1};
    for (u32 i = 0; i < 4; i++) {
        /* Of the moving picture; of an engine's sweep; of one that has every other point so far; and across the map's border. */
        h->field = i == 0; h->bordered = i == 3; h->border[0][0] = -9000; h->border[0][1] = -9000; h->border[1][0] = 0; h->border[1][1] = 9000;
        if (i == 2) for (u32 k = 0; k < 65*65; k++) if (k%65%2 || k/65%2) f.points[k].state = 0;
        if (i == 3) for (u32 k = 0; k < 65*65; k++) f.points[k].state = 1;
        for (u32 b = 0; b < 64; b++) los_soft_block(&f,b%8,b/8);
        g_los_soft.on = 0; los_soft_take(&f,0); g_view_eye_set = 0;
        soft_area = soft_far = soft_wrong = 0; soft_low[0] = soft_low[1] = 1e9f; soft_high[0] = soft_high[1] = -1e9f;
        drawn_on_map = fading = soft_measure = 1; emitted = 0;
        CHECK(los_overlay_draw_edge(batch,&f));
        drawn_on_map = fading = soft_measure = 0;
        float right = 2*3.14159265f*2500*2*LOS_STROKE*255/48;
        CHECK(!soft_wrong && (i == 3 ? emitted+1 >= LOS_EDGE_PIECES/2 && emitted <= LOS_EDGE_PIECES/2 : emitted == LOS_EDGE_PIECES) && world_close(soft_area,i == 3 ? right/2 : right,right*.003f));
        CHECK(world_close(soft_far,2500+LOS_STROKE,.1f) && world_close(soft_low[0],-2500-LOS_STROKE,.1f) && world_close(soft_high[1],2500+LOS_STROKE,.1f));
        CHECK(i == 3 ? soft_high[0] < 12 : world_close(soft_high[0],2500+LOS_STROKE,.1f));
        float z, slope[2];
        CHECK(los_edge_ground(&f,1030,-470,&z,slope) && world_close(z,4320+103,.1f) && world_close(slope[0],.1f,.001f) && world_close(slope[1],0,.001f));
        CHECK(!los_edge_ground(&f,9000,0,&z,slope));
    }
    g_los_soft.on = 0;
}

static void measure_ground(const gd_mesh_vertex *v)
{
    if (!(v->colour >> 24)) return;
    float z, slope[2], off = 1e9f;       /* between the picture's points, which mj_flick holds to the map */
    if (los_edge_ground(&g_los_overlay_render,v->position[0],v->position[1],&z,slope)) off = v->position[2]-z;
    if (off < ground_off[0]) ground_off[0] = off;
    if (off > ground_off[1]) ground_off[1] = off;
}
/* The mouse throws the free view about, a tenth of its range and more from mesh to mesh: wherever the disk is on its way,
 * there is ground under all of it, and nothing that is drawn leaves that ground. */
static void mj_flick(void)
{
    u32 count = mj_rings.count, kept = 0, fresh = 0, farthest = 0;
    float still[2];
    mj_rings.count = 0; mj_at(-9000,0,900); mj_unit.id = LOS_CURSOR_ID; mj_settle();
    hold_mode(1); g_los_authorized_id = LOS_CURSOR_ID; drawn_on_map = fading = 1;
    for (u32 i = 0; i < 3; i++) { ground_measure = i == 2; ground_off[0] = ground_off[1] = 0; los_render_overlay(batch); counter += 1000000; }
    memcpy(still,ground_off,sizeof still);
    ground_off[0] = ground_off[1] = 0;
    for (u32 i = 0; i < 600; i++) {
        float t = (float)(i%200)/100, x = t < 1 ? t : 2-t, pace = i < 400 ? 1 : 3;     /* to and fro; then too fast to follow */
        mj_at(-9000+x*18000*pace,(float)(i/100%2 ? -1 : 1)*x*9000,900); mj_unit.id = LOS_CURSOR_ID;
        CHECK(mj_update());
        u32 sequence = g_los_soft.sequence;
        float was[2] = {g_los_soft.centre[0],g_los_soft.centre[1]};
        emitted = 0; los_render_overlay(batch); CHECK(emitted);
        const los_overlay_header *h = &g_los_soft.header;
        float dx = h->origin[0]-g_los_soft.centre[0], dy = h->origin[1]-g_los_soft.centre[1], apart = wg_sqrt(dx*dx+dy*dy)/h->step;
        if ((u32)apart > farthest) farthest = (u32)apart;
        if (sequence != g_los_soft.sequence) {
            if (apart > 0) kept++;
            else { float ax = was[0]-h->origin[0], ay = was[1]-h->origin[1]; fresh += ax*ax+ay*ay > h->step*h->step*64; }
        }
        u32 wide = h->cells+1;
        for (u32 k = 0; k < wide*wide; k++) {
            float half = (float)h->cells*.5f, px = h->grid[0]+((float)(k%wide)-half)*h->step, py = h->grid[1]+((float)(k/wide)-half)*h->step;
            float z = g_los_soft.ground[g_los_soft.now][k];
            if (z < LOS_SOFT_NO_HEIGHT) { if (i%20 == 0) CHECK(world_close(z,los_world_height(&g_los_world,px,py),1.5f)); }
            else CHECK(los_soft_within(px,py) < -h->step*.01f);
        }
    }
    ground_measure = 0;
    printf("A fast mouse: %u meshes followed, up to %u cells ahead, %u taken at once; corners %.0f to %.0f off the ground, at rest %.0f to %.0f\n",
           kept,farthest,fresh,ground_off[0],ground_off[1],still[0],still[1]);
    CHECK(kept > 40 && farthest >= 6 && fresh > 2 && ground_off[0] > -600 && ground_off[1] < 650);   /* the line, 2 m to each side, where the map rises three in one */
    /* With rings the widest of them marks the range; without MESH there is nothing to go around. */
    mj_settle(); for (u32 i = 0; i < 60; i++) { los_render_overlay(batch); counter += 16000; }
    emitted = 0; los_render_overlay(batch); u32 all = emitted;
    CHECK(all >= set_quads(&FRONT)+LOS_EDGE_PIECES/2);
    fading = drawn_on_map = 0; hold_mode(0); g_los_authorized_id = 0xFFFFFFFFu; los_overlay_clear(); los_render_overlay(batch);
    mj_rings.count = count; mj_at(1234,-777,900); mj_settle();
}

/* A grid line adds as much light however thin it is on screen, down to half a pixel; and a pixel's reach on the ground. */
static void check_line_edges(void)
{
    for (u32 i = 1; i <= 40; i++) {
        float pixel = (float)i*10, two[2] = {pixel,pixel};
        gd_line_edge e = gd_line_edge_of(74,pixel);
        CHECK(e.outer > e.inner && e.inner >= 0 && world_close(e.outer-e.inner,pixel,.01f));
        CHECK(pixel > 296 ? e.part == GD_LINE_FAINTEST : world_close(e.part*(e.outer+e.inner),148,.1f));
        CHECK(gd_line_points(two,74,74) == (pixel >= 148 ? 3 : 4));
    }
    float none[2] = {0,0};
    CHECK(gd_line_points(none,74,74) == 2);
    /* From 10000 above and 10000 south, 45 degrees down, a screen of 1920 by 1080: along x and along y. */
    static float m[16] = {1,0,0,0, 0,1.2568f,.7071f,.7071f, 0,1.2568f,-.7071f,-.7071f, 0,0,14142,14142};
    float at[3] = {300,200,0}, w = at[1]*.7071f+14142;
    g_view_screen[0] = 1920; g_view_screen[1] = 1080; gd_line_view(m);
    CHECK(world_close(gd_line_pixel(at,0,1e6f),w/960,.5f));
    float up = at[1]*1.2568f, deep = w/((1.2568f-up/w*.7071f)*540);
    CHECK(world_close(gd_line_pixel(at,1,1e6f),deep,.5f) && gd_line_pixel(at,1,10) == 10);
    /* Across a slanting line it lies between the two, and the way round does not matter. */
    float slant = gd_line_pixel_across(at,.6f,.8f,1e6f);
    CHECK(slant > w/960 && slant < deep && world_close(slant,gd_line_pixel_across(at,-.6f,-.8f,1e6f),.01f));
    CHECK(world_close(gd_line_pixel_across(at,1,0,1e6f),w/960,.5f) && world_close(gd_line_pixel_across(at,0,1,1e6f),deep,.5f));
    at[1] = -30000; CHECK(gd_line_pixel(at,0,1e6f) == 0);
    gd_line_view(0); CHECK(gd_line_pixel(at,0,1e6f) == 0);
    g_view_screen[0] = g_view_screen[1] = 0;
}
/* The map copied anew after a change; in the meantime the engine has to answer. */
static void mj_ready(void) { u32 calls = 0; while (!mj_update() && ++calls < 5000 && !failed) {} CHECK(calls < 5000); }
static void check_mesh_job(void)
{
    check_line_edges();
    u32 cells = g_los_overlay_cells;
    float minimum = minimum_range, multiplier = distance_multiplier;
    g_los_overlay_cells = 128; minimum_range = 0; g_los_sweep = 1; counter_step = 0; distance_multiplier = .35f;
    cw_begin(); cw_zones(60,3); cw_hills = 500; *(u32 *)(cw_manager+0x18) = 0;
    cw_load(); CHECK(los_world_obstacles() && los_world_rules(&cw_rules,cw_high,shooter_kind));
    cw_mirror_engine(1);
    los_overlay_clear(); memset(&g_los_mesh_job.asked,0,sizeof g_los_mesh_job.asked); memset(&g_los_work,0,sizeof g_los_work);
    los_render_overlay(batch);   /* the last scene is off the screen */
    memset(&g_world_edges,0,sizeof g_world_edges);
    mj_rings.mode = LOS_MODE_SPOTTING; mj_rings.count = 3; mj_rings.ranges[0] = 30000; mj_rings.ranges[1] = 30000; mj_rings.ranges[2] = 12000;
    /* No threads to be had: the callbacks do the work, whole when time stands still. */
    mj_at(1234,-777,900);
    mj_settle(); CHECK(g_los_work.made && !g_los_work.threads);
    mj_compare("standing");
    check_glide(); check_fade_colours(); check_soft_field(); check_soft_specks(); check_soft_shapes(); check_soft_resample(); check_edge_line(); mj_settle(); mj_journey(); mj_climb(); mj_flick();
    /* Nothing changes: nothing is worked out or copied again, and the overlay stays alive. */
    u32 sequence = g_los_overlay_published.header.sequence, started = g_los_mesh_job.started;
    for (u32 i = 0; i < 400; i++) CHECK(mj_update());
    CHECK(g_los_overlay_published.header.sequence == sequence && g_los_mesh_job.started == started && g_los_overlay_published.header.tick == tick);
    mj_unit.eye[0] += 20; mj_ground.eye[0] += 20; mj_ground.snapshot[0] += 20; mj_update();     /* a quarter of a metre */
    CHECK(g_los_mesh_job.started == started);
    /* Alt let go and pressed again: the same mesh at once. */
    los_overlay_clear(); CHECK(!g_los_overlay_published.header.active);
    mj_update(); CHECK(g_los_overlay_published.header.active && g_los_overlay_published.header.started_tick == started && g_los_mesh_job.started == started);
    /* A moving unit: a start at most every LOS_MESH_PERIOD_MS, the last mesh up in between. */
    u32 starts = 0, first = tick;
    for (u32 i = 0; i < 100; i++) {
        mj_at(1300+(float)i*50,-777,900); started = g_los_mesh_job.started; CHECK(mj_update());
        starts += g_los_mesh_job.started != started; CHECK(g_los_overlay_published.header.active);
    }
    CHECK(starts > 8 && starts <= (tick-first)/LOS_MESH_PERIOD_MS+1);
    mj_at(-14000,9100,1200); mj_settle(); mj_layers(); mj_compare("elsewhere");
    mj_at(CW_SIDE-4300,-9500,60); mj_settle(); mj_layers(); mj_compare("across the map's border");
    /* Smoke, the rings and the sight range are noticed; cells that are no power of two. */
    mj_at(1234,-777,900); mj_settle(); started = g_los_mesh_job.started;
    cw_smoke_at(0,5000,-3000,6000); *(u32 *)(cw_manager+0x18) = 1; mj_settle(); CHECK(g_los_mesh_job.started != started);
    CHECK(los_world_rules(&cw_rules,cw_high,shooter_kind));
    mj_compare("with smoke");
    started = g_los_mesh_job.started; mj_rings.ranges[2] = 15000; mj_settle(); CHECK(g_los_mesh_job.started != started);
    g_los_overlay_cells = 150; mj_settle(); mj_layers(); mj_compare("150 cells");
    g_los_overlay_cells = 128; *(u32 *)(cw_manager+0x18) = 0;
    /* A garrison sees from all its positions. */
    mj_ground.garrison.count = 3; mj_ground.garrison.district = 5;
    for (u32 i = 0; i < 3; i++) { memcpy(mj_ground.garrison.eye[i],mj_ground.eye,12); mj_ground.garrison.eye[i][0] += (float)i*4000; mj_ground.garrison.eye[i][2] += (float)i*900-1500; }
    mj_settle(); CHECK(g_los_mesh_job.eyes == 3); mj_compare("a garrison");
    /* check=1 asks the engine about points of what is shown. */
    g_los_check = 1; logged_length = 0; los_check_run(); logged_length = 0;
    counter_step = 20;
    for (u32 i = 0; i < 400; i++) { mj_update(); los_mesh_check(); }
    CHECK(g_los_mesh_checked.points > 3000 && g_los_mesh_checked.same > g_los_mesh_checked.points*98/100);
    char *last = logged, *shown = 0;
    for (char *p = logged; *p; p++) if (p[0] == '\n') { *p = 0; if (!memcmp(last,"dui: LOS shown points",21)) shown = last; last = p+1; }
    CHECK(shown); if (shown) puts(shown);
    g_los_check = 0; g_los_checks.tail = g_los_checks.stamped = g_los_checks.head;
    /* Slices: another unit in the middle of a job drops it; what is published is the new one's. */
    mj_at(1234,-777,900); counter_step = 40; tick += 200; mj_update(); CHECK(g_los_work.running);
    mj_unit.id = 8; mj_update(); CHECK(g_los_work.cancelled || !g_los_work.running);
    mj_settle(); CHECK(g_los_overlay_published.header.shooter_id == 8);
    /* Another map in the middle of a job: its copy waits for the job to end. */
    mj_at(3000,-777,900); tick += 200; mj_update(); CHECK(g_los_work.running);
    void *battle = g_los_battle; u32 maps = g_los_world_of.maps;
    g_los_battle = cw_scene; CHECK(!mj_update() && g_los_world_of.busy && g_los_world_of.maps == maps);
    u32 calls = 0;
    while (g_los_work.running && calls++ < 5000) los_work_run(0,counter,1000);   /* the threads' part */
    while (!mj_update() && calls++ < 5000) {}
    CHECK(calls < 5000 && g_los_world_of.maps == maps+1 && !g_los_world_of.busy);
    mj_settle();
    g_los_battle = battle; counter_step = 0; mj_ready(); mj_settle(); mj_layers(); mj_compare("another map");
    /* A job that fails: the engine answers on this map from then on, and the next map starts afresh. */
    mj_at(1234,-777,900); counter_step = 40; tick += 200; mj_update(); CHECK(g_los_work.running);
    g_los_work.failed = 1; while (g_los_work.running) los_work_run(0,counter,1000);
    CHECK(mj_update()); g_los_mesh_job.failures = 4;
    for (u32 i = 0; i < 9 && g_los_mesh_job.refused != g_los_world_of.maps; i++) { tick += 200; mj_update(); g_los_work.failed = 1; while (g_los_work.running) los_work_run(0,counter,1000); }
    for (u32 i = 0; i < 50; i++) CHECK(!mj_update());
    g_los_battle = cw_scene; counter_step = 0; mj_ready(); mj_settle(); g_los_battle = battle;
    g_los_sweep = 0; CHECK(!mj_update()); g_los_sweep = 1;
    /* On threads: bit for bit the same, whoever does which part, also after being stopped halfway. */
    mj_ready();
    mj_at(-5000,4000,900); mj_settle(); mj_kept = g_los_overlay_published;
    mock_threads = 5; memset(&g_los_work,0,sizeof g_los_work); g_los_mesh_job.stamps_map = 0;
    for (u32 i = 0; i < 300 && !failed; i++) {
        mj_at(20000-(float)i*100,-9000,900); tick += 200; CHECK(mj_update());
        if (i % 3 == 1) { mj_unit.id = 9; mj_update(); for (u32 spin = 0; spin < i*50; spin++) __asm__ volatile("pause"); mj_update(); }
        else if (i % 3 == 2) mj_settle();
        if (i % 10) continue;
        mj_at(-5000,4000,900); mj_settle(); mj_layers();
        const los_overlay_header *h = &g_los_overlay_published.header;
        CHECK(h->field && !memcmp(g_los_overlay_published.depth,mj_kept.depth,129*129*sizeof mj_kept.depth[0]));
        for (u32 k = 0; k < 129*129; k++) CHECK(g_los_overlay_published.points[k].state == mj_kept.points[k].state &&
            (mj_kept.points[k].state == 4 || !memcmp(g_los_overlay_published.points[k].position,mj_kept.points[k].position,12)));
        CHECK(!memcmp(g_los_overlay_published.ring,mj_kept.ring,sizeof mj_kept.ring));
    }
    CHECK(g_los_work.threads == 5);
    while (LOS_GET(running)) sched_yield();
    /* Through the hook, as in the game: the mesh is ours, and the engine's sweep takes over without MESH. */
    g_los_work.threads = 0;         /* they sleep on; the callbacks do the work again */
    g_los_sweep = 1; los_overlay_clear(); hold_mode(1); missing_terrain = 0;
    *(u32 *)(viewing_player+0x5C) = 0; visibility_module[0x28] = 2; g_los_motion_id = 0xFFFFFFFFu;
    cursor[0x70] = 1; *(u32 *)(selection+0x30) = 1; *(u32 *)(cw_manager+0x64) = (u32)viewing_player;
    for (u32 i = 0; i < 40; i++) update_cursor();
    CHECK(g_los_overlay_published.header.active && g_los_overlay_published.header.complete && !g_los_overlay_work.header.active);
    CHECK(g_los_overlay_published.header.started_tick == g_los_mesh_job.started && g_los_mesh_job.shown.id == 7);
    drawn_on_map = 1; allocated_quads = 0; los_render_overlay(batch); drawn_on_map = 0; CHECK(FRONT.valid && FRONT.key.sequence == g_los_overlay_published.header.sequence);
    started = g_los_mesh_job.started;
    g_los_controls &= ~LOS_CONTROL_MESH; for (u32 i = 0; i < 40; i++) update_cursor();
    CHECK(g_los_overlay_work.header.active && !g_los_overlay_published.header.mesh && g_los_mesh_job.started == started);
    g_los_controls |= LOS_CONTROL_MESH; for (u32 i = 0; i < 40; i++) update_cursor();
    CHECK(!g_los_overlay_work.header.active && g_los_overlay_published.header.mesh && g_los_overlay_published.header.complete);
    hold_mode(0); update_cursor(); CHECK(!g_los_overlay_published.header.active);
    g_los_sweep = 0; g_los_overlay_cells = cells; minimum_range = minimum; distance_multiplier = multiplier; counter_step = 0;
    cw_mirror_engine(0); cw_end(); los_overlay_clear();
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
            CHECK(world_close(frame->points[i].position[2],terrain_z(frame->points[i].position[0],frame->points[i].position[1]),.05f));
        }
        CHECK(inside > 2000 && inside-(ground_queries-queries) <= 1);   /* the eye itself needs no ray */
        CHECK(sweep == 1 ? !asked : sweep == 2 ? asked > 0 && asked < inside/8 : asked == inside);
    }
    g_los_battle = (u8 *)g_los_battle-4;
}

/* The game's line shader, from its OpenGL build (pc/shader/v34/opengl.shc): what a vertex puts out, before blending as
 * out+ground*(1-alpha). Away from edges U and V do not change over a pixel, so both derivatives are at their least. */
static float unit(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
static void line_shader(const gd_mesh_vertex *v, float out[4])
{
    float x = v->u*7.69231e-5f, style = v->width, d = .0001f, c[4] = {(v->colour >> 16 & 255)/255.f,(v->colour >> 8 & 255)/255.f,(v->colour & 255)/255.f,(v->colour >> 24)/255.f};
    float stripe = unit((unit(-1.16667f+3.33333f*(v->v+.5f*d))-unit(-1.16667f+3.33333f*(v->v-.5f*d)))/(3.33333f*d));
    float f = 2*x-.5f; f -= (float)(int)f;
    float dash = unit((unit(1.66667f-6.66667f*(f+.5f*d))-unit(1.66667f-6.66667f*(f-.5f*d)))/(-6.66667f*d));
    for (u32 i = 0; i < 4; i++) out[i] = c[i]*c[3]*stripe*.5f*unit(x)*(1-style)+c[i]*dash*stripe*style;
}
static void check_true_colours(void)
{
    gd_mesh_vertex v; float out[4];
    g_true_colours = 1;
    gd_mesh_point(&v,1,2,3,0xC07A3D9C); line_shader(&v,out);      /* violet: its own light, and all of its alpha */
    CHECK(world_close(out[3],0xC0/255.f,.01f));
    static const float light[3] = {.1975f,.0430f,.3393f};           /* (channel/255)^2.2 */
    for (u32 i = 0; i < 3; i++) { float want = light[i]*GD_LIGHT*0xC0/255.f; CHECK(world_close(out[i],want,.006f)); }
    gd_mesh_point(&v,0,0,0,0xFFFF0000); line_shader(&v,out); CHECK(world_close(out[0],GD_LIGHT,.01f) && !out[1] && !out[2] && world_close(out[3],1,.01f));
    gd_mesh_point(&v,0,0,0,0x007A3D9C); CHECK(!v.colour);         /* a soft edge's clear side */
    /* the same colour again as a caption's: brighter, and white too */
    u32 line, text;
    gd_mesh_point(&v,0,0,0,0xFF7A3D9C); line = v.colour;
    g_gd_text = 1; gd_mesh_point(&v,0,0,0,0xFF7A3D9C); text = v.colour;
    CHECK((text & 255) > (line & 255)*3/2);
    gd_mesh_point(&v,0,0,0,0xFFFFFFFF); line_shader(&v,out); CHECK(world_close(out[0],GD_TEXT_LIGHT,.01f) && world_close(out[3],1,.01f));
    g_gd_text = 0; gd_mesh_point(&v,0,0,0,0xFF7A3D9C); CHECK(v.colour == line);
    /* white, and everything with the switch off: as before */
    gd_mesh_point(&v,0,0,0,0xA0FFFFFF); CHECK(v.colour == 0xA0FFFFFF && v.u == 13000 && !v.width);
    g_true_colours = 0; gd_mesh_point(&v,0,0,0,0xC07A3D9C); CHECK(v.colour == 0xC07A3D9C && v.u == 13000 && !v.width);
    line_shader(&v,out); CHECK(world_close(out[3],.5f*0xC0*0xC0/65025.f,.01f));
}

/* White stands for the player's colours of hidden ground and its edge, in the recorded mesh and in the moving picture; a ribbon's white
 * is white, and so is no ring's. */
static void check_tint(void)
{
    g_co[CO_HIDDEN] = 0x123456; g_co[CO_EDGE] = 0x654321;
    CHECK(gd_layer_tint(0x30FFFFFF,los_layer_white(LOS_DRAW_FILL)) == 0x30123456 && gd_layer_tint(0xA0FFFFFF,los_layer_white(LOS_DRAW_GRID)) == 0xA0123456);
    CHECK(gd_layer_tint(0xFFFFFFFF,los_layer_white(LOS_DRAW_STROKE)) == 0xFF654321);
    for (u32 i = 0; i < 5; i++) for (u32 mode = LOS_MODE_SPOTTING; mode <= LOS_MODE_EXPOSURE; mode++) {
        u32 ring = los_detection_colour(mode,i);
        CHECK(gd_layer_tint(ring,0x654321) == ring);
    }
    los_soft_begin(batch,0,LOS_DRAW_STROKE); CHECK(g_gd_soft_out.white == 0x654321);
    gd_ribbon_begin(batch,world_units_per_metre()); CHECK(g_gd_soft_out.white == 0xFFFFFF);
    g_co[CO_HIDDEN] = g_co_default[CO_HIDDEN]; g_co[CO_EDGE] = g_co_default[CO_EDGE];
}

/* A recorded mesh is replayed until something it was made of changes, and leaves out what the camera cannot see. */
static void check_recorded_mesh(void)
{
    check_contour_islands();   /* leaves a finished frame with fill, grid and strokes on screen */
    short_indices = 0;
    emitted = copied_vertices = 0; los_render_overlay(batch);
    u32 all = emitted, copied = copied_vertices, built = FRONT.tick;
    const u32 edge = LOS_EDGE_PIECES;   /* the line around it all is not recorded */
    CHECK(all > 500+edge && FRONT.valid && set_quads(&FRONT)+edge == all && copied < all*3);
    for (u32 i = 0; i < LOS_LAYERS; i++) CHECK(!FRONT.layer[i].overflow && FRONT.layer[i].quads && !FRONT.layer[i].grid);
    tick++; emitted = 0; los_render_overlay(batch);
    CHECK(emitted == all && FRONT.tick == built);
    /* Settings apply at once. */
    g_los_overlay_grid_metres = 0; emitted = 0; los_render_overlay(batch); u32 bare = emitted;
    CHECK(bare < all && set_quads(&FRONT)+edge == bare && !FRONT.layer[LOS_DRAW_GRID].quads);
    g_los_overlay_grid_metres = 100;
    g_los_overlay_opacity = 50; los_render_overlay(batch); CHECK(FRONT.layer[LOS_DRAW_FILL].chunk[0].colour == 0x18FFFFFF);
    g_los_overlay_opacity = 100;
    /* A camera looking elsewhere: clip x = x-5000, w = 1 puts everything far off the left edge. */
    float m[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, -5000,0,0,1};
    for (u32 i = 0; i < 16; i++) g_view_clip[i] = m[i];
    for (u32 i = 0; i < 3; i++) g_view_eye[i] = 0;
    g_view_eye_set = viewed = 1; g_view_eye_tick = tick;
    emitted = 0; los_render_overlay(batch); CHECK(!emitted);
    m[0] = m[5] = .001f; m[12] = 0; for (u32 i = 0; i < 16; i++) g_view_clip[i] = m[i];
    /* Every line of the grid and of the boundary in three strips now: a pixel is a unit, and the line far wider. */
    u32 lines = FRONT.layer[LOS_DRAW_GRID].quads+FRONT.layer[LOS_DRAW_STROKE].quads;
    emitted = 0; los_render_overlay(batch); CHECK(emitted == all+2*lines+2*edge);
    m[0] = m[5] = .00001f; for (u32 i = 0; i < 16; i++) g_view_clip[i] = m[i];
    emitted = 0; los_render_overlay(batch); CHECK(emitted == all+lines+2*edge);   /* narrower than one: in two, but for the line around it */
    g_view_clip[12] = -5000; g_view_eye_tick = tick-1000;   /* an old camera hides nothing */
    emitted = 0; los_render_overlay(batch); CHECK(emitted == all);
    g_view_eye_set = viewed = 0;
    /* A fault left a layer half built: it is built again. */
    FRONT.valid = 0; FRONT.layer[LOS_DRAW_GRID].quads = 3; FRONT.layer[LOS_DRAW_GRID].grid = &g_los_render_build.grid;
    emitted = 0; los_render_overlay(batch); CHECK(emitted == all && FRONT.valid);
    /* Layers that do not fit are drawn piece by piece, every frame, the same shapes in the same order. */
    static u32 picture[512*512];
    for (u32 i = 0; i < 512*512; i++) contour_pixels[i] = 0x20372B;
    capture_contours = 1; los_render_overlay(batch); memcpy(picture,contour_pixels,sizeof picture);
    u32 rooms[LOS_LAYERS];
    for (u32 i = 0; i < LOS_LAYERS; i++) { rooms[i] = FRONT.layer[i].quad_room; FRONT.layer[i].quad_room = FRONT.layer[i].quads/3; }
    FRONT.valid = 0;
    for (u32 frame = 0; frame < 2; frame++) {
        for (u32 i = 0; i < 512*512; i++) contour_pixels[i] = 0x20372B;
        emitted = 0; los_render_overlay(batch);
        CHECK(emitted == all && !memcmp(picture,contour_pixels,sizeof picture));
        for (u32 i = 0; i < LOS_LAYERS; i++) CHECK(FRONT.layer[i].overflow && !FRONT.layer[i].stream);
    }
    capture_contours = 0;
    for (u32 i = 0; i < LOS_LAYERS; i++) FRONT.layer[i].quad_room = rooms[i];
    FRONT.valid = 0; emitted = 0; los_render_overlay(batch);
    CHECK(emitted == all && !FRONT.layer[0].overflow && !FRONT.layer[1].overflow && !FRONT.layer[2].overflow);
}

/* The mesh ends at the map's border, at any lattice spacing: fill, grid and boundary are cut there. */
static void check_map_border(void)
{
    los_overlay_frame *frame = &g_los_overlay_work;
    memset(&frame->header,0,sizeof frame->header);
    memset(frame->edge_hash,0,sizeof frame->edge_hash);
    frame->header.units_per_metre = 1; frame->header.radius = 100000; frame->header.bordered = 1;
    const los_overlay_quad patch = {0,1,2,3};
    const float xy[4][2] = {{100,500},{100,100},{500,500},{500,100}};      /* 400 x 400 */
    /* low x, low y, high x, high y, and the area left of the whole patch. */
    static const float borders[7][5] = {{0,0,1000,1000,160000},{250,0,1000,1000,100000},{0,0,1000,330,92000},
        {250,330,1000,1000,42500},{200,200,300,300,10000},{600,0,1000,1000,0},{0,0,1000,100,0}};
    for (u32 b = 0; b < 7; b++) for (u32 mask = 1; mask < 16; mask++) {
        memcpy(frame->header.border,borders[b],16);
        for (u32 i = 0; i < 4; i++) frame->points[i] = (world_overlay_point){{xy[i][0],xy[i][1],xy[i][0]*.5f},(mask & (1u<<i)) ? 2 : 1};
        float area = 0;
        for (int pass = 0; pass < LOS_LAYERS; pass++) {
            u32 quads = 0;
            CHECK(probe_patch(frame,&patch,pass,&quads));
            for (u32 i = 0; i < quads*4; i++) {
                const float *v = g_gd_overlay_vertices[i].position;
                CHECK(v[0] >= borders[b][0]-.001f && v[1] >= borders[b][1]-.001f && v[0] <= borders[b][2]+.001f && v[1] <= borders[b][3]+.001f);
                if (pass == LOS_DRAW_FILL) CHECK(world_close(v[2],v[0]*.5f+26,.01f));
            }
            if (pass == LOS_DRAW_FILL) for (u32 q = 0; q < quads; q++) {
                const gd_mesh_vertex *v = &g_gd_overlay_vertices[q*4];
                area -= triangle_area(v,v+3,v+1)+triangle_area(v,v+2,v+3);
            }
            if (b == 4 && pass == LOS_DRAW_GRID) CHECK(mask != 15 || quads);
            if (b >= 5) CHECK(!quads);
        }
        if (mask == 15) CHECK(world_close(area,borders[b][4],1));
        else CHECK(area >= -.01f && area <= borders[b][4]+1);
    }
    /* Edges far beyond it are not worth a ray; those next to it are. */
    frame->header.step = 600; memcpy(frame->header.border,borders[5],16); frame->header.cells = 512;
    frame->points[0].state = 1; frame->points[1].state = 2;
    CHECK(los_contour_enter(frame,0,1) != LOS_CONTOUR_MAX_EDGES);          /* x = 100, within a step of 600 */
    frame->header.step = 300; frame->header.edge_count = 0; memset(frame->edge_hash,0,sizeof frame->edge_hash);
    CHECK(los_contour_enter(frame,0,1) == LOS_CONTOUR_MAX_EDGES);
    memset(&frame->header,0,sizeof frame->header);
}

/* Joining: pieces in any order become one line while its chord stays by the joints, and never bridge a gap. */
static u32 joined; static float joined_length, joined_from[64][2], joined_to[64][2];
static int joined_line(los_layer *b, const los_overlay_frame *f, u32 axis, float c, const float *from, const float *to)
{
    (void)b; (void)f;
    CHECK(axis == 0 && c == 300 && joined < 64);
    memcpy(joined_from[joined],from,8); memcpy(joined_to[joined],to,8);
    joined++; joined_length += to[0]-from[0]; return 1;
}
static void check_grid_joining(void)
{
    los_grid *grid = &g_los_render_build.grid;
    los_overlay_header h;
    memset(&h,0,sizeof h);
    h.radius = 4000; h.origin[0] = h.origin[1] = 0;
    static const float bends[4] = {0,3,30,400};   /* how far every other joint dips */
    for (u32 test = 0; test < 5; test++) {
        los_grid_begin(grid,&h,100); joined = 0; joined_length = 0;
        for (u32 i = 0; i < 40; i++) {
            u32 k = i*17%40;   /* shuffled; test 4 leaves a hole */
            if (test == 4 && k == 20) continue;
            world_overlay_point p[2];
            for (u32 e = 0; e < 2; e++) {
                p[e].position[0] = 300; p[e].position[1] = -2000+(float)(k+e)*100;
                p[e].position[2] = (k+e)&1 ? 1000-bends[test%4] : 1000;
            }
            CHECK(los_grid_add(grid,0,3,&p[i&1],&p[!(i&1)]));
        }
        CHECK(los_grid_flush(grid,0,0,joined_line) && !grid->count);
        CHECK(world_close(joined_length,test == 4 ? 3900 : 4000,.1f));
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
    g_world_distance_multiplier = &distance_multiplier;
    g_los_overlay_minimum_range = &minimum_range;
    g_los_key_state = key_state; g_clock_frequency = 1000000;
    g_los_battle = world;   /* any battle */
    check_battle_only();
    g_world_terrain_manager = &manager;
    g_world_floor_root = &no_floor;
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
    g_world_terrain = ground_terrain; g_los_cells = ground_cells; g_los_walk = ground_walk;
    g_los_type = ground_type; g_los_type_blocks = ground_blocks; g_los_forest_cost = ground_forest;
    g_los_map_add = ground_map_add; g_los_map_cleanup = ground_map_cleanup;
    g_los_vector_free = ground_free; g_los_allocator = ground_allocator; g_los_allocator_free = ground_allocator_free;
    check_extra_features();
    check_supply_radius();
    check_true_colours();
    check_tint();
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
    terrain_types[1][0x55] = 1; *(float *)(terrain_types[1]+0xC) = 2; *(float *)(terrain_types[1]+0x10) = 4;
    CHECK(los_ground_test_from(&context,context.eye,endpoint,offset,&blocked) == 12840 && !blocked);
    minimum_range = 12900;
    CHECK(los_ground_test_from(&context,context.eye,endpoint,offset,&blocked) == 12900 && !blocked); minimum_range = 0;
    use_heap_vectors = 1;
    los_ground_test_from(&context,context.eye,endpoint,offset,&blocked);
    CHECK(frees == 5 && allocator_frees == 1); use_heap_vectors = 0;
    *(u32 *)(shooter_spatial+0xE4) = shooter_kind = 4;
    CHECK(los_ground_prepare(&context,shooter,0,LOS_MODE_SPOTTING) && context.forest == 0.75f);
    CHECK(los_ground_test_from(&context,context.eye,endpoint,offset,&blocked) == 12720);     /* a cost of 3.5 up there */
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
    los_listen(); g_battlefield_ok = 1;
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
    CHECK(world_close(g_los_overlay_work.header.origin[0],200,0.1f));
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
    orig_world_proxy_update = proxy_update; orig_world_proxy_destroy = proxy_destroy;
    g_render_task_allocate = task_allocate; g_render_task_construct = task_construct;
    g_render_task_register = task_register; g_render_task_destroy = task_destroy; g_render_task_manager = &task_manager;
    g_render_task_reschedule = task_reschedule;
    *(u32 *)(proxy+0x98) = (u32)task_resources; *(u32 *)(task_resources+0x10) = (u32)task_resource;
    *(u32 *)(task_resource+0x2C) = (u32)batch;
    hk_world_proxy_update(proxy); hk_world_proxy_update(proxy);
    CHECK(tasks_registered == 1 && tasks_allocated == 1 && proxy_updates == 2);
    /* First callbacks usually run before Alt is pressed. They must stay scheduled. */
    alt = 0; emitted = 0;
    dispatch_task(tasks[0]); dispatch_task(tasks[0]);
    CHECK(task_callbacks == 2 && tasks_rescheduled == 2 && emitted == 0);
    alt = 1;
    for (u32 i = 0; i < 700 && !g_los_overlay_work.header.complete; i++) update_cursor();
    emitted = 0; dispatch_task(tasks[0]); CHECK(emitted >= WORLD_OVERLAY_RING && task_callbacks == 3);
    alt = 0; u32 prior_emitted = emitted; dispatch_task(tasks[0]); CHECK(emitted == prior_emitted);
    alt = 1; dispatch_task(tasks[0]); CHECK(emitted > prior_emitted && task_callbacks == 5);
    CHECK(hk_world_proxy_destroy(proxy,5) == proxy && proxy_destroys == 1 && tasks_removed == 1);
    dispatch_task(tasks[0]); CHECK(task_callbacks == 5 && !tasks_pending[0]);
    hk_world_proxy_update(proxy); CHECK(tasks_registered == 2); hk_world_proxy_destroy(proxy,5);
    CHECK(tasks_removed == 2 && !g_world_tick_busy && !g_gd_overlay_render_busy);
    check_whole_level_refinement();
    check_mesh_reduction();
    /* Stock tactical conversion and radius still use live optics. */
    distance_multiplier = .35f; optics_range = 260000;
    CHECK(world_close(optics_range/world_units_per_metre(),3500,.01f));
    alt = 1; g_los_overlay_cells = 64;
    los_overlay_clear(); update_cursor();
    CHECK(world_close(g_los_overlay_work.header.radius,LOS_DETECTION_CALIBRATION*207792.203f,1));
    optics_range = 312000; update_cursor();
    CHECK(world_close(g_los_overlay_work.header.radius,LOS_DETECTION_CALIBRATION*207792.203f,1));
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
        emitted=0; los_render_overlay(batch); CHECK(emitted >= WORLD_OVERLAY_RING);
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
        const world_overlay_point *point = &frame->points[i];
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
    CHECK(emitted>WORLD_OVERLAY_RING && allocations==commits);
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
    check_map_border();
    check_grid_joining();
    check_height_reuse();
    check_query_shortcut();
    check_cached_world();
    check_relief_ray();
    check_tracer_verdicts();
    check_comparison();
    check_border();
    check_height_cost(); check_sweep();
    check_sweep_comparison();
    check_mesh_job();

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
    g_true_colours = 0;     /* but where a test turns it on */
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
