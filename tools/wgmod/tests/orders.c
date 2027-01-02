/* Order display regression tests: the producer's reading of mocked sim modules (current order, planned route,
 * Shift queue, ownership, target visibility), ground sampling and its cache, fading, and render submission.
 * Engine/Win32 calls are mocked; this does not prove the Windows ABI or the game's layouts. */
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
static int failed;
static u32 tick = 100000;
static long long counter;
static void *memset(void *d,int c,u32 n) { u8 *p=d; while(n--) *p++=(u8)c; return d; }
static void *memcpy(void *d,const void *s,u32 n) { u8 *p=d; const u8 *q=s; while(n--) *p++=*q++; return d; }
static int memcmp(const void *a,const void *b,u32 n) { const u8 *p=a,*q=b; for (; n--; p++,q++) if (*p!=*q) return *p-*q; return 0; }
static void log_s(const char *s) { (void)s; }
static void log_hex(const char *s,u32 v) { (void)s; (void)v; }
#define IMAGE_LO 0x00400000u
#define IMAGE_HI 0x02268000u
static int heap_ptr(const void *p) { return (u32)p >= 0x10000; }
#ifndef WG_FUZZ_PROBE   /* tests/fuzz-orders.c supplies probes that really test whether memory is readable */
static int mapped_ptr(const void *p, u32 n) { (void)n; return heap_ptr(p); }
static int probe_copy(void *dst, const void *src, u32 n) { if (!heap_ptr(src)) return 0; memcpy(dst,src,n); return 1; }
static int probe_readable(const void *p, u32 n) { (void)n; return heap_ptr(p); }
#endif
static u32 WINAPI GetTickCount(void) { return tick; }
static BOOL WINAPI QueryPerformanceCounter(long long *out) { *out=counter++; return 1; }
static BOOL WINAPI QueryPerformanceFrequency(long long *out) { *out=1000000; return 1; }
static void *WINAPI VirtualAlloc(void *at,u32 n,u32 kind,u32 protect)
{ (void)at; (void)kind; (void)protect; void *p = mmap(0,n,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_32BIT,-1,0); return p == MAP_FAILED ? 0 : p; }
static BOOL WINAPI VirtualFree(void *p,u32 n,u32 kind) { (void)p; (void)n; (void)kind; return 1; }
static HANDLE WINAPI CreateThread(void *a,u32 stack,u32 (WINAPI *run)(void *),void *with,u32 flags,u32 *id) { (void)a; (void)stack; (void)run; (void)with; (void)flags; (void)id; return 0; }
static BOOL WINAPI SetThreadPriority(HANDLE h,int p) { (void)h; (void)p; return 1; }
static BOOL WINAPI CloseHandle(HANDLE h) { (void)h; return 1; }
static HANDLE WINAPI CreateSemaphoreA(void *a,int first,int most,const char *name) { (void)a; (void)first; (void)most; (void)name; return 0; }
static BOOL WINAPI ReleaseSemaphore(HANDLE h,int n,int *before) { (void)h; (void)n; (void)before; return 1; }
static u32 WINAPI WaitForSingleObject(HANDLE h,u32 ms) { (void)h; (void)ms; return 1; }
static void WINAPI GetSystemInfo(void *out) { ((u32 *)out)[5] = 1; }
static HANDLE WINAPI GetModuleHandleA(const char *s) { (void)s; return 0; }
static void *WINAPI GetProcAddress(HANDLE h,const char *s) { (void)h; (void)s; return 0; }
#include "patch-stub.h"
static int g_los_overlay = 1;
static u32 g_los_overlay_cells=512, g_los_overlay_budget=3000, g_los_overlay_opacity=100, g_los_overlay_grid_metres=100;
static int g_los_profile, g_los_check, g_los_sweep, g_los_alt_double_tap;
static int g_artillery;
static u32 g_salvo_text_size = 100, g_salvo_text_scaling = 100;
static int g_orders = 1, g_orders_always, g_orders_incoming = 1;
static u32 g_orders_always_opacity = 100;
#define WG_HOST_NOGUARD   /* guards run their body once: the asm is i386 (tests/crash-log.c covers it) */
#include "lib/fault_guard.h"
static const u8 *g_test_clock;
#define SIM_CLOCK (&g_test_clock)
#include "modules/los/los.h"
#include "modules/orders/orders.h"
#include "modules/artillery/artillery.h"
extern int puts(const char *);
extern int printf(const char *,...);
#define CHECK(c) do { if (!(c) && !failed) { failed=__LINE__; printf("Failed line %d: %s\n",__LINE__,#c); } } while(0)

/* World: one unit metre (multiplier 26), terrain z = 1000 + x/10 + y/20, water (no terrain) beyond x = 5000. */
static float multiplier = 26;
static u32 height_queries;
static float terrain(float x, float y) { return 1000+x*.1f+y*.05f; }
static u8 THISCALL mock_terrain(void *self,const float *from,const float *to,float *hit,int flag)
{
    (void)self; (void)to; (void)flag;
    height_queries++;
    if (from[0] > 5000) return 0;
    hit[0] = from[0]; hit[1] = from[1]; hit[2] = terrain(from[0],from[1]);
    return 1;
}

enum { K_STATE = 1, K_GROUPABLE, K_GROUP, K_HANDLER, K_LINK, K_COMPANY, K_GHOST };
#define OWN 5u
#define ENEMY 6u
#define TEAM_ID 16u
#define OTHER_TEAM_ID 17u
#define GROUP0 0x10020u
#define GROUP1 0x10021u
static u8 keys[0x150];
static void *keys_ptr = keys;
static u32 tables[0x202];
static u8 world[0x70], player[0x60], other_player[0x60];
static void *world_ptr = world;
static u32 tokens[0x40];
static u32 tokens_ptr;
static u32 object_data[32];
static u8 objects[0x50*15];
static u32 banks = 2;
static u8 units[2][0x150], spatial[2][0xE8], visibility[2][0x200];
static u8 state[2][0x50], groupable[0x30], group0[0xF4], group1[0xF4], handler[0x2D0], link[2][0x18], company[2][0x18];
static u8 move_params[0x18], attack_params[0x10], load_params[0x1C], dest_params[0x10];
static u8 waypoints[4*0x34];
static u32 queue[2];
static u8 cursor[0x40], selection[0x34];
static u32 selected[2];

/* One collection per key: its virtual +40 fills the first span with that key's modules, indexed by id & FFFF. */
static u32 span_data[8][64];
static struct { u32 vt; u32 key; } collections[8];
static void THISCALL spans(void *self, module_span *first, module_span *second)
{
    u32 key = ((u32 *)self)[1];
    first->p = (u32)span_data[key]; first->n = 64; second->p = 0; second->n = 0;
}
static u32 collection_vt[0x11];

static void put_module(u32 key, u32 id, u8 *module, u32 vtable)
{
    *(u32 *)module = vtable; *(u32 *)(module+8) = id;
    span_data[key][id & 0xFFFF] = (u32)module;
}

static void put_unit(u32 i, u32 id, float x, float y, u32 team_object)
{
    *(u32 *)(units[i]+0x20) = id;
    *(u32 *)(units[i]+0xE4) = (u32)spatial[i] | 1;       /* low bits are masked off */
    float *p = (float *)(spatial[i]+0x30);
    p[0] = x; p[1] = y; p[2] = terrain(x,y);
    *(u32 *)(units[i]+0x140) = (u32)visibility[i];
    object_data[id] = (u32)units[i];
    put_module(K_LINK,id,link[i],UO_VT_LINK_TEAM);
    *(u32 *)(link[i]+0x10) = team_object;
    put_module(K_COMPANY,id,company[i],UO_VT_COMPANY_UNIT);
    *(u32 *)(company[i]+0x10) = 30+i;   /* a stack without modules of its own */
}

#define GHOST 9u
#define STACK 11u
static u8 ghost[0x54], production[0xB4], purchase[0x98];
/* A purchase of the player's: from (-300,50) to (200,50), stack STACK. */
static void put_ghost(void)
{
    *(u32 *)(keys+0x7C) = K_GHOST; *(u32 *)(keys+UO_KEY_COMPANY_UNIT) = K_COMPANY;
    tables[K_GHOST] = (u32)&collections[K_GHOST]; tables[K_COMPANY] = (u32)&collections[K_COMPANY];
    put_module(K_GHOST,GHOST,ghost,IN_VT_GHOST);
    *(u32 *)(ghost+0x3C) = (u32)production;
    *(u32 *)production = IN_VT_PRODUCTION; *(u32 *)(production+0x38) = (u32)purchase; *(u32 *)(production+0x3C) = STACK;
    *(u32 *)(production+0x40) = *(u32 *)(production+0x44) = ~0u;
    *(u32 *)(purchase+8) = (u32)player;
    float *to = (float *)(production+0x48), *from = (float *)(production+0xA4);
    to[0] = 200; to[1] = 50; to[2] = 1000; from[0] = -300; from[1] = 50; from[2] = 1000;
    g_in_ok = 1; g_in_last = 0;
}

/* What the path finder is asked and answers: an L-shaped way, by default. */
static u8 in_movement[0x38], in_descriptor[0x100], in_part[0x20], in_part_keys[0x94], in_graphs[0x2C], in_graph[0x20], in_finder[4];
static u8 in_parts[8], *in_part_keys_p = in_part_keys;
static u8 in_segments[400*0x20];
static u32 in_asked, in_opened, in_segment_count = 2;
static in_question in_last;
/* The mod always uses one answer. A junk code pointer of tests/fuzz-orders.c can land in here with some other address: that
 * must not look like the mod writing to it. */
static void *THISCALL in_mock_open(void *a)
{
    static void *answer;
    if (!answer) answer = a;
    if (a == answer) { memset(a,0,sizeof(in_answer)); in_opened++; }
    return a;
}
static void *THISCALL in_mock_close(void *a) { in_opened--; return a; }
static u8 THISCALL in_mock_find(void *self, const void *q, void *answer)
{
    if (self != in_finder) return 0;
    in_asked++; memcpy(&in_last,q,sizeof in_last);
    in_answer *a = answer;
    a->segment = in_segments; a->count = in_segment_count;
    for (u32 i = 0; i < in_segment_count; i++) {   /* down to y = -200 on the first, then along to x */
        float *s = (float *)(in_segments+i*0x20), k = (float)i/(float)(in_segment_count > 1 ? in_segment_count-1 : 1);
        s[0] = i ? s[-8+3] : in_last.from.x; s[1] = i ? s[-8+4] : in_last.from.y;
        s[3] = in_last.from.x+(in_last.to.x-in_last.from.x)*k; s[4] = i+1 == in_segment_count ? in_last.to.y : -200;
    }
    return in_segment_count != 0;
}
static const u8 *THISCALL in_mock_part(const void *d, const u32 *key) { return d == in_descriptor && *key == 0x77 ? in_part : 0; }
static void put_vehicle(u32 i, u32 id)
{
    *(u32 *)(handler+4) = (u32)in_movement; *(float *)(in_movement+0x20) = .25f; in_movement[0x34] = 1;
    (void)id; *(u32 *)(units[i]+0x28) = (u32)in_descriptor;
    *(u32 *)(in_descriptor+0xF8) = 3; *(u32 *)(in_descriptor+0x2C) = (u32)in_parts; *(u32 *)(in_descriptor+0x30) = 1;
    *(u32 *)in_parts = 0x77; *(u32 *)(in_part_keys+0x90) = 0x77; *(u32 *)(in_part+0x1C) = 0x1234;
    *(u32 *)(world+0x28) = (u32)in_graphs; *(u32 *)(world+0x2C) = (u32)in_finder;
    for (u32 k = 0; k < 5; k++) *(u32 *)(in_graphs+0x18+k*4) = (u32)in_graph;
    static float radius = 90;
    g_in_radius = &radius; g_in_part_keys = &in_part_keys_p;
    g_in_open = in_mock_open; g_in_close = in_mock_close; g_in_find = in_mock_find; g_in_part = in_mock_part;
}

static void set_selection(u32 n, u32 a, u32 b)
{
    selected[0] = a; selected[1] = b;
    *(u32 *)(selection+0x2C) = (u32)selected; *(u32 *)(selection+0x30) = n;
}

static void setup(void)
{
    if (!g_ground_ok) { install_ground_marks(); install_orders(); install_artillery(); }
    g_world_distance_multiplier = &multiplier;
    g_world_terrain_manager = &world_ptr;
    static void *no_floor; g_world_floor_root = &no_floor;   /* no border known */
    g_world_terrain = mock_terrain;
    g_module_keys = &keys_ptr;
    g_module_tables = tables;
    *(u32 *)(keys+0xC8) = K_STATE; *(u32 *)(keys+0x80) = K_GROUPABLE; *(u32 *)(keys+0x88) = K_GROUP;
    *(u32 *)(keys+0xA8) = K_HANDLER; *(u32 *)(keys+0x98) = K_LINK;
    *(u32 *)(keys+UO_KEY_COMPANY_UNIT) = K_COMPANY; tables[K_COMPANY] = (u32)&collections[K_COMPANY];
    collection_vt[0x10] = (u32)spans;
    for (u32 k = 1; k < 8; k++) { collections[k].vt = (u32)collection_vt; collections[k].key = k; }
    tables[K_STATE] = (u32)&collections[K_STATE]; tables[K_GROUPABLE] = (u32)&collections[K_GROUPABLE];
    tables[K_HANDLER] = (u32)&collections[K_HANDLER]; tables[K_LINK] = (u32)&collections[K_LINK];
    tables[0x101+K_GROUP] = (u32)&collections[K_GROUP];        /* the group modules are bank 1 */
    for (u32 i = 0; i < 0x40; i++) tokens[i] = 0x1000+i*4;     /* token value of field i*4 */
    tokens_ptr = (u32)tokens;
    g_uo_tokens = &tokens_ptr;
    *(u32 *)(objects+4) = (u32)object_data; *(u32 *)(objects+8) = 32;
    g_uo_objects = objects; g_uo_object_banks = &banks;
    object_data[TEAM_ID] = (u32)player; object_data[OTHER_TEAM_ID] = (u32)other_player;
    *(u32 *)(world+0x64) = (u32)player; *(u32 *)(player+0x5C) = 3;
    put_unit(0,OWN,100,100,TEAM_ID);
    put_unit(1,ENEMY,700,300,OTHER_TEAM_ID);
    visibility[1][0x28+3*16] = 2;
    /* Current order: Move to (420,110); the planned route drives through (300,150) to (400,100). */
    put_module(K_STATE,OWN,state[0],UO_VT_STATE_ENGINE);
    *(u32 *)(state[0]+0x10) = tokens[0x18/4];
    *(u32 *)(state[0]+0x18) = (u32)move_params;
    *(u32 *)move_params = UO_VT_MOVE;
    float *dest = (float *)(move_params+4); dest[0] = 420; dest[1] = 110; dest[2] = 0;
    put_module(K_HANDLER,OWN,handler,OD_VT_LAND_HANDLER);
    const float route[3][2] = {{150,100},{300,150},{400,100}};
    for (u32 i = 0; i < 3; i++) memcpy(waypoints+i*0x34+4,route[i],8);
    *(u32 *)(handler+0x25C) = (u32)waypoints; *(u32 *)(handler+0x260) = 3; *(int *)(handler+0x264) = 1;
    /* Queue: [the group being executed, a Shift attack on the enemy]. */
    put_module(K_GROUPABLE,OWN,groupable,UO_VT_GROUPABLE);
    queue[0] = GROUP0; queue[1] = GROUP1;
    *(u32 *)(groupable+0x1C) = (u32)queue; *(u32 *)(groupable+0x20) = 2;
    /* The group being executed: the Move, a plain one (options byte +1 nonzero). */
    put_module(K_GROUP,GROUP0,group0,UO_VT_GROUP);
    *(u32 *)(group0+0x88) = tokens[0x18/4];
    group0[UO_GROUP_OPTIONS+1] = 1;
    put_module(K_GROUP,GROUP1,group1,UO_VT_GROUP);
    *(u32 *)(group1+0x88) = tokens[0x24/4];
    *(u32 *)(group1+0x90) = (u32)attack_params;
    group1[UO_GROUP_OPTIONS+1] = 1;
    *(u32 *)attack_params = UO_VT_ATTACK; *(u32 *)(attack_params+4) = ENEMY;
    *(u32 *)(cursor+0x3C) = (u32)selection;
    set_selection(1,(u32)units[0],0);
}

static void refresh(void) { tick += GM_PERIOD_MS; gm_update(cursor,0,0); }

static const gm_frame *published(void) { return &g_gm_published; }

static float centre(const gm_frame *f, const gm_strip *s, u32 i, u32 axis)
{ return (f->p[s->start+i*2].position[axis]+f->p[s->start+i*2+1].position[axis])*.5f; }

static int strip_known(const gm_frame *f, const gm_strip *s)
{
    for (u32 i = 0; i < s->pairs*2; i++) if ((f->p[s->start+i].state & 0xFF) != 1) return 0;
    return 1;
}

/* Distance from (x,y) to the polyline. */
static float off_path(float x, float y, const float (*p)[2], u32 n)
{
    float best = 1e30f;
    for (u32 i = 0; i+1 < n; i++) {
        float dx = p[i+1][0]-p[i][0], dy = p[i+1][1]-p[i][1], t = ((x-p[i][0])*dx+(y-p[i][1])*dy)/(dx*dx+dy*dy);
        if (t < 0) t = 0;
        if (t > 1) t = 1;
        float ex = p[i][0]+dx*t-x, ey = p[i][1]+dy*t-y, d = gm_length(ex,ey);
        if (d < best) best = d;
    }
    return best;
}

static u32 batch_vt[3], batch[1] = {0}, quads_submitted, submitted_colours[64], colour_count;
static gd_mesh_vertex submitted[4096];
static u32 submitted_vertices;
static struct { u32 vertices[64*4*10]; u32 indices[64*6]; } buffers;
static void THISCALL mock_allocate(void *b, gd_mesh_allocation *out, u32 v, u32 n, u32 a, u32 c)
{
    (void)b; (void)a; (void)c;
    CHECK(v && v <= 256 && n && n <= 64*6 && !(n%6));
    out->vertices = (u32)buffers.vertices; out->indices = (u32)buffers.indices;
    out->short_indices = 0; out->base_vertex = 0; out->handle = v | n/6 << 16;
}
static void THISCALL mock_commit(void *b, u32 handle)
{
    (void)b;
    const gd_mesh_vertex *v = (const gd_mesh_vertex *)buffers.vertices;
    for (u32 i = 0; i < (handle & 0xFFFF) && submitted_vertices < 4096; i++) {
        submitted[submitted_vertices++] = v[i];
        u32 k = 0;
        while (k < colour_count && submitted_colours[k] != v[i].colour) k++;
        if (k == colour_count && colour_count < 64) submitted_colours[colour_count++] = v[i].colour;
    }
    quads_submitted += handle >> 16;
}
static void render(void)
{
    quads_submitted = submitted_vertices = colour_count = 0;
    gm_draw(batch);
}
static int submitted_colour(u32 colour)
{
    for (u32 i = 0; i < colour_count; i++) if (submitted_colours[i] == colour) return 1;
    return 0;
}
static u32 point_alpha(const world_overlay_point *p) { return (p->state >> 8) & 0xFF; }
static u32 gaps(const gm_frame *f, const gm_strip *s)
{
    u32 n = 0;
    for (u32 i = 0; i+1 < s->pairs; i++) n += (f->p[s->start+i*2].state & GM_POINT_GAP) != 0;
    return n;
}
/* Centre of a ring strip. */
static float ring_radius(const gm_frame *f, const gm_strip *s, float x, float y)
{ return gm_length(centre(f,s,0,0)-x,centre(f,s,0,1)-y); }

/* A camera `metres` away from the origin, looking at it 40 degrees down, on a 1920x1080 screen. */
static void look_from(float metres)
{
    const float s = .6428f, c = .7660f, up[3] = {0,-s,c}, on[3] = {0,-c,-s}, o[3] = {0,0,terrain(0,0)};
    float d = metres*g_gm_units, eye[3] = {0,c*d,o[2]+s*d}, m[16] = {0};
    for (u32 i = 0; i < 3; i++) { m[i*4] = i ? 0 : 1.5f*1080/1920; m[i*4+1] = up[i]*1.5f; m[i*4+2] = on[i]*.99f; m[i*4+3] = on[i]; }
    for (u32 j = 0; j < 4; j++) m[12+j] = -(eye[0]*m[j]+eye[1]*m[4+j]+eye[2]*m[8+j]);
    view_set_screen(1920,1080); view_set_camera(m,tick);
}
/* An ally's salvo at the origin: three captions under the ring, the name over it. Until all ground heights are known. */
static gm_frame ring_frame;
static const gm_frame *ring_marker(void)
{
    static ar_marker m; static ar_layout l;
    memset(&m,0,sizeof m); memset(&l,0,sizeof l);
    m.he = 12; m.aim[2] = terrain(0,0); memcpy(m.tag,"Ally",4); l.total = 24; l.remaining = 9; l.pieces = 1; l.track[0][1] = 360;
    for (u32 i = 0; i < 20; i++) {
        memset(&ring_frame.h,0,sizeof ring_frame.h); g_gm_queries = 0;
        view_lens_get(&g_gm_lens,tick);
        ar_emit(&ring_frame,&m,&l,120*g_gm_units,0);
    }
    return &ring_frame;
}
static float caption_px(const world_overlay_point *c, const char *s) { return view_screen_distance(c[0].position,c[2].position,tick)/gd_overlay_label_width(s)*14; }
/* The font size nearest to what the caption covers on screen, for artillery's captions and the LoS rings' alike. */
static void caption_font_test(void)
{
    const u8 *data;
    CHECK(gd_caption_font(0,&data)->px == 14 && data == pf_data);      /* no camera known */
    CHECK(gd_caption_font(.1f,&data)->px == PF_MIN_PX && gd_caption_font(1.5f,&data)->px == 21 && data == pf_data);
    CHECK(gd_caption_font(3,&data)->px > PF_MAX_PX && data == gf_data);
    CHECK(gd_caption_font(50,&data) == &gf_sizes[GF_SIZES-1]);
    /* a 14 px layout unit to the pixel, then the same caption from half as far */
    static const float from[] = {3000,1000};
    float px[2];
    for (u32 i = 0; i < 2; i++) {
        look_from(from[i]);
        world_overlay_point c[4];
        float width = gd_overlay_label_width("OPT GOOD");
        memset(c,0,sizeof c);
        for (u32 k = 0; k < 4; k++) { c[k].position[0] = (k >= 2 ? width : 0)*4*g_gm_units; c[k].position[1] = (k & 1 ? 26 : 0)*4*g_gm_units; c[k].state = 1; }
        px[i] = gd_caption_font(gd_caption_scale(c,width,tick),&data)->px;
    }
    CHECK(px[1] > px[0]);
}
static void captions_test(void)
{
    static const float from[] = {300,1000,3000,6000,10000};
    float band_before = 0;
    g_salvo_text_size = g_salvo_text_scaling = 100;
    for (u32 i = 0; i < sizeof from/sizeof from[0]; i++) {
        look_from(from[i]);
        const gm_frame *f = ring_marker();
        CHECK(f->h.texts == 4);
        for (u32 k = 0; k < f->h.texts; k++) {
            const gm_text *t = &f->text[k];
            float wide = caption_px(t->c,t->s), high = view_screen_distance(t->c[0].position,t->c[1].position,tick)/GD_OVERLAY_LABEL_HEIGHT*14;
            for (u32 e = 0; e < 4; e++) CHECK(t->c[e].state == 1);
            /* the name, over the ring, lies further away than the ring's middle */
            CHECK(wide > GM_TEXT_PX*.9f && high > GM_TEXT_PX*(k == 3 ? .7f : .85f) && (i < 2 || (wide < GM_TEXT_PX*1.35f && high < wide*1.3f)));
            if (k && k < 3) CHECK(t->c[0].position[1] >= f->text[k-1].c[1].position[1]-1);      /* none covers another */
        }
        CHECK(f->text[3].c[1].position[1] < -120*g_gm_units && f->text[0].c[0].position[1] > 120*g_gm_units);
        const gm_strip *band = &f->strip[0];
        const float *in = f->p[band->start].position, *out = f->p[band->start+1].position;
        float width = gm_length(out[0]-in[0],out[1]-in[1]);
        CHECK(width >= band_before && gm_length(in[0],in[1]) >= 120*g_gm_units && gm_length(in[0],in[1]) < 200*g_gm_units);
        band_before = width;
    }
    /* size and scaling: from 3 km, in pixels */
    static const u32 settings[][2] = {{100,0},{100,50},{100,100},{200,100},{50,100},{200,0}};
    float seen[6];
    for (u32 i = 0; i < 6; i++) {
        g_salvo_text_size = settings[i][0]; g_salvo_text_scaling = settings[i][1];
        look_from(3000);
        const gm_text *t = &ring_marker()->text[0];
        world_overlay_point c[4]; gm_caption_refit(t,c,tick);
        seen[i] = caption_px(c,t->s);
    }
    CHECK(seen[1] > seen[0]*1.2f && seen[2] > seen[1]*1.2f && seen[2] > 17);
    CHECK(world_close(seen[3],seen[2]*2,seen[2]*.35f) && world_close(seen[4],seen[2]/2,seen[2]*.15f) && world_close(seen[5],seen[0]*2,.3f));
    /* Zooming a little each frame, laid out anew only now and then: the text changes as little as the view does, and keeps to
     * its side of the ring, also when the ring has gone along with its target since. */
    g_salvo_text_size = 120;
    for (g_salvo_text_scaling = 50; g_salvo_text_scaling <= 100; g_salvo_text_scaling += 50) {
        float last = 0;
        u32 frame = 0;
        for (float metres = 400; metres < 9000; metres *= 1.004f, frame++) {
            look_from(metres);
            if (frame%6 == 0) ring_marker();
            for (u32 k = 0; k < 4; k += 3) {
                gm_text t = ring_frame.text[k];
                world_overlay_point c[4], gone[4];
                gm_caption_refit(&t,c,tick);
                CHECK(k ? c[1].position[1] < t.fit.edge : c[0].position[1] > t.fit.edge);
                if (!k) { float px = caption_px(c,t.s); if (last > 0) CHECK(px > last*.975f && px < last*1.025f); last = px; }
                for (u32 e = 0; e < 4; e++) t.c[e].position[0] += 50;
                t.fit.at[0] += 50; gm_caption_refit(&t,gone,tick);
                for (u32 e = 0; e < 4; e++) CHECK(world_close(gone[e].position[0]-c[e].position[0],50,1.5f) && world_close(gone[e].position[1],c[e].position[1],1.5f));
            }
        }
    }
    g_view_eye_set = 0; g_view_screen[0] = g_view_screen[1] = 0;
    /* The ring's states can be told apart as they come out on the ground, for any colour picked. */
    g_true_colours = 1;
    for (u32 i = 0; i < CO_CELLS+2; i++) {
        g_co[CO_SALVO_OWN] = i < CO_CELLS ? g_co_cells[i] : g_co_default[CO_SALVO_OWN];
        ar_shades s = ar_ring_shades(i != CO_CELLS);
        float base = co_light(s.base)*.8f, aim = co_light(s.aim), air = co_light(s.light);
        CHECK(aim > base*4 && air > aim*1.25f && air-aim > .15f);
    }
    g_true_colours = 0;
    CHECK(ar_ring_shades(1).aim == GP_ARGB(GP_PLAYER_SELF) && ar_ring_shades(0).base == GP_ARGB(GP_PLAYER_ALLY_DARK));
}

static int orders_test_main(void)
{
    setup();
    batch_vt[0] = (u32)mock_allocate; batch_vt[2] = (u32)mock_commit; batch[0] = (u32)batch_vt;

    /* Current move along its planned route, an arrowhead at its end, then the Shift attack as a straight line from
     * where the move ends to the target, ringed. */
    for (u32 i = 0; i < 8; i++) refresh();
    const gm_frame *f = published();
    CHECK(f->h.strips == 4);
    const gm_strip *route = &f->strip[0], *arrow = &f->strip[1], *attack = &f->strip[2], *ring = &f->strip[3];
    u32 move = OD_ALPHA_CURRENT << 24 | 0x80BBFF, hit = OD_ALPHA_QUEUED << 24 | 0xF00000;
    u32 hit_ring = (OD_ALPHA_QUEUED*180/160) << 24 | 0xF00000;     /* WARNO: line end 160, attack circle 180 */
    CHECK(route->colour == move && arrow->colour == move && !gaps(f,route));
    CHECK(attack->colour == hit && ring->colour == hit_ring && ring->pairs == OD_RING_SEGMENTS+1);
    /* The line fades in from WARNO's start alpha 50 (of 160) over OD_GRADIENT_M; the attack line has no arrowhead. */
    CHECK(point_alpha(&f->p[route->start]) == OD_ALPHA_CURRENT*50/160 && (f->p[route->start].state & GM_POINT_ALPHA));
    CHECK(point_alpha(&f->p[route->start+(route->pairs-1)*2]) == OD_ALPHA_CURRENT);
    for (u32 i = 1; i < route->pairs; i++) {
        u32 a0 = point_alpha(&f->p[route->start+(i-1)*2]), a1 = point_alpha(&f->p[route->start+i*2]);
        CHECK(a1 >= a0 && a1 == point_alpha(&f->p[route->start+i*2+1]));
    }
    CHECK(point_alpha(&f->p[attack->start]) == OD_ALPHA_QUEUED*50/160);
    CHECK(strip_known(f,route) && strip_known(f,arrow) && strip_known(f,attack) && strip_known(f,ring));
    /* The route starts at the unit, skips the waypoint already passed and keeps to the path. */
    const float path[3][2] = {{100,100},{300,150},{400,100}};
    CHECK(world_close(centre(f,route,0,0),100,.01f) && world_close(centre(f,route,0,1),100,.01f));
    int through = 0;
    for (u32 i = 0; i < route->pairs; i++) {
        float x = centre(f,route,i,0), y = centre(f,route,i,1);
        CHECK(off_path(x,y,path,3) < .01f);
        CHECK(world_close(centre(f,route,i,2),terrain(x,y),.6f));
        if (world_close(x,300,.01f) && world_close(y,150,.01f)) through = 1;
        if (i) {   /* samples no further apart than the spacing */
            float d = gm_length(x-centre(f,route,i-1,0),y-centre(f,route,i-1,1));
            CHECK(d <= OD_SAMPLE_M+.01f && d > .5f);
        }
    }
    CHECK(through);
    /* The ribbon stops at the arrow's base; the arrow's tip is the route's end, not the order's goal (420,110). */
    CHECK(arrow->pairs == 2);
    CHECK(world_close(f->p[arrow->start+2].position[0],400,.01f) && world_close(f->p[arrow->start+2].position[1],100,.01f));
    float bx = centre(f,route,route->pairs-1,0), by = centre(f,route,route->pairs-1,1);
    CHECK(world_close(gm_length(400-bx,100-by),OD_ARROW_LENGTH_M,.05f));
    CHECK(world_close(centre(f,attack,0,0),400,.01f) && world_close(centre(f,attack,0,1),100,.01f));
    CHECK(world_close(centre(f,attack,attack->pairs-1,0),700,.01f) && world_close(centre(f,attack,attack->pairs-1,1),300,.01f));
    CHECK(world_close(centre(f,ring,0,0),700+OD_RING_M,.01f) && world_close(centre(f,ring,0,1),300,.01f));
    /* A circle's stroke is half a line's width. */
    CHECK(world_close(gm_length(f->p[ring->start].position[0]-f->p[ring->start+1].position[0],
                              f->p[ring->start].position[1]-f->p[ring->start+1].position[1]),2*OD_RING_HALF_M,.01f));
    /* Ribbon width. */
    const world_overlay_point *l = &f->p[route->start+2], *r = &f->p[route->start+3];
    CHECK(world_close(gm_length(l->position[0]-r->position[0],l->position[1]-r->position[1]),2*OD_HALF_WIDTH_M,.01f));

    /* Unchanged geometry costs no new terrain queries: every height comes from the cache. */
    height_queries = 0;
    refresh();
    CHECK(!height_queries && published()->h.strips == 4);

    /* Render: queued legs first, current on top; quads at the sampled ground plus the overlay's lift. */
    render();
    u32 expected = 0;
    for (u32 i = 0; i < 4; i++) expected += f->strip[i].pairs-1;
    CHECK(quads_submitted == expected && submitted_colour(move) && submitted_colour(hit_ring));
    CHECK((submitted[0].colour & 0xFFFFFF) == 0xF00000);
    for (u32 i = 0; i < submitted_vertices; i++) {
        u32 rgb = submitted[i].colour & 0xFFFFFF;
        CHECK(rgb == 0xF00000 || rgb == 0x80BBFF);
    }
    /* Vertex alphas: the route's first vertices carry the start alpha. */
    int faint = 0;
    for (u32 i = 0; i < submitted_vertices; i++) faint |= submitted[i].colour == ((OD_ALPHA_CURRENT*50/160) << 24 | 0x80BBFF);
    CHECK(faint);
    for (u32 i = 0; i < submitted_vertices; i++)
        CHECK(submitted[i].u == 13000 && submitted[i].v == .5f &&
              world_close(submitted[i].position[2],terrain(submitted[i].position[0],submitted[i].position[1])+26,1));

    /* A target out of the local team's sight is not followed: no attack line, no ring. */
    visibility[1][0x28+3*16] = 0;
    refresh();
    CHECK(published()->h.strips == 2);
    visibility[1][0x28+3*16] = 1;
    refresh();
    CHECK(published()->h.strips == 4);
    /* A fire position in the fog is an object without a team: the player's own click, always drawn. */
    visibility[1][0x28+3*16] = 0;
    *(u32 *)link[1] = 0;
    refresh();
    CHECK(published()->h.strips == 4);
    *(u32 *)link[1] = UO_VT_LINK_TEAM; visibility[1][0x28+3*16] = 1;

    /* The route's last waypoint 5 m short of its end: the arrowhead still fits, its tip at the end. */
    memcpy(waypoints+3*0x34+4,(const float [2]){404,103},8);
    *(u32 *)(handler+0x260) = 4;
    refresh();
    f = published();
    CHECK(f->h.strips == 4 && f->strip[1].pairs == 2 && world_close(f->p[f->strip[1].start+2].position[0],404,.01f));
    *(u32 *)(handler+0x260) = 3;

    /* A leg longer than the samples reach at their spacing ends where it should (over water at the ground's height). */
    {
        static gm_frame big;
        static float far_path[2][2];
        far_path[0][0] = 100; far_path[0][1] = 100; far_path[1][0] = 40000; far_path[1][1] = 100;
        memset(&big,0,sizeof big);
        for (u32 i = 0; i < 12; i++) {
            far_path[1][0] = 40000; g_gm_queries = 0; big.h.strips = big.h.next = 0;
            od_emit_path(&big,far_path,2,1000,0xFFFFFFFF,&g_od_looks[UO_ATTACK],0,0);
        }
        CHECK(big.h.strips == 1 && big.strip[0].pairs <= GM_MAX_SAMPLES);
        CHECK(world_close(centre(&big,&big.strip[0],big.strip[0].pairs-1,0),40000,.1f));
        /* A circle at the shore: the half over water stays level with the ground beside it. */
        g_gm_queries = 0; big.h.strips = big.h.next = 0;
        od_emit_ring(&big,5000,100,0,OD_RING_M,0xFFFFFFFF);
        for (u32 i = 0; i < big.strip[0].pairs; i++) CHECK(world_close(centre(&big,&big.strip[0],i,2),terrain(5000,100),5));
        /* All water: the height it was given. */
        g_gm_queries = 0; big.h.strips = big.h.next = 0;
        od_emit_ring(&big,9000,100,777,OD_RING_M,0xFFFFFFFF);
        for (u32 i = 0; i < big.strip[0].pairs; i++) CHECK(centre(&big,&big.strip[0],i,2) == 777);
    }

    /* Many lines at once share the budget: each is whole from its first refresh, near the ground, and exact later. */
    {
        static gm_frame many;
        float line[2][2], worst = 0;
        for (u32 round = 0; round < 60; round++) {
            g_gm_queries = 0; many.h.strips = many.h.next = 0; worst = 0;
            for (u32 i = 0; i < 20; i++) {
                line[0][0] = 200; line[0][1] = 2000+i*150.0f; line[1][0] = 3200; line[1][1] = 2060+i*150.0f;
                od_emit_path(&many,line,2,1000,0xFFFFFFFF,&g_od_looks[UO_MOVE],1,0);
            }
            CHECK(many.h.strips == 40 && g_gm_queries <= GM_QUERIES);
            for (u32 i = 0; i < 40; i++) {
                const gm_strip *l = &many.strip[i];
                if (!strip_known(&many,l)) { CHECK(round < 2); continue; }
                for (u32 k = 0; k < l->pairs; k++) {
                    float off = centre(&many,l,k,2)-terrain(centre(&many,l,k,0),centre(&many,l,k,1));
                    if (off < 0) off = -off;
                    if (off > worst) worst = off;
                }
            }
            if (round >= 2) CHECK(worst < 5);
        }
        CHECK(worst < .5f);
        /* A line much shorter than the ramp still reaches its full colour. */
        g_gm_queries = 0; many.h.strips = many.h.next = 0;
        line[0][0] = 200; line[0][1] = 2000; line[1][0] = 280; line[1][1] = 2000;
        od_emit_path(&many,line,2,1000,0xC0FFFFFF,&g_od_looks[UO_MOVE],1,0);
        CHECK(point_alpha(&many.p[many.strip[0].start+(many.strip[0].pairs-1)*2]) == 0xC0);
    }

    /* From afar: 10 m to a pixel. The line is three pixels wide, its arrowhead and circle grow with it, the circle still
     * where the line stops; near the camera nothing changes. */
    {
        static gm_frame away;
        float line[2][2] = {{200,2000},{3200,2000}};
        const float widths[] = {.5f,2,10,1000};
        for (u32 z = 0; z < 4; z++) {
            float pixel = widths[z];
            memset(&g_gm_lens,0,sizeof g_gm_lens); g_gm_lens.ok = 1; g_gm_lens.k = 1; g_gm_lens.w[3] = pixel;
            float zoom = od_zoom(3200,2000,1000), half = pixel*OD_MIN_HALF_PX;
            if (half < OD_HALF_WIDTH_M) half = OD_HALF_WIDTH_M;
            if (half > OD_HALF_WIDTH_M*GM_MAX_ZOOM) half = OD_HALF_WIDTH_M*GM_MAX_ZOOM;
            CHECK(zoom*OD_HALF_WIDTH_M >= half-.01f && (z || zoom == 1) && zoom <= GM_MAX_ZOOM);
            for (int kind = 0; kind < 3; kind++) {     /* arrow, reverse, circle */
                g_gm_queries = 0; away.h.strips = away.h.next = 0;
                line[0][0] = 200; line[0][1] = line[1][1] = 2000; line[1][0] = 3200;
                od_emit_path(&away,line,2,1000,0xFFFFFFFF,&g_od_looks[UO_MOVE],kind == 2 ? 0 : kind+1,kind == 2 ? OD_RING_M : 0);
                const gm_strip *l = &away.strip[0];
                const world_overlay_point *p = &away.p[l->start+l->pairs];
                p = &away.p[l->start+(l->pairs/2)*2];
                CHECK(world_close(gm_length(p[0].position[0]-p[1].position[0],p[0].position[1]-p[1].position[1]),2*half,.05f));
                float stop = centre(&away,l,l->pairs-1,0);
                CHECK(world_close(3200-stop,(kind == 0 ? OD_ARROW_LENGTH_M : kind == 1 ? OD_ARROW_LENGTH_M*OD_REVERSE_HEADS : OD_RING_M)*zoom,.1f));
                if (kind == 0) {
                    const world_overlay_point *a = &away.p[away.strip[1].start];
                    CHECK(world_close(gm_length(a[0].position[0]-a[1].position[0],a[0].position[1]-a[1].position[1]),2*OD_ARROW_HALF_M*zoom,.05f));
                    CHECK(world_close(a[2].position[0],3200,.01f));
                }
                if (kind == 2) {
                    od_emit_ring(&away,3200,2000,1000,OD_RING_M,0xFFFFFFFF);
                    CHECK(world_close(ring_radius(&away,&away.strip[1],3200,2000),OD_RING_M*zoom,.1f));
                }
            }
            /* A leg shorter than the grown arrowhead keeps an arrowhead that fits. */
            g_gm_queries = 0; away.h.strips = away.h.next = 0;
            line[0][0] = 200; line[1][0] = 260;
            od_emit_path(&away,line,2,1000,0xFFFFFFFF,&g_od_looks[UO_MOVE],1,0);
            CHECK(away.h.strips == 2 && centre(&away,&away.strip[0],0,0) == 200);
        }
        /* An unload's circle grows a third less, a queued one's line still stopping at it; others as before. */
        for (u32 z = 0; z < 4; z++) {
            g_gm_lens.w[3] = widths[z];
            float zoom = od_zoom(3200,2000,1000), share = od_circle_share(UO_UNLOAD,3200,2000,1000), want = OD_RING_M*(1+(zoom-1)*.67f);
            CHECK(od_circle_share(UO_EVACUATE,3200,2000,1000) == 1 && (zoom > 1 || share == 1));
            g_gm_queries = 0; away.h.strips = away.h.next = 0;
            line[0][0] = 200; line[0][1] = line[1][1] = 2000; line[1][0] = 3200;
            od_emit_path(&away,line,2,1000,0xFFFFFFFF,&g_od_looks[UO_MOVE],0,OD_RING_M*share);
            od_emit_ring(&away,3200,2000,1000,OD_RING_M*share,0xFFFFFFFF);
            CHECK(world_close(ring_radius(&away,&away.strip[1],3200,2000),want,.1f));
            CHECK(world_close(3200-centre(&away,&away.strip[0],away.strip[0].pairs-1,0),want,.1f));
        }
        g_gm_lens.w[3] = -5; CHECK(od_zoom(3200,2000,1000) == 1);     /* behind the camera */
        g_gm_lens.ok = 0; CHECK(od_zoom(3200,2000,1000) == 1);
    }

    /* A route of more points than a line can have: still along the road to its end, not straight from somewhere. */
    {
        static u8 winding[3000*0x34];
        static float way[3000][2];
        for (u32 i = 0; i < 3000; i++) {      /* a road of 8 m steps and wide bends, across the whole test map */
            float t = (float)i*8/900, bend = t-(float)(int)t;
            way[i][0] = 150+(float)i*1.5f; way[i][1] = 400+((int)t & 1 ? 1-bend : bend)*880;
            memcpy(winding+i*0x34+4,way[i],8);
        }
        float keep_goal[2]; memcpy(keep_goal,move_params+4,8);
        for (u32 n = 100; n <= 3000; n += 725) {
            memcpy(move_params+4,way[n-1],8);
            *(u32 *)(handler+0x25C) = (u32)winding; *(u32 *)(handler+0x260) = n; *(int *)(handler+0x264) = 0;
            static float path[OD_MAX_PATH][2];
            u32 k = od_route(OWN,(const float [2]){100,100},way[n-1],path);
            CHECK(k > 2 && k < OD_MAX_PATH && path[0][0] == 100 && path[k-1][0] == way[n-1][0] && path[k-1][1] == way[n-1][1]);
            for (u32 i = 0; i < n; i++) CHECK(off_path(way[i][0],way[i][1],(const float (*)[2])path,k) < 17);
            for (u32 r = 0; r < 12; r++) refresh();
            const gm_frame *g = published();
            for (u32 i = 0; i < g->strip[0].pairs; i++)
                CHECK(off_path(centre(g,&g->strip[0],i,0),centre(g,&g->strip[0],i,1),(const float (*)[2])path,k) < 1);
        }
        memcpy(move_params+4,keep_goal,8);
        *(u32 *)(handler+0x25C) = (u32)waypoints; *(u32 *)(handler+0x260) = 3; *(int *)(handler+0x264) = 1;
        for (u32 r = 0; r < 3; r++) refresh();
    }

    /* A route that ends far from the order's goal is another order's: a straight line to the goal instead. */
    *(u32 *)(handler+0x260) = 2;
    float *far = (float *)(waypoints+1*0x34+4);
    far[0] = 100+OD_ROUTE_SLACK_M*2; far[1] = 100;
    refresh();
    f = published();
    CHECK(f->h.strips == 4);
    CHECK(world_close(f->p[f->strip[1].start+2].position[0],420,.01f) && world_close(f->p[f->strip[1].start+2].position[1],110,.01f));
    for (u32 i = 0; i < f->strip[0].pairs; i++) CHECK(world_close(centre(f,&f->strip[0],i,1),100+(centre(f,&f->strip[0],i,0)-100)/32,.05f));
    far[0] = 300; far[1] = 150;
    *(u32 *)(handler+0x260) = 3;

    /* Hunt (MoveAndAttack) is orange and hatched: OD_DASH_M drawn, OD_GAP_M left out, counted back from the end, so
     * the quad at the arrow is drawn. */
    *(u32 *)(state[0]+0x10) = tokens[0x4C/4];
    refresh();
    f = published();
    const gm_strip *hunt = &f->strip[0];
    CHECK(hunt->colour == (OD_ALPHA_CURRENT << 24 | 0xFF9933) && !gaps(f,&f->strip[1]));
    u32 hunt_gaps = gaps(f,hunt);
    CHECK(hunt_gaps > 1 && hunt_gaps < hunt->pairs/2 && !(f->p[hunt->start+(hunt->pairs-2)*2].state & GM_POINT_GAP));
    render();
    expected = hunt->pairs-1-hunt_gaps;
    for (u32 i = 1; i < f->h.strips; i++) expected += f->strip[i].pairs-1;
    CHECK(quads_submitted == expected);

    /* Fast move is the palette's steel blue, a plain move cyan: the executing group's options byte +1 is 0 for a fast
     * move (the game's FXFeedbackFastMove choice); the road policy does not tell them apart. */
    u32 quick = OD_ALPHA_CURRENT << 24 | 0x0077FF;
    *(u32 *)(state[0]+0x10) = tokens[0x18/4];
    group0[UO_GROUP_OPTIONS+1] = 0;
    for (int road = 0; road < 3; road++) {
        *(int *)(move_params+0x14) = road;
        refresh();
        CHECK(published()->strip[0].colour == quick);
    }
    group0[UO_GROUP_OPTIONS+1] = 1;
    *(int *)(move_params+0x14) = 2;
    refresh();
    CHECK(published()->strip[0].colour == move);
    /* Without the group (queue[0] not found) nothing says fast: a plain move. */
    group0[UO_GROUP_OPTIONS+1] = 0;
    *(u32 *)group0 = 0;
    refresh();
    CHECK(published()->strip[0].colour == move);
    *(u32 *)group0 = UO_VT_GROUP;

    /* A stack member runs FollowFormation to its own slot: it takes the look of its stack's order, the executing group
     * (2026-12-13 test), along its own route. */
    *(u32 *)(state[0]+0x10) = tokens[0x2C/4];
    refresh();
    f = published();
    CHECK(f->strip[0].colour == quick && f->h.strips == 4 && world_close(f->p[f->strip[1].start+2].position[0],400,.01f));
    group0[UO_GROUP_OPTIONS+1] = 1;
    refresh();
    CHECK(published()->strip[0].colour == move);
    *(u32 *)(group0+0x88) = tokens[0x58/4];
    refresh();
    f = published();
    CHECK(f->strip[0].colour == (OD_ALPHA_CURRENT << 24 | 0xCCE4FF));
    CHECK(world_close(centre(f,&f->strip[2],0,0),400,.01f) && world_close(centre(f,&f->strip[2],0,1),100,.01f));   /* reversed */
    *(u32 *)(group0+0x88) = tokens[0x4C/4];
    refresh();
    CHECK(published()->strip[0].colour == (OD_ALPHA_CURRENT << 24 | 0xFF9933) && gaps(published(),&published()->strip[0]));
    /* Not a movement: the follower keeps the plain move look rather than an attack's to its slot. */
    *(u32 *)(group0+0x88) = tokens[0x24/4];
    refresh();
    CHECK(published()->strip[0].colour == move);
    /* A follower with no queue at all is a plain move too. */
    *(u32 *)(groupable+0x20) = 0;
    refresh();
    CHECK(published()->strip[0].colour == move && published()->h.strips == 2);
    *(u32 *)(groupable+0x20) = 2;
    *(u32 *)(group0+0x88) = tokens[0x18/4];
    *(u32 *)(state[0]+0x10) = tokens[0x18/4];

    /* Supply orders: the move's look in the game's supply yellow (the LoS supply ring's), arrowhead included. */
    *(u32 *)(state[0]+0x10) = tokens[0x5C/4];
    refresh();
    f = published();
    CHECK(f->h.strips == 4 && f->strip[0].colour == (OD_ALPHA_CURRENT << 24 | 0xCDD700) && f->strip[1].pairs == 2);
    *(u32 *)(state[0]+0x10) = tokens[0x64/4];
    refresh();
    CHECK(published()->strip[0].colour == (OD_ALPHA_CURRENT << 24 | 0xCDD700));

    /* Reverse: dark violet, two wide heads turned back: the far one wide at the route's end, each one's point a head's
     * length nearer the unit, the near one's on the ribbon's end. */
    *(u32 *)(state[0]+0x10) = tokens[0x58/4];
    refresh();
    f = published();
    CHECK(f->h.strips == 5 && f->strip[0].colour == (OD_ALPHA_CURRENT << 24 | 0xCCE4FF));
    for (u32 k = 0; k < 2; k++) {
        const gm_strip *h = &f->strip[2-k];
        float wx = centre(f,h,0,0), wy = centre(f,h,0,1), px = centre(f,h,1,0), py = centre(f,h,1,1);
        CHECK(h->pairs == 2 && h->colour == f->strip[0].colour && strip_known(f,h));
        CHECK(world_close(gm_length(wx-400,wy-100),OD_ARROW_LENGTH_M*(float)k,.05f));
        CHECK(world_close(gm_length(px-400,py-100),OD_ARROW_LENGTH_M*(float)(k+1),.05f));
        CHECK(world_close(gm_length(f->p[h->start].position[0]-wx,f->p[h->start].position[1]-wy),OD_REVERSE_HALF_M,.01f));
    }
    CHECK(world_close(centre(f,&f->strip[1],1,0),centre(f,&f->strip[0],f->strip[0].pairs-1,0),.05f));
    /* A last leg with room for one head only (30 m) keeps that one. */
    float *before = (float *)(waypoints+(*(u32 *)(handler+0x260)-2)*0x34+4), kept[2] = {before[0],before[1]};
    before[0] = 370; before[1] = 100;
    refresh();
    f = published();
    CHECK(f->h.strips == 4 && f->strip[1].pairs == 2 && world_close(centre(f,&f->strip[1],0,0),400,.01f) &&
          world_close(centre(f,&f->strip[1],1,0),400-OD_ARROW_LENGTH_M,.05f));
    before[0] = kept[0]; before[1] = kept[1];

    /* Unload (no destination): a green circle where the unit stands, no line; the queued attack still starts there. */
    *(u32 *)(state[0]+0x10) = tokens[0x3C/4];
    *(u32 *)(state[0]+0x18) = 0;
    refresh();
    f = published();
    CHECK(f->h.strips == 3 && f->strip[0].pairs == OD_RING_SEGMENTS+1);
    CHECK(f->strip[0].colour == (OD_ALPHA_CURRENT << 24 | 0x96D14F) && world_close(ring_radius(f,&f->strip[0],100,100),OD_RING_M,.01f));
    CHECK(world_close(centre(f,&f->strip[0],0,0),100+OD_RING_M,.01f) && world_close(centre(f,&f->strip[1],0,0),100,.01f));

    /* Load: a pale green line without an arrowhead, circled at both ends (WARNO MustDrawCircleStart, alpha 225). */
    *(u32 *)(state[0]+0x10) = tokens[0x74/4];
    *(u32 *)(state[0]+0x18) = (u32)load_params;
    *(u32 *)load_params = UO_VT_LOAD; *(u32 *)(load_params+0x10) = 0xFFFFFFFFu;
    float *load_at = (float *)(load_params+4); load_at[0] = 400; load_at[1] = 100; load_at[2] = 0;
    refresh();
    f = published();
    CHECK(f->h.strips == 5);
    u32 pale = (OD_ALPHA_CURRENT*225/160 > 255 ? 255 : OD_ALPHA_CURRENT*225/160) << 24 | 0xCCFF99;
    CHECK(f->strip[0].colour == (OD_ALPHA_CURRENT << 24 | 0xCCFF99) && f->strip[1].colour == pale && f->strip[2].colour == pale);
    CHECK(world_close(centre(f,&f->strip[1],0,0),100+OD_RING_M,.01f) && world_close(centre(f,&f->strip[1],0,1),100,.01f));
    CHECK(world_close(centre(f,&f->strip[2],0,0),400+OD_RING_M,.01f) && world_close(centre(f,&f->strip[2],0,1),100,.01f));

    /* Land: no line, a larger circle (WARNO radius 3000 against 2000). */
    *(u32 *)(state[0]+0x10) = tokens[0x40/4];
    *(u32 *)(state[0]+0x18) = (u32)dest_params;
    *(u32 *)dest_params = UO_VT_DESTINATION;
    float *land_at = (float *)(dest_params+4); land_at[0] = 400; land_at[1] = 100; land_at[2] = 0;
    refresh();
    f = published();
    /* in place, whatever destination it carries: no line, the circle around the helicopter */
    CHECK(f->h.strips == 3 && f->strip[0].pairs == OD_RING_SEGMENTS+1);
    CHECK(world_close(ring_radius(f,&f->strip[0],100,100),OD_RING_M*1.5f,.01f));
    CHECK(world_close(centre(f,&f->strip[1],0,0),100,.01f));       /* the next order starts there */
    /* a second one queued behind it adds nothing */
    *(u32 *)(group1+0x88) = tokens[0x40/4]; *(u32 *)(group1+0x90) = 0;
    { float place[3] = {-90000,90000,0}; memcpy(group1+0xBC,place,12); }
    refresh(); CHECK(published()->h.strips == 1);
    /* queued behind a move: the move's line ends in the circle; the click point it carries is not gone to */
    *(u32 *)(state[0]+0x10) = tokens[0x18/4]; *(u32 *)(state[0]+0x18) = (u32)move_params;
    refresh(); f = published();
    CHECK(f->h.strips == 2 && f->strip[1].pairs == OD_RING_SEGMENTS+1 && world_close(ring_radius(f,&f->strip[1],400,100),OD_RING_M*1.5f,.01f));
    memset(group1+0xBC,0,12); *(u32 *)(group1+0x88) = tokens[0x24/4]; *(u32 *)(group1+0x90) = (u32)attack_params;

    /* Evacuate without a destination shows nothing. */
    *(u32 *)(state[0]+0x10) = tokens[0x84/4];
    *(u32 *)(state[0]+0x18) = 0;
    refresh();
    CHECK(published()->h.strips == 2);
    *(u32 *)(state[0]+0x18) = (u32)move_params;

    /* A queued unload (in place) after the move: the move's line ends in a green circle instead of its arrowhead, at
     * the queued order's alpha, and the ribbon stops at the circle. */
    *(u32 *)(state[0]+0x10) = tokens[0x18/4];
    *(u32 *)(group1+0x88) = tokens[0x3C/4];
    *(u32 *)(group1+0x90) = 0;
    refresh();
    f = published();
    CHECK(f->h.strips == 2 && f->strip[1].pairs == OD_RING_SEGMENTS+1 && f->strip[0].colour == move);
    CHECK(f->strip[1].colour == (OD_ALPHA_QUEUED << 24 | 0x96D14F) && world_close(ring_radius(f,&f->strip[1],400,100),OD_RING_M,.01f));
    CHECK(world_close(gm_length(centre(f,&f->strip[0],f->strip[0].pairs-1,0)-400,centre(f,&f->strip[0],f->strip[0].pairs-1,1)-100),
                    OD_RING_M,.05f));
    /* The game's own queued unload: its group holds the None token and only the order id (+8C) names the unload. */
    *(u32 *)(group1+0x88) = tokens[0x10/4];
    *(u32 *)(group1+0x8C) = 0x0E;
    refresh();
    f = published();
    CHECK(f->h.strips == 2 && f->strip[1].colour == (OD_ALPHA_QUEUED << 24 | 0x96D14F));
    CHECK(world_close(ring_radius(f,&f->strip[1],400,100),OD_RING_M,.01f));
    /* A destination off the map is none (user, 2027-01-01: a queued unload's arrow ran off the map): an unload is in place,
     * queued or not; one on the map is still gone to, and without the map's box every place is. */
    {
        static u8 box[0x20];
        static u8 off_params[0x18];
        float edges[4] = {-1000,-1000,1000,1000}, *off = (float *)(off_params+4);
        memcpy(box+0x10,edges,16);
        *(u32 *)off_params = UO_VT_MOVE; *(int *)(off_params+0x14) = 1;
        off[0] = -90000; off[1] = 90000; off[2] = 0;
        *(u32 *)(world+0x30) = (u32)box;
        g_od_map.known = 0;
        *(u32 *)(group1+0x90) = (u32)off_params;
        refresh();
        f = published();
        CHECK(g_od_map.known && f->h.strips == 2 && world_close(ring_radius(f,&f->strip[1],400,100),OD_RING_M,.01f));
        /* the stack's unload, its unit told to move (FollowFormation) to such a place */
        u32 was = *(u32 *)(state[0]+0x10), group0_token = *(u32 *)(group0+0x88), group0_id = *(u32 *)(group0+0x8C);
        *(u32 *)(state[0]+0x10) = tokens[0x2C/4]; *(u32 *)(state[0]+0x18) = (u32)off_params;
        *(u32 *)(group0+0x88) = tokens[0x10/4]; *(u32 *)(group0+0x8C) = 0x0E;
        *(u32 *)(group1+0x8C) = 0x18;       /* nothing drawn behind it */
        refresh();
        f = published();
        CHECK(f->h.strips == 1 && world_close(ring_radius(f,&f->strip[0],100,100),OD_RING_M,.01f));
        off[0] = 400; off[1] = 100;
        refresh();
        f = published();
        CHECK(f->h.strips == 2 && world_close(ring_radius(f,&f->strip[1],400,100),OD_RING_M,.01f));
        /* a plain move to nowhere draws nothing */
        *(u32 *)(group0+0x88) = group0_token; *(u32 *)(group0+0x8C) = group0_id;
        *(u32 *)(state[0]+0x10) = tokens[0x18/4];
        off[0] = -90000; off[1] = 90000;
        refresh();
        CHECK(!published()->h.strips);
        *(u32 *)(world+0x30) = 0; g_od_map.known = 0;
        refresh();
        CHECK(published()->h.strips == 2);
        *(u32 *)(state[0]+0x10) = was; *(u32 *)(state[0]+0x18) = (u32)move_params;
        *(u32 *)(group1+0x90) = 0; *(u32 *)(group1+0x8C) = 0x0E;
    }
    /* Another order without a token (StandBy, 0x18) stays undrawn: the move keeps its arrowhead. */
    *(u32 *)(group1+0x8C) = 0x18;
    refresh();
    f = published();
    CHECK(f->h.strips == 2 && f->strip[1].pairs == 2);
    *(u32 *)(group1+0x8C) = 0;
    /* A queued evacuate does the same in gold, at WARNO's larger radius (4000 against 2000). */
    *(u32 *)(group1+0x88) = tokens[0x84/4];
    refresh();
    f = published();
    CHECK(f->h.strips == 2 && f->strip[1].colour == (OD_ALPHA_QUEUED << 24 | 0xFFCC00));
    CHECK(world_close(ring_radius(f,&f->strip[1],400,100),OD_RING_M*2,.01f));
    /* After a line without an arrowhead (an attack), an evacuate shows nothing, and an unload keeps its own circle where
     * the unit will stand. */
    *(u32 *)(state[0]+0x10) = tokens[0x24/4];
    *(u32 *)(state[0]+0x18) = (u32)attack_params;
    refresh();
    CHECK(published()->h.strips == 2);
    *(u32 *)(group1+0x88) = tokens[0x3C/4];
    refresh();
    f = published();
    CHECK(f->h.strips == 3 && world_close(ring_radius(f,&f->strip[2],100,100),OD_RING_M,.01f));
    *(u32 *)(state[0]+0x10) = tokens[0x18/4];
    *(u32 *)(state[0]+0x18) = (u32)move_params;
    *(u32 *)(group1+0x88) = tokens[0x24/4];
    *(u32 *)(group1+0x90) = (u32)attack_params;
    /* Stop/StandBy draw nothing; the queued attack then starts from the unit. */
    *(u32 *)(state[0]+0x10) = tokens[0x20/4];
    refresh();
    f = published();
    CHECK(f->h.strips == 2 && world_close(centre(f,&f->strip[0],0,0),100,.01f));
    *(u32 *)(state[0]+0x10) = tokens[0x18/4];

    /* A queued Move has no parameters until it starts (the game's own groups, 2026-12-12 test): it goes from the
     * current move's end (400,100) to its group's click point at +BC. */
    *(u32 *)(group1+0x88) = tokens[0x18/4];
    *(u32 *)(group1+0x90) = 0;
    { float place[3] = {600,300,0}; memcpy(group1+0xBC,place,12); }
    refresh();
    f = published();
    CHECK(f->h.strips == 4 && f->strip[2].colour == (OD_ALPHA_QUEUED << 24 | 0x80BBFF));   /* current line, arrow; queued line, arrow */
    /* A queued fast move: its group's options byte +1 is 0 already while it waits. */
    group1[UO_GROUP_OPTIONS+1] = 0;
    refresh();
    CHECK(published()->strip[2].colour == (OD_ALPHA_QUEUED << 24 | 0x0077FF));
    group1[UO_GROUP_OPTIONS+1] = 1;
    refresh();
    {
        float nearest = 1e9f, start = 1e9f;
        for (u32 s = 2; s < f->h.strips; s++)
            for (u32 i = 0; i < f->strip[s].pairs; i++) {
                float d = gm_length(centre(f,&f->strip[s],i,0)-600,centre(f,&f->strip[s],i,1)-300);
                float e = gm_length(centre(f,&f->strip[s],i,0)-400,centre(f,&f->strip[s],i,1)-100);
                if (d < nearest) nearest = d;
                if (e < start) start = e;
            }
        CHECK(nearest < 1.0f && start < 1.0f);
    }
    /* The unit's own slot in the group wins over the click point: a right-click drag puts them apart. */
    {
        static u8 slots[2][0x1C];
        float other[3] = {900,900,0}, own[3] = {600,-200,0}, nearest = 1e9f, click = 1e9f;
        *(u32 *)slots[0] = 0x1FFFFu; memcpy(slots[0]+4,other,12);
        *(u32 *)slots[1] = OWN; memcpy(slots[1]+4,own,12);
        *(u32 *)(group1+0x70) = (u32)slots; *(u32 *)(group1+0x74) = 2;
        refresh();
        f = published();
        for (u32 s = 2; s < f->h.strips; s++)
            for (u32 i = 0; i < f->strip[s].pairs; i++) {
                float d = gm_length(centre(f,&f->strip[s],i,0)-600,centre(f,&f->strip[s],i,1)+200);
                float e = gm_length(centre(f,&f->strip[s],i,0)-600,centre(f,&f->strip[s],i,1)-300);
                if (d < nearest) nearest = d;
                if (e < click) click = e;
            }
        CHECK(f->h.strips == 4 && nearest < 1.0f && click > 100.0f);
        /* No slot for this unit: back to the click point. */
        *(u32 *)(group1+0x74) = 1;
        refresh();
        f = published();
        nearest = 1e9f;
        for (u32 s = 2; s < f->h.strips; s++)
            for (u32 i = 0; i < f->strip[s].pairs; i++) {
                float d = gm_length(centre(f,&f->strip[s],i,0)-600,centre(f,&f->strip[s],i,1)-300);
                if (d < nearest) nearest = d;
            }
        CHECK(nearest < 1.0f);
        *(u32 *)(group1+0x70) = 0; *(u32 *)(group1+0x74) = 0;
    }
    /* Unset (+inf, as the group constructor leaves +C8) draws nothing for it. */
    { u32 inf = 0x7F800000u; memcpy(group1+0xBC,&inf,4); memcpy(group1+0xC0,&inf,4); }
    refresh();
    CHECK(published()->h.strips == 2);
    *(u32 *)(group1+0x88) = tokens[0x24/4];
    *(u32 *)(group1+0x90) = (u32)attack_params;

    /* An enemy in the selection shows nothing (orders are lockstep state every client has). */
    set_selection(1,(u32)units[1],0);
    g_od_tracked = 0;
    refresh();
    CHECK(!published()->h.strips && !g_od_tracked);

    /* Deselected: full strength for OD_HOLD_MS, a linear fade over OD_FADE_MS, then gone. */
    set_selection(1,(u32)units[0],0);
    refresh();
    u32 left = tick;
    set_selection(0,0,0);
    tick = left+OD_HOLD_MS-GM_PERIOD_MS; refresh();
    CHECK(published()->strip[0].colour == move);
    tick = left+OD_HOLD_MS+OD_FADE_MS/2-GM_PERIOD_MS; refresh();
    CHECK(published()->strip[0].colour >> 24 == (OD_ALPHA_CURRENT*128/255));
    tick = left+OD_HOLD_MS+OD_FADE_MS-GM_PERIOD_MS; refresh();
    CHECK(!published()->h.strips && !g_od_tracked);

    /* always=1: the own unit's orders without any selection, at full strength for as long as it is on; the enemy's
     * never. Switched off, they fade as after a deselection. */
    g_orders_always = 1;
    tick += OD_SCAN_MS;
    for (u32 i = 0; i < 200; i++) {
        refresh();
        CHECK(published()->h.strips == 4 && published()->strip[0].colour == move);
        CHECK(g_od_tracked == 1 && g_od_track[0].id == OWN && !g_od_track[0].picked && !g_gm_spare);
    }
    set_selection(1,(u32)units[0],0);   /* selected as well: once, and as a selected one */
    refresh();
    CHECK(g_od_tracked == 1 && g_od_track[0].picked && published()->h.strips == 4);
    set_selection(0,0,0);
    *(u32 *)(company[0]+0x10) = 0xFFFFFFFFu;   /* in no stack: not found by the scan, fades */
    tick += OD_HOLD_MS+OD_FADE_MS; refresh();
    CHECK(!published()->h.strips && !g_od_tracked);
    *(u32 *)(company[0]+0x10) = 30;
    tick += OD_SCAN_MS; refresh();
    CHECK(published()->h.strips == 4);
    g_orders_always = 0;
    left = g_od_track[0].seen;
    tick = left+OD_HOLD_MS+OD_FADE_MS/2-GM_PERIOD_MS; refresh();
    CHECK(published()->strip[0].colour >> 24 == (OD_ALPHA_CURRENT*128/255));
    tick = left+OD_HOLD_MS+OD_FADE_MS-GM_PERIOD_MS; refresh();
    CHECK(!published()->h.strips && !g_od_tracked);
    /* [orders] always_opacity: a deselected unit fades to it and no further, a selected one is at full strength. */
    g_orders_always = 1; g_orders_always_opacity = 40;
    set_selection(1,(u32)units[0],0); tick += OD_SCAN_MS; refresh();
    CHECK(published()->strip[0].colour >> 24 == OD_ALPHA_CURRENT);
    set_selection(0,0,0); left = tick;
    tick = left+OD_HOLD_MS/2; refresh();
    CHECK(published()->strip[0].colour >> 24 == OD_ALPHA_CURRENT);
    for (u32 i = 0; i < 200; i++) refresh();
    CHECK(published()->strip[0].colour >> 24 == OD_ALPHA_CURRENT*(255*40/100)/255);
    g_orders_always = 0; g_orders_always_opacity = 100;
    tick += OD_HOLD_MS+OD_FADE_MS; refresh();
    CHECK(!published()->h.strips && !g_od_tracked);

    /* Bought units on their way. */
    {
        render();   /* leave nothing of the lines above */
        put_ghost();
        for (u32 i = 0; i < 4; i++) refresh();
        const gm_frame *p = published();
        CHECK(p->h.strips == 2 && p->h.layer[0].strips == 2);
        CHECK(p->strip[0].colour == co_argb(OD_ALPHA_CURRENT,CO_BOUGHT_BLUE) && gaps(p,&p->strip[0]) > 3 && strip_known(p,&p->strip[0]));
        CHECK(world_close(centre(p,&p->strip[0],0,0),-300,.01f) && world_close(p->p[p->strip[1].start+2].position[0],200,.01f));
        g_player_side = 1; refresh();
        CHECK(p->strip[0].colour == co_argb(OD_ALPHA_CURRENT,CO_BOUGHT_RED));
        g_player_side = -1;
        /* Its units' own orders wait until they are there; another stack's do not. */
        *(u32 *)(company[0]+0x10) = STACK;
        CHECK(in_waiting(OWN) && in_waiting(STACK) && !in_waiting(ENEMY));
        *(u32 *)(company[0]+0x10) = STACK+1; CHECK(!in_waiting(OWN));
        /* Its route, asked once for the unit that will drive, as its own move would ask. */
        *(u32 *)(company[0]+0x10) = STACK; put_vehicle(0,OWN); in_forget();
        for (u32 i = 0; i < 6; i++) refresh();
        CHECK(in_asked == 1 && !in_opened && in_last.from.x == -300 && in_last.to.x == 200 && in_last.to.y == 50);
        CHECK(in_last.kind == 3 && in_last.roads == 2 && in_last.weight == .25f && in_last.radius == 90 && in_last.mask == 0x1234 &&
              in_last.amphibious == 1 && !in_last.direct && in_last.from.ground == 0xFF && in_last.from.road == 3 && in_last.from.node == 0xFFFF);
        {
            const float way[4][2] = {{-300,50},{-300,-200},{200,-200},{200,50}};
            const gm_strip *s = &p->strip[0];
            (void)way;
            CHECK(p->h.strips == 2 && world_close(centre(p,s,0,0),-300,.01f) && world_close(centre(p,s,0,1),50,.01f));
            int corner = 0;
            for (u32 i = 0; i < s->pairs; i++) corner |= world_close(centre(p,s,i,0),-300,.01f) && world_close(centre(p,s,i,1),-200,.01f);
            CHECK(corner);
        }
        /* Another destination, or another speed: asked again. An order at normal speed keeps off the roads. */
        ((float *)(production+0x48))[1] = 80; refresh(); refresh(); CHECK(in_asked == 2 && in_last.to.y == 80);
        purchase[0x94] = 1; refresh(); refresh(); CHECK(in_asked == 3 && in_last.roads == 1);
        /* A long answer is thinned out, its ends kept. */
        in_segment_count = 390; ((float *)(production+0x48))[1] = 90; refresh(); refresh();
        CHECK(in_asked == 4 && g_in_route[0].n <= IN_POINTS && g_in_route[0].n > 1);
        CHECK(g_in_route[0].p[g_in_route[0].n-1][1] == 90 && p->h.strips == 2);
        /* No answer, no vehicle: the straight line, and the finder is not pestered. */
        in_segment_count = 0; ((float *)(production+0x48))[1] = 50; for (u32 i = 0; i < 5; i++) refresh();
        CHECK(in_asked == 5 && p->h.strips == 2 && !in_opened);
        in_segment_count = 2; *(u32 *)(units[0]+0x28) = 0; in_forget(); for (u32 i = 0; i < 5; i++) refresh();
        CHECK(in_asked == 5 && p->h.strips == 2);
        put_vehicle(0,OWN);
        /* The transport drives, not the squad in it. */
        *(u32 *)(production+0x3C) = 77; *(u32 *)(production+0x40) = STACK; in_forget(); refresh(); refresh();
        CHECK(in_asked == 6 && in_waiting(OWN));
        *(u32 *)(production+0x3C) = STACK; *(u32 *)(production+0x40) = ~0u;
        purchase[0x94] = 0; *(u32 *)(company[0]+0x10) = STACK+1;
        /* Not another player's, not one without an entry, and gone when delivered, at once. */
        *(u32 *)(purchase+8) = (u32)other_player; refresh(); CHECK(!p->h.strips);
        *(u32 *)(purchase+8) = (u32)player; refresh(); CHECK(p->h.strips == 2);
        *(u32 *)(production+0xA4) = 0x7F800000; refresh(); CHECK(!p->h.strips);
        put_ghost(); refresh(); CHECK(p->h.strips == 2);
        *(u32 *)(ghost+0x3C) = 0; refresh(); CHECK(!p->h.strips);
        put_ghost(); g_orders_incoming = 0; refresh(); CHECK(!p->h.strips && !in_waiting(STACK)); g_orders_incoming = 1;
        *(u32 *)(ghost+0x3C) = 0;
        *(u32 *)(company[0]+0x10) = 30;
    }

    /* Units that are not selected leave room and terrain heights for the selected ones and the artillery. */
    {
        static gm_frame full;
        float z;
        full.h.next = GM_MAX_POINTS-GM_SPARE_POINTS; full.h.strips = 0;
        g_gm_spare = 1; CHECK(!gm_room(&full,1));
        g_gm_spare = 0; CHECK(gm_room(&full,GM_SPARE_POINTS/2) && !gm_room(&full,GM_SPARE_POINTS/2+1));
        g_gm_more_due = 1;
        CHECK(gm_room(&full,GM_SPARE_POINTS/4) && !gm_room(&full,GM_SPARE_POINTS/4+1));
        g_gm_more_due = 0;
        full.h.next = 0; full.h.strips = GM_MAX_STRIPS-GM_SPARE_STRIPS;
        g_gm_spare = 1; CHECK(!gm_room(&full,1));
        g_gm_spare = 0; CHECK(gm_room(&full,1));
        g_gm_queries = GM_QUERIES-GM_SPARE_QUERIES;
        g_gm_spare = 1; CHECK(gm_height(-3000,-3000,&z) == 0);
        g_gm_spare = 0; CHECK(gm_height(-3000,-3000,&z) == 1);
        g_gm_queries = 0;
    }
    /* The renderer drops a stale frame. */
    set_selection(1,(u32)units[0],0);
    refresh();
    render(); CHECK(quads_submitted);
    /* With a camera eye every vertex moves GM_PULL of the way toward it (same pixel, nearer depth); an eye older than
     * a second, or a singular matrix, draws without the pull. */
    {
        static gd_mesh_vertex plain[4096];
        u32 count = submitted_vertices;
        CHECK(count > 0);
        memcpy(plain,submitted,count*sizeof plain[0]);
        const float eye[3] = {-3000,8000,90000};
        /* clip = (p-eye)*A: A's columns 0, 1 and 3 independent, as a perspective camera's. */
        static const float a[3][4] = {{1,0,0,0},{0,.6f,.2f,.8f},{0,.8f,-.1f,-.6f}};
        float m[16] = {0};
        for (u32 r = 0; r < 3; r++) for (u32 j = 0; j < 4; j++) m[r*4+j] = a[r][j];
        for (u32 j = 0; j < 4; j++) m[12+j] = -(eye[0]*a[0][j]+eye[1]*a[1][j]+eye[2]*a[2][j]);
        float solved[3];
        CHECK(view_eye_from_matrix(m,solved));
        for (u32 k = 0; k < 3; k++) CHECK(world_close(solved[k],eye[k],.5f));
        view_set_camera(m,tick);
        tick += GD_CULL_FRESH_MS+1;     /* too old to measure pixels by: ribbons stay plain */
        render();
        CHECK(submitted_vertices == count);
        for (u32 i = 0; i < count; i++)
            for (u32 k = 0; k < 3; k++)
                CHECK(world_close(submitted[i].position[k],plain[i].position[k]+(eye[k]-plain[i].position[k])*2*GM_PULL,
                                .05f));     /* 90 km away: twice the share */
        CHECK(world_close(gm_pull((const float [3]){eye[0],eye[1],eye[2]-1000*g_gm_units}),GM_PULL,1e-6f));
        CHECK(world_close(gm_pull((const float [3]){eye[0],eye[1],eye[2]-2250*g_gm_units}),1.5f*GM_PULL,1e-5f));
        CHECK(!world_close(submitted[0].position[2],plain[0].position[2],1));
        float flat[16] = {0};
        flat[0] = flat[5] = flat[10] = flat[15] = 1;   /* orthographic: no eye */
        CHECK(!view_eye_from_matrix(flat,solved));
        tick += 1001;
        set_selection(1,(u32)units[0],0);
        refresh(); render();
        CHECK(submitted_vertices == count);
        for (u32 i = 0; i < count; i++)
            for (u32 k = 0; k < 3; k++) CHECK(world_close(submitted[i].position[k],plain[i].position[k],.05f));
        g_view_eye_set = 0;
    }
    tick += GM_EXPIRY_MS+1;
    render(); CHECK(!quads_submitted);

    /* Soft edges, a pixel wide, and what is drawn of a unit on the move: counter is the time in microseconds here. */
    {
        g_clock_frequency = 1000000;
        float *at = (float *)(spatial[0]+0x30), *enemy = (float *)(spatial[1]+0x30);
        const float keep[3] = {at[0],at[1],at[2]}, keep_enemy[3] = {enemy[0],enemy[1],enemy[2]};
        /* Straight down from 20000 up, 1 unit to a pixel. */
        float down[16] = {0};
        down[0] = 2*20000/1920.f; down[5] = 2*20000/1080.f; down[11] = -1; down[10] = -.5f; down[14] = 100; down[15] = 20000;
        g_view_screen[0] = 1920; g_view_screen[1] = 1080;
        set_selection(1,(u32)units[0],0);
        *(u32 *)(handler+0x260) = 0;                       /* straight, as helicopters go */
        for (u32 i = 0; i < 4; i++) { counter += 33000; refresh(); }
        view_set_camera(down,tick); render();
        CHECK(quads_submitted);
        u32 clear = 0;
        for (u32 i = 0; i < submitted_vertices; i++) clear += !(submitted[i].colour >> 24);
        CHECK(clear*2 >= submitted_vertices);              /* the outer two of each four, and the ends */
        /* across the line's start: clear, full, full, clear, one pixel from the first to the second */
        g_gm_pull = 0;
        {
            const gm_strip *line = &g_gm_render.strip[0];
            gd_ribbon_begin(batch,1); submitted_vertices = 0;
            CHECK(gm_draw_strip(&g_gm_render,line) && gd_soft_flush());
            float y[4], scale;
            for (u32 i = 0; i < 4; i++) y[i] = gm_length(submitted[i].position[0]-submitted[3].position[0],submitted[i].position[1]-submitted[3].position[1]);
            scale = y[0]-y[1];
            CHECK(!(submitted[0].colour >> 24) && submitted[1].colour >> 24 && submitted[2].colour == submitted[1].colour && !(submitted[3].colour >> 24));
            CHECK(scale > .7f && scale < 1.3f && world_close(y[2]-y[3],scale,.05f) && world_close(y[0],2*OD_HALF_WIDTH_M+scale,.1f));
        }
        /* A step every 66 ms, seen by a producer that is called every 7 ms, drawn every 5: the line's start goes evenly along, and
         * the circle on a moving target stays with the line's end. */
        g_view_eye_set = 0;
        *(u32 *)(groupable+0x20) = 2;
        float speed = 5, last_x = 0, least = 1e9f, most = 0, worst = 0;
        for (u32 ms = 0; ms < 1400; ms++) {
            tick++; counter = (counter/1000+1)*1000;
            if (ms%66 == 0 && ms < 1000) { at[0] += speed; enemy[1] += speed; at[2] = terrain(at[0],at[1]); }
            if (ms%7 == 0) gm_update(cursor,0,0);
            if (ms%5) continue;
            render();
            const gm_frame *shown = &g_gm_render;
            submitted_vertices = 0; g_gm_pull = 0; gd_ribbon_begin(batch,1);
            CHECK(gm_draw_strip(shown,&shown->strip[0]) && gd_soft_flush());
            float x = (submitted[0].position[0]+submitted[1].position[0])*.5f;
            if (ms > 400 && ms < 1000) { float d = x-last_x; if (d < least) least = d; if (d > most) most = d; }
            last_x = x;
            /* the attack: its line and its circle */
            submitted_vertices = 0; gd_ribbon_begin(batch,1);
            CHECK(shown->h.strips == 4 && gm_draw_strip(shown,&shown->strip[2]) && gd_soft_flush());
            float ex = (submitted[submitted_vertices-1].position[0]+submitted[submitted_vertices-2].position[0])*.5f;
            float ey = (submitted[submitted_vertices-1].position[1]+submitted[submitted_vertices-2].position[1])*.5f;
            submitted_vertices = 0; gd_ribbon_begin(batch,1);
            CHECK(gm_draw_strip(shown,&shown->strip[3]) && gd_soft_flush());
            float cx = 0, cy = 0;
            for (u32 i = 0; i < OD_RING_SEGMENTS*2; i++) { cx += submitted[i].position[0]; cy += submitted[i].position[1]; }
            float apart = gm_length(cx/(OD_RING_SEGMENTS*2)-ex,cy/(OD_RING_SEGMENTS*2)-ey);
            if (apart > worst) worst = apart;
            if (ms > 1300) CHECK(world_close(x,at[0],.01f) && world_close(ey,enemy[1],.05f));      /* at rest: exactly there */
        }
        float even = speed*5/66;
        printf("Line's start: %.2f to %.2f of an even pace; circle %.3f m off its target's line\n",least/even,most/even,worst);
        CHECK(least > even*.7f && most < even*1.3f && worst < .05f);
        /* A helicopter: the line starts at it, comes down all the way, never under the ground, and ends on it. */
        *(u32 *)(spatial[0]+0xE4) = 4;
        memcpy(at,keep,8); at[2] = terrain(at[0],at[1])+40;
        for (u32 i = 0; i < 12; i++) { tick += 33; counter += 33000; gm_update(cursor,0,0); }
        render(); submitted_vertices = 0; g_gm_pull = 0; gd_ribbon_begin(batch,1);
        CHECK(g_gm_render.strip[0].air && !g_gm_render.strip[2].air && gm_draw_strip(&g_gm_render,&g_gm_render.strip[0]) && gd_soft_flush());
        CHECK(world_close(submitted[0].position[2],at[2]+26,.01f) && world_close((submitted[0].position[0]+submitted[1].position[0])*.5f,at[0],.01f));
        float above = 1e9f;
        for (u32 i = 0; i < submitted_vertices; i += 2) {
            float h = submitted[i].position[2]-26-terrain((submitted[i].position[0]+submitted[i+1].position[0])*.5f,(submitted[i].position[1]+submitted[i+1].position[1])*.5f);
            CHECK(h > -.6f && h < above+.01f); above = h;
        }
        CHECK(above < .6f);
        *(u32 *)(spatial[0]+0xE4) = 0;
        memcpy(at,keep,12); memcpy(enemy,keep_enemy,12);
        *(u32 *)(handler+0x260) = 3;
        g_view_eye_set = 0; g_view_screen[0] = g_view_screen[1] = 0;
        tick += GM_EXPIRY_MS; counter += 1000000; refresh(); tick += GM_EXPIRY_MS+1;
    }

    /* A long route over unseen ground fills in over several refreshes (bounded queries), then stays cached. Past
     * x = 5000 there is no terrain: those samples keep the last ground height instead of vanishing. */
    static u8 long_route[200*0x34];
    for (u32 i = 0; i < 200; i++) { float *w = (float *)(long_route+i*0x34+4); w[0] = 100+i*60.0f; w[1] = 100+(i%2)*20.0f; }
    float *dest = (float *)(move_params+4);
    dest[0] = 100+199*60.0f; dest[1] = 120;
    *(u32 *)(handler+0x25C) = (u32)long_route; *(u32 *)(handler+0x260) = 200; *(int *)(handler+0x264) = 0;
    refresh();
    f = published();
    CHECK(f->h.strips >= 2 && strip_known(f,&f->strip[0]) && height_queries >= OD_FINE_QUERIES);   /* no holes while heights come in */
    CHECK(f->strip[0].pairs > GM_QUERIES);
    u32 rounds = 1;
    for (;;) {
        for (u32 i = 0; i < published()->h.strips; i++) CHECK(strip_known(published(),&published()->strip[i]));
        u32 asked = height_queries;
        if (rounds == 40) break;
        refresh(); rounds++;
        if (height_queries == asked) break;
    }
    CHECK(rounds > 1 && rounds < 40);
    f = published();
    const gm_strip *s = &f->strip[0];
    for (u32 i = 0; i < s->pairs; i++)
        if (centre(f,s,i,0) > 5000) CHECK(world_close(centre(f,s,i,2),f->p[s->start+(i-1)*2].position[2],.01f));
    /* Very long routes keep their end. */
    CHECK(world_close(f->p[f->strip[1].start+2].position[0],100+199*60.0f,.01f));
    height_queries = 0;
    refresh();
    CHECK(height_queries <= 2);

    /* Orders off, artillery on: the terrain budget still renews every refresh, and artillery's strips still draw
     * (and only they: with artillery off instead, only the orders' part does). */
    g_feature_off[WF_ORDERS] = 1; g_artillery = 1; g_gm_queries = GM_QUERIES;
    g_test_clock = 0;
    refresh(); CHECK(!g_gm_queries && !published()->h.strips && published()->h.layers == 2);
    gm_frame *marks = &g_gm_published;
    marks->h.strips = 2; marks->h.layer[0].strips = 1; marks->h.layer[1].strips = 2; marks->h.next = 8; marks->h.texts = 0;
    for (u32 i = 0; i < 2; i++) {
        marks->strip[i].start = i*4; marks->strip[i].pairs = 2; marks->strip[i].colour = i ? 0xFF112233u : 0xFF445566u;
        for (u32 k = 0; k < 4; k++) gm_point(&marks->p[i*4+k],100+k*10.0f,100,1000,1);
    }
    marks->h.sequence++; render();
    CHECK(quads_submitted == 1 && submitted_colour(0xFF112233u));
    g_feature_off[WF_ORDERS] = 0; g_feature_off[WF_ARTILLERY] = 1; render();
    CHECK(quads_submitted == 1 && submitted_colour(0xFF445566u));
    g_feature_off[WF_ARTILLERY] = 0; g_artillery = 0; render();
    CHECK(quads_submitted == 2);

    caption_font_test(); captions_test();
    if (failed) { printf("orders regression tests FAILED at line %d\n",failed); return 1; }
    /* The next match can have its world at the same address: a sim clock that went back forgets the old one. */
    {
        static u8 clock[0xD4];
        g_test_clock = clock;
        *(int *)(clock+0xD0) = 5000;
        refresh();
        g_od_track[0].seen = tick; g_od_track[0].id = 0x1234; g_od_tracked = 1; g_ar_world = world;
        g_gm_heights[7].key = 99;
        *(int *)(clock+0xD0) = 3;
        g_gm_round.player = 0; gm_round_begin();
        CHECK(g_gm_round.player && !g_od_tracked && !g_ar_world && !g_gm_heights[7].key && g_gm_world == world);
        g_test_clock = 0;
        /* A full marker table: the player's order takes an ally's place, a smoke countdown's first, never an own one's. */
        for (u32 i = 0; i < AR_MAX_MARKERS; i++) { g_ar_markers[i].used = 1; g_ar_markers[i].mine = 1; }
        CHECK(ar_evict() == AR_MAX_MARKERS);
        g_ar_markers[2].mine = g_ar_markers[5].mine = 0;
        CHECK(ar_evict() == 5);
        g_ar_markers[2].lingering = 1;
        CHECK(ar_evict() == 2);
        memset(g_ar_markers,0,sizeof g_ar_markers);
    }
    puts("orders: route, WARNO looks per order, Shift queue, ownership, target sight, height cache, fade, always shown, salvo captions and submission pass");
    return 0;
}

/* Engine vectors round-trip addresses through u32 fields: run on a below-4GB stack, as tests/los.c. */
static ucontext_t host_context, test_context;
static int test_result;
static void on_test_stack(void) { test_result = orders_test_main(); }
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
