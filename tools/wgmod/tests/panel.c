/* Host-side render of the redrawn selected-unit panel from sample unit data, no game needed.
 *
 * FillRect path: FillRect is replaced by an alpha-blending software rasteriser.
 * Batched path:  the queued rectangles go through pb_write (the code that fills the game's vertex batch) into a
 *                vertex and index buffer, which is then rasterised triangle by triangle.
 * Both renders must be pixel-identical; the result is written as PPM so the font and layout can be looked at.
 * Usage: tests/run-panel.sh  ->  build/panel-<sample>-s100.ppm and -s150.ppm */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

typedef unsigned int u32;
typedef unsigned char u8;
#define THISCALL
typedef void (*fn_void)(void *);
typedef void *(*fn_ptr)(void *);
typedef float (*fn_float)(void *);

#define W 1200
#define H 320
static float fb[H][W][3];
static long rect_calls;

static void blend(int x, int y, u32 argb)
{
    if (x < 0 || y < 0 || x >= W || y >= H) return;
    float a = (argb >> 24) / 255.0f;
    float c[3] = {((argb >> 16) & 255) / 255.0f, ((argb >> 8) & 255) / 255.0f, (argb & 255) / 255.0f};
    for (int k = 0; k < 3; k++) fb[y][x][k] = fb[y][x][k] * (1 - a) + c[k] * a;
}

static void host_fill(void *drawer, void *ctx, const float *r, const u8 *c, int layer)   /* c is B,G,R,A */
{
    (void)drawer; (void)ctx; (void)layer;
    rect_calls++;
    u32 argb = (u32)c[0] | (u32)c[1] << 8 | (u32)c[2] << 16 | (u32)c[3] << 24;
    for (int y = (int)r[1]; y < (int)r[3]; y++)
        for (int x = (int)r[0]; x < (int)r[2]; x++) blend(x, y, argb);
}
#define FillRect host_fill
static float snap(float v) { return (float)(int)(v + 0.5f); }
static int heap_ptr(const void *p) { return p != 0; }
static int mapped_ptr(const void *p, u32 n) { (void)n; return heap_ptr(p); }
#define IMAGE_LO 0x00400000u
#define IMAGE_HI 0x02268000u
static void log_s(const char *s) { fputs(s, stdout); }
#include "patch-stub.h"
static void QueryPerformanceCounter(long long *t) { *t = 0; }
static u32 input_tick = 1000;
static u32 GetTickCount(void) { return input_tick; }
static void QueryPerformanceFrequency(long long *t) { *t = 1; }
#define WINAPI
typedef void *HANDLE;
static HANDLE GetModuleHandleA(const char *n) { (void)n; return 0; }
static void *GetProcAddress(HANDLE h, const char *n) { (void)h; (void)n; return 0; }
static int g_panel_redraw = 1;
#define PANEL_NO_GAME
static int g_panel_detail_always;

#define WG_HOST_NOGUARD   /* guards run their body once: the asm is i386 (tests/crash-log.c covers it) */
#include "lib/fault_guard.h"
#include "modules/panel/panel.h"

/* Exercise the real snapshot readers without the engine's unit/descriptor lookups. */
#undef W
#define PANEL_MODEL_TIMING_ONLY
static int readable(const void *p, u32 n) { (void)n; return p != 0; }
#include "modules/panel/panel_model.h"
#undef PANEL_MODEL_TIMING_ONLY
#define W 1200

/* The panel reads snapshots: take them from the fake sim objects the way the sim-thread hook does. */
static void t_real(pm_wpn *o, const u8 *weapon, float last, float now)
{
    pm_sim_wpn s;
    pm_snap_weapon(&s, weapon, 0);
    pm_real(o, &s, last, now);
}
static void t_fire(pm_wpn *o, const u8 *weapon, const u8 *turret, int moving, int block)
{
    pm_sim_wpn s;
    pm_snap_weapon(&s, weapon, turret);
    pm_fire_status(o, &s, moving, block);
}

static int fails;

static int inside(const float *a, const float *b, const float *c, float px, float py)
{
    float e0 = (b[0] - a[0]) * (py - a[1]) - (b[1] - a[1]) * (px - a[0]);
    float e1 = (c[0] - b[0]) * (py - b[1]) - (c[1] - b[1]) * (px - b[0]);
    float e2 = (a[0] - c[0]) * (py - c[1]) - (a[1] - c[1]) * (px - c[0]);
    return (e0 >= 0 && e1 >= 0 && e2 >= 0) || (e0 <= 0 && e1 <= 0 && e2 <= 0);
}

/* Rasterises a vertex/index buffer written by pb_write: each quad's two triangles must cover exactly its rectangle. */
static void raster_batch(const float *v, const void *idx, int idx16, u32 base, u32 n)
{
    for (u32 k = 0; k < n; k++) {
        u32 t[6];
        for (int j = 0; j < 6; j++)
            t[j] = (idx16 ? ((const unsigned short *)idx)[6 * k + j] : ((const u32 *)idx)[6 * k + j]) - base;
        for (int j = 0; j < 6; j++)
            if (t[j] < 4 * k || t[j] >= 4 * k + 4) { printf("FAIL: quad %u uses vertex %u\n", k, t[j]); fails++; return; }
        const float *p[6];
        for (int j = 0; j < 6; j++) p[j] = v + 4 * t[j];
        u32 argb = ((const u32 *)p[0])[3];
        float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
        for (int j = 0; j < 6; j++) {
            if (((const u32 *)p[j])[3] != argb) { printf("FAIL: quad %u mixed colours\n", k); fails++; }
            if (p[j][2] != 1.0f) { printf("FAIL: quad %u z != 1\n", k); fails++; }
            if (p[j][0] < x0) x0 = p[j][0];
            if (p[j][0] > x1) x1 = p[j][0];
            if (p[j][1] < y0) y0 = p[j][1];
            if (p[j][1] > y1) y1 = p[j][1];
        }
        for (int y = (int)y0; y < (int)y1; y++)
            for (int x = (int)x0; x < (int)x1; x++) {
                float px = x + 0.5f, py = y + 0.5f;
                if (inside(p[0], p[1], p[2], px, py) || inside(p[3], p[4], p[5], px, py)) blend(x, y, argb);
                else { printf("FAIL: quad %u leaves pixel %d,%d uncovered\n", k, x, y); fails++; return; }
            }
    }
}

static void backdrop(void)
{
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        fb[y][x][0] = 0.23f + 0.04f * ((x / 23 + y / 17) & 1); fb[y][x][1] = 0.26f; fb[y][x][2] = 0.20f;
    }
}

static void draw(pdraw *d, float s, const pm_model *m)
{
    pd_panel(d, W / 2, H - 20, m);
    (void)s;
}

static void render(float s, const pm_model *m, const char *path)
{
    static float ref[H][W][3];

    /* FillRect path */
    g_panel_batch = 0;
    backdrop();
    pdraw d = {0, 0, s, 0, 0};
    rect_calls = 0;
    draw(&d, s, m);
    memcpy(ref, fb, sizeof fb);
    int f0 = fails;

    /* batched path, both index widths */
    for (int idx16 = 0; idx16 < 2; idx16++) {
        g_panel_batch = 1;
        backdrop();
        g_pb_n = 0;
        pdraw e = {0, 0, s, 0, 0};
        draw(&e, s, m);
        u32 n = g_pb_n, base = 1000;
        float *v = malloc(16 * 4 * n);
        void *idx = malloc((idx16 ? 2 : 4) * 6 * n);
        pb_write(g_pb, n, v, idx, idx16, base, 0);
        raster_batch(v, idx, idx16, base, n);
        free(v); free(idx);
        if (n != e.rects) { printf("FAIL: %u quads queued, %u rectangles drawn\n", n, e.rects); fails++; }
        if (memcmp(ref, fb, sizeof fb)) {
            printf("FAIL: batched render (%s indices) differs from the FillRect render\n", idx16 ? "16-bit" : "32-bit");
            fails++;
        }
    }
    printf("%s: scale %.2f, %ld rects, batched render identical: %s\n", path, s, rect_calls, fails == f0 ? "yes" : "no");

    FILE *f = fopen(path, "wb");
    fprintf(f, "P6 %d %d 255\n", W, H);
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++)
        for (int k = 0; k < 3; k++) fputc((int)(fb[y][x][k] * 255 + 0.5f), f);
    fclose(f);
}

static pm_wpn wpn(int on, int rounds, int cap, int left, int n, float reload)
{
    pm_wpn w = {1, on, 0, rounds, cap, left, n, reload, 0, 0, reload >= 0 ? (1 - reload) * 8.6f : 0, 0,
                reload >= 0 && left > 0, 0, 0};
    return w;
}

static pm_unit unit(float hp, float max, int supp, int rank, float xp, float fuel)
{
    pm_unit u;
    memset(&u, 0, sizeof u);
    u.has_hp = 1; u.hp = hp; u.hp_max = max; u.has_morale = 1;
    u.supp = supp; u.supp_max = 800; u.morale = supp >= 600 ? 3 : supp >= 400 ? 2 : supp >= 200 ? 1 : 0;
    u.rank = rank; u.rank_top = rank >= 4; u.xp = xp;
    u.autonomy_s = u.autonomy_max_s = -1;
    if (fuel >= 0) {
        u.has_fuel = 1; u.fuel = fuel; u.fuel_max = 1000;
        u.autonomy_s = pm_autonomy(fuel, 1000.f / 1800 * .2f, 0, 1); u.autonomy_max_s = pm_autonomy(1000, 1000.f / 1800 * .2f, 0, 1);
    }
    return u;
}

static void fire(pm_unit *u, int col, int hit, float aim)
{
    u->w[col].engaged = 1; u->w[col].hit = hit; u->w[col].aim = aim; u->w[col].aim_s = aim < 1 ? (1 - aim) * 2.2f : 0;
}

static void samples(void)
{
    static const char *const names[] = {"one", "fire", "four", "supply", "ship", "unarmed", "enemy", "unknown", "always", "enemy-supply"};
    for (int k = 0; k < 10; k++) {
        pm_model m;
        memset(&m, 0, sizeof m);
        strcpy(m.wname[0], "M197 20mm Gatling");
        strcpy(m.wname[1], "Hydra 70");
        strcpy(m.wname[2], "FFAR");
        if (k == 0 || k == 1 || k == 8) {
            m.n = 1;
            strcpy(m.name, k == 1 ? "#command AH-1J Cobra" : "AH-1J Cobra");
            m.command = strip_tags(m.name);
            m.u[0] = unit(5.35f, 6, 150, 2, 0.62f, 836);
            m.u[0].w[0] = wpn(1, 512, 750, 32, 160, -1);
            m.u[0].w[1] = wpn(1, 3, 38, 0, 4, 0.55f);
            m.u[0].w[2] = wpn(0, 0, 14, 0, 2, -1);
            if (k == 1) { fire(&m.u[0], 0, 25, 1); m.u[0].w[0].salvo_left = 12; fire(&m.u[0], 1, 17, 0.4f); }
        } else if (k == 2) {
            m.n = 4;
            strcpy(m.name, "Fanteria de Linea '90");
            float hp[4] = {9.2f, 6.9f, 3.1f, 10};
            int supp[4] = {150, 275, 450, 650}, rk[4] = {2, 1, 4, 0};
            for (int i = 0; i < 4; i++) {
                m.u[i] = unit(hp[i], 10, supp[i], rk[i], 0.3f, -1);
                m.u[i].w[0] = wpn(1, 93 - 11 * i, 120, 6 - i, 6, i == 2 ? 0.5f : -1);
                m.u[i].w[1] = wpn(1, 3 + i, 8, 2, 2, -1);
                m.u[i].w[2] = wpn(1, 2, 2, 1, 1, -1);
            }
            fire(&m.u[0], 0, 25, 1); fire(&m.u[1], 0, 25, 1); fire(&m.u[2], 0, 29, 1); fire(&m.u[3], 0, 8, 0.4f);
            fire(&m.u[0], 1, 17, 1); fire(&m.u[3], 1, 19, 1);
            m.u[1].w[1].rounds = 0; m.u[1].w[1].salvo_left = 0;      /* one unit out of this ammo */
            strcpy(m.u[0].passenger, "Fallschirmjager"); strcpy(m.u[2].passenger, "#command Fernspah KDO");
            strip_tags(m.u[2].passenger);
        } else if (k == 4) {
            m.n = 1;
            strcpy(m.name, "#command FREMANTLE");
            m.command = strip_tags(m.name);
            strcpy(m.wname[0], "Bofor L/60"); strcpy(m.wname[1], "Dual M2 Browning"); strcpy(m.wname[2], "L16A2");
            m.u[0] = unit(214.5f, 300, 0, 0, 0, 1000);
            m.u[0].supp = 1134; m.u[0].supp_max = 4000; m.u[0].morale = 1;
            m.u[0].w[0] = wpn(1, 396, 400, 0, 5, 0.3f);
            m.u[0].w[1] = wpn(1, 500, 500, 20, 20, -1);
            m.u[0].w[2] = wpn(1, 50, 50, 5, 5, -1);
        } else if (k == 6) {
            /* an identified enemy in combat, as panel_model.h leaves it: full load, hit chance, the game's bars */
            m.n = 1; m.enemy = 1;
            strcpy(m.name, "AH-1J Cobra");
            m.u[0] = unit(5.35f, 6, 150, 2, 0.62f, 836);
            m.u[0].supp = -1; m.u[0].xp = -1; m.u[0].autonomy_s = -1;
            pm_fuel_coarse(&m.u[0].fuel, &m.u[0].fuel_max);
            m.u[0].w[0] = wpn(1, -1, 750, 0, 0, 1);
            m.u[0].w[1] = wpn(1, -1, 38, 0, 0, 0.55f);
            m.u[0].w[2] = wpn(0, -1, 14, 0, 0, 1);
            for (int c = 0; c < 3; c++) m.u[0].w[c].reload_s = 0;
            fire(&m.u[0], 0, 25, 1); fire(&m.u[0], 1, 17, 0.4f);
            m.u[0].w[1].aim_s = 0; m.u[0].w[0].aim_s = 0;
        } else if (k == 7) {
            /* unidentified: the game's "unknown" name, no weapons, morale state only */
            m.n = 1; m.enemy = 1;
            strcpy(m.name, "Unknown");
            m.wname[0][0] = m.wname[1][0] = m.wname[2][0] = 0;
            m.u[0] = unit(7.5f, 10, 450, 1, 0.2f, -1);
            m.u[0].supp = -1; m.u[0].xp = -1;
        } else if (k == 5) {
            m.n = 1;
            strcpy(m.name, "#command M151A1 CP");
            m.command = strip_tags(m.name);
            m.wname[0][0] = m.wname[1][0] = m.wname[2][0] = 0;
            m.u[0] = unit(4, 4, 0, 2, 0.3f, 971);
            strcpy(m.u[0].passenger, "Rifles (M16A1)");
        } else {
            m.n = 2;
            m.enemy = k == 9;     /* an enemy's: the max alone, coarse fuel, no progress */
            strcpy(m.name, "M35 Supply");
            for (int i = 0; i < 2; i++) {
                m.u[i] = unit(10, 10, 0, 0, 0.1f, 300 + 400 * i);
                m.u[i].has_supply = 1; m.u[i].supply = 8000.0f + 4000 * i; m.u[i].supply_max = 16000;
                if (m.enemy) {
                    m.u[i].supply = -1; m.u[i].supp = -1; m.u[i].xp = -1;
                    m.u[i].autonomy_s = -1;
                    pm_fuel_coarse(&m.u[i].fuel, &m.u[i].fuel_max);
                }
            }
            m.sup_toggles = 1; m.sup_on[0] = 1; m.sup_on[1] = 0; m.sup_on[2] = 1;   /* fuel switched off */
        }
        g_panel_detail_always = k == 8;     /* [panel] fire_detail=1: detail for a weapon that isn't engaged */
        char path[64];
        sprintf(path, "build/panel-%s-s100.ppm", names[k]);
        render(1.0f, &m, path);
        sprintf(path, "build/panel-%s-s150.ppm", names[k]);
        render(1.5f, &m, path);
    }
    g_panel_detail_always = 0;
}

/* The sim-thread snapshot table: lookup by any rotating buffer, newest wins, writers in progress, and a reader
 * racing a writer never sees a mixed copy. */
static volatile int g_sim_stop;
static void *sim_writer(void *b)
{
    static pm_sim_unit u;
    static const void *buf[3];
    for (int n = 1; !g_sim_stop; n++) {
        buf[0] = (void *)0x5000; buf[1] = (void *)0x5100; buf[2] = (void *)0x5200;
        u.nt = 1;
        for (u32 i = 0; i < PM_SIM_W; i++) u.w[i].res = n;
        record_store(&g_psim, b, buf, &u);
    }
    return 0;
}

/* The nth address after from that hashes to from's slot. */
static const void *same_slot(const void *from, u32 nth)
{
    const u8 *p = from;
    u32 home = pointer_hash(from) & (PM_SIM_SLOTS - 1);
    while (nth) if ((pointer_hash(p += 16) & (PM_SIM_SLOTS - 1)) == home) nth--;
    return p;
}

static void check_sim_table(void)
{
#define CHECK(x) do { if (!(x)) { printf("FAIL sim table line %d: %s\n", __LINE__, #x); fails++; } } while (0)
    static pm_sim_unit u, out;
    const void *buf[3];
    static u8 bridge_a[16], bridge_b[16], bridge_c[16];
    memset(&u, 0, sizeof u);
    buf[0] = (void *)0x1000; buf[1] = (void *)0x1100; buf[2] = (void *)0x1200;
    u.nt = 1; u.nw[0] = 1; u.t[0].ok = 1; u.w[0].res = 7;
    record_store(&g_psim, bridge_a, buf, &u);
    CHECK(record_find(&g_psim, (void *)0x1100, &out) && out.w[0].res == 7);
    CHECK(record_find(&g_psim, (void *)0x1200, &out) && record_find(&g_psim, (void *)0x1000, &out));
    CHECK(record_get(&g_psim, bridge_a, &out) && out.w[0].res == 7 && !record_get(&g_psim, bridge_b, &out));
    CHECK(!record_find(&g_psim, (void *)0x1300, &out) && !record_find(&g_psim, 0, &out));
    CHECK(pm_sim_weapon(&out, 0, 0) == &out.w[0] && !pm_sim_weapon(&out, 0, 1) && !pm_sim_weapon(&out, 1, 0));
    CHECK(pm_sim_turret(&out, 0) && !pm_sim_turret(&out, 1) && !pm_sim_weapon(0, 0, 0));

    /* the UI rotating the buffers mid-read: a duplicate keeps the last complete set */
    buf[0] = (void *)0x1100; buf[1] = (void *)0x1100; u.w[0].res = 8;
    record_store(&g_psim, bridge_a, buf, &u);
    CHECK(record_find(&g_psim, (void *)0x1000, &out) && out.w[0].res == 8);
    buf[0] = (void *)0x1200; buf[1] = (void *)0x1000; buf[2] = (void *)0x1100; u.w[0].res = 9;
    record_store(&g_psim, bridge_a, buf, &u);
    CHECK(record_find(&g_psim, (void *)0x1000, &out) && out.w[0].res == 9);

    /* a dead unit's buffer reused by another bridge: the newer snapshot wins */
    buf[0] = (void *)0x1000; buf[1] = (void *)0x2100; buf[2] = (void *)0x2200; u.w[0].res = 20;
    record_store(&g_psim, bridge_b, buf, &u);
    CHECK(record_find(&g_psim, (void *)0x1000, &out) && out.w[0].res == 20);
    CHECK(record_find(&g_psim, (void *)0x1100, &out) && out.w[0].res == 9);

    /* a writer holding the slot: no copy, and a second writer skips instead of interleaving */
    record_head *e = 0;
    for (u32 k = 0; k < PM_SIM_SLOTS; k++) if (g_psim.heads[k].key == bridge_b) e = &g_psim.heads[k];
    CHECK(e != 0);
    if (e) {
        e->seq++;
        CHECK(!record_find(&g_psim, (void *)0x2100, &out));
        u.w[0].res = 21;
        record_store(&g_psim, bridge_b, buf, &u);
        e->seq++;
        CHECK(record_find(&g_psim, (void *)0x2100, &out) && out.w[0].res == 20);
    }

    /* a full probe run evicts rather than failing */
    for (u32 i = 0; i < 64; i++) {
        buf[0] = (void *)(__SIZE_TYPE__)(0x100000 + 16 * i); buf[1] = buf[2] = 0; u.w[0].res = (int)i;
        record_store(&g_psim, same_slot(bridge_c, i), buf, &u);
    }
    CHECK(record_find(&g_psim, (void *)(0x100000 + 16 * 63), &out) && out.w[0].res == 63);

    /* that run is now full of units that no longer store (dead ones, after a long session). Two live units hashing
     * into it store every tick: both must stay found, not evict each other in turn */
    for (u32 tick = 0; tick < 8; tick++) {
        for (u32 i = 0; i < 2; i++) {
            buf[0] = (void *)(__SIZE_TYPE__)(0x200000 + 16 * i); buf[1] = buf[2] = 0;
            u.w[0].res = (int)(100 * i + tick);
            record_store(&g_psim, same_slot(bridge_c, 100 + i), buf, &u);
        }
        CHECK(record_find(&g_psim, (void *)0x200000, &out) && out.w[0].res == (int)tick);
        CHECK(record_find(&g_psim, (void *)0x200010, &out) && out.w[0].res == (int)(100 + tick));
    }

    /* reader against a live writer */
    static u8 bridge_d[16];
    pthread_t th;
    g_sim_stop = 0;
    pthread_create(&th, 0, sim_writer, bridge_d);
    u32 copies = 0, mixed = 0;
    for (u32 i = 0; i < 200000; i++) {
        if (!record_find(&g_psim, (void *)0x5100, &out)) continue;
        copies++;
        for (u32 j = 1; j < PM_SIM_W; j++) if (out.w[j].res != out.w[0].res) { mixed++; break; }
    }
    g_sim_stop = 1;
    pthread_join(th, 0);
    CHECK(copies > 1000 && mixed == 0);
    printf("sim table: lookup, rotation, reuse, held slots, eviction; %u racing copies, %u mixed\n", copies, mixed);
#undef CHECK
}

static void check_indicators(void)
{
#define CHECK(x) do { if (!(x)) { printf("FAIL panel indicators line %d: %s\n", __LINE__, #x); fails++; } } while (0)
    /* Reload between shots within a salvo, between salvos, then ready and empty. */
    union { void *align; u8 bytes[0x80]; } weapon = {0};
    union { float align; u8 bytes[0x50]; } stock = {0};
    *(void **)(weapon.bytes + 0x6C) = stock.bytes;
    *(int *)(stock.bytes + 0x00) = 50; *(int *)(stock.bytes + 0x08) = 30;
    *(int *)(stock.bytes + 0x10) = 10; *(int *)(stock.bytes + 0x14) = 3;
    *(int *)(stock.bytes + 0x18) = 100; *(float *)(stock.bytes + 0x20) = 12;
    pm_wpn timing = {0};
    t_real(&timing, weapon.bytes, 10, 11);
    CHECK(timing.salvo_left == 3 && timing.reload == .5f && timing.reload_s == 1);
    CHECK(timing.shot_reload);
    *(int *)(stock.bytes + 0x08) = 0;
    t_real(&timing, weapon.bytes, 10, 11);
    CHECK(timing.salvo_left == 0 && timing.reload == .5f && timing.reload_s == 1);
    CHECK(!timing.shot_reload);
    t_real(&timing, weapon.bytes, 10, 13);
    CHECK(timing.salvo_left == 3 && timing.reload < 0);
    CHECK(!timing.shot_reload && timing.reload_s == 0);

    /* A guided last shot is outstanding, not a magically reloaded salvo, even with an expired stock clock. */
    *(int *)(stock.bytes + 0x00) = 50;
    *(int *)(stock.bytes + 0x04) = 10;
    *(int *)(stock.bytes + 0x08) = 0;
    *(int *)(stock.bytes + 0x28) = 3;
    t_real(&timing, weapon.bytes, 10, 13);
    CHECK(timing.wait == PM_WAIT_GUID && timing.reload_s == 0 && timing.salvo_left == 0);
    *(int *)(stock.bytes + 0x00) = 0;
    t_real(&timing, weapon.bytes, 10, 13);
    CHECK(timing.wait == PM_WAIT_GUID && timing.rounds == 0);
    *(int *)(stock.bytes + 0x04) = 0;
    *(int *)(stock.bytes + 0x28) = 1;
    *(int *)(stock.bytes + 0x00) = 50;
    *(float *)(stock.bytes + 0x20) = 33;
    t_real(&timing, weapon.bytes, 13, 13);
    CHECK(timing.wait == PM_WAIT_NONE && timing.reload == 0 && timing.reload_s == 20);
    *(float *)(stock.bytes + 0x20) = 12;
    *(int *)(stock.bytes + 0x00) = 0;
    t_real(&timing, weapon.bytes, 10, 11);
    CHECK(timing.rounds == 0 && timing.reload < 0);
    CHECK(!timing.shot_reload && timing.reload_s == 0);

    /* With no known last shot, use the appropriate base duration, never the salvo duration for a shot. */
    union { void *align; u8 bytes[0x30]; } mounted = {0};
    union { float align; u8 bytes[0xD4]; } ammo = {0};
    *(void **)(weapon.bytes + 0x14) = mounted.bytes;
    *(void **)(mounted.bytes + 0xC) = ammo.bytes;
    *(float *)(ammo.bytes + 0x5C) = 2;
    *(float *)(ammo.bytes + 0xD0) = 20;
    *(int *)(stock.bytes + 0x00) = 50; *(int *)(stock.bytes + 0x08) = 20;
    t_real(&timing, weapon.bytes, -1, 11);
    CHECK(timing.shot_reload && timing.reload == .5f && timing.reload_s == 1);
    *(int *)(stock.bytes + 0x08) = 0;
    t_real(&timing, weapon.bytes, -1, 11);
    CHECK(!timing.shot_reload && timing.reload == .95f && timing.reload_s == 1);

    /* ALGN requires an eligible assigned target and an active turret of a verified alignment kind.
     * Movement/crit/stun are weapon restrictions and never masquerade as alignment or guidance tips. */
    union { void *align; u8 bytes[0x140]; } turret = {0};
    *(u32 *)turret.bytes = 0x019BEF94;
    *(const u8 **)(turret.bytes + 0x80) = weapon.bytes;
    *(u32 *)(turret.bytes + 0x120) = 42;
    turret.bytes[0x88] = 1;
    mounted.bytes[0x1C] = 1;
    timing.on = timing.engaged = 1;
    timing.wait = 0;
    t_fire(&timing, weapon.bytes, turret.bytes, 0, 0);
    CHECK(timing.wait == PM_WAIT_ALGN && !timing.blocked);
    timing.wait = 0; turret.bytes[0xB5] = 1;
    t_fire(&timing, weapon.bytes, turret.bytes, 0, 0);
    CHECK(!timing.wait);
    turret.bytes[0xB5] = 0; turret.bytes[0x88] = 0;
    t_fire(&timing, weapon.bytes, turret.bytes, 0, 0);
    CHECK(!timing.wait);      /* range/visibility/target failures are not ALGN */
    turret.bytes[0x88] = 1; *(u32 *)turret.bytes = 0;
    t_fire(&timing, weapon.bytes, turret.bytes, 0, 0);
    CHECK(!timing.wait);      /* unclassified turret readiness must not invent a cause */
    *(u32 *)turret.bytes = 0x019BEF94;
    mounted.bytes[0x1C] = 0;
    t_fire(&timing, weapon.bytes, turret.bytes, 1, 0);
    CHECK(timing.blocked == PM_BLOCK_MOVING && !timing.wait);
    t_fire(&timing, weapon.bytes, turret.bytes, -1, 0);
    CHECK(!timing.blocked);   /* unavailable movement data is not movement */
    timing.wait = 0; mounted.bytes[0x1C] = 1;
    t_fire(&timing, weapon.bytes, turret.bytes, 1, 0);
    CHECK(!timing.blocked);   /* a stabilised weapon can fire on the move */
    timing.wait = 0; weapon.bytes[0x68] = 1;
    t_fire(&timing, weapon.bytes, turret.bytes, 1, 0);
    CHECK(timing.blocked == PM_BLOCK_MOVING);
    weapon.bytes[0x69] = 1;
    t_fire(&timing, weapon.bytes, turret.bytes, 1, 0);
    CHECK(timing.blocked == PM_BLOCK_DISABLED);
    t_fire(&timing, weapon.bytes, turret.bytes, 1, PM_BLOCK_STUNNED);
    CHECK(timing.blocked == PM_BLOCK_STUNNED);
    weapon.bytes[0x68] = weapon.bytes[0x69] = 0;
    *(u32 *)(weapon.bytes + 0x28) = 1;
    t_fire(&timing, weapon.bytes, turret.bytes, 0, 0);
    CHECK(timing.wait == PM_WAIT_GUID && !timing.blocked);

    CHECK(fabsf(pm_autonomy(500, 1000.f / 1800 * .2f, 0, 1) - 900) < .01f);   /* fuel / capacity * duration */
    CHECK(pm_autonomy(0, 1, 0, 1) == 0);
    CHECK(fabsf(pm_autonomy(500, .2f, 0, 2) - 250) < .01f);                  /* consumption crit: twice the burn */
    CHECK(fabsf(pm_autonomy(500, .2f, 1, 1) - 250) < .01f);                  /* leak of 1 / s on top of 1 / s */
    CHECK(fabsf(pm_autonomy(500, 0, 2, 1) - 250) < .01f);                    /* leak only */
    CHECK(pm_autonomy(500, 0, 0, 1) < 0);
    CHECK(pm_autonomy(500, -1, 0, 1) < 0);
    CHECK(pm_autonomy(-1, .2f, 0, 1) < 0);
    const float times[] = {0, 9.9f, 59.9f, 60, 900, 3601};
    const char *labels[] = {"0", "9", "59", "60", "900", "3601"};
    for (u32 k = 0; k < sizeof times / sizeof times[0]; k++) {
        sbuf b = SBUF(160); sb_autonomy(&b, times[k]); CHECK(!strcmp(b.b, labels[k]));
    }
    {   /* a full tank to the nearest second, though its float rate makes it 1799.99 s */
        sbuf b = SBUF(160); sb_autonomy_max(&b, pm_autonomy(1000, 1000.f / 1800 * .2f, 0, 1)); CHECK(!strcmp(b.b, "1800"));
        sb_clear(&b); sb_autonomy_max(&b, 899.4f); CHECK(!strcmp(b.b, "899"));
    }

    /* The game's low-fuel rule is <= 40 % (0x11DDD9B); an enemy's fuel keeps only empty / low / normal. */
    CHECK(pm_fuel_low(400, 1000) && pm_fuel_low(0.4f, 1) && !pm_fuel_low(401, 1000) && !pm_fuel_low(5, 0));
    const float fin[] = {0, 1, 399, 400, 401, 999, 1000, -3};
    const float fout[] = {0, .4f, .4f, .4f, 1, 1, 1, 0};
    for (u32 k = 0; k < sizeof fin / sizeof fin[0]; k++) {
        float f = fin[k], mx = 1000;
        pm_fuel_coarse(&f, &mx);
        CHECK(mx == 1 && f == fout[k]);
        CHECK(pm_fuel_low(f, mx) == (fin[k] <= 400));     /* empty counts as low too; red wins */
    }

    pm_model m = {0};
    m.n = 1; strcpy(m.name, "Tank"); strcpy(m.wname[0], "Gun");
    m.u[0] = unit(10, 10, 600, 1, .4f, -1);
    m.u[0].w[0] = wpn(1, 40, 50, 0, 4, .7f);
    fire(&m.u[0], 0, 17, .4f);
    g_panel_batch = 1;
    pdraw d = {0, 0, 1, 0, 0};
    g_panel_scale = 100; g_pb_n = 0; pd_panel(&d, W/2, H-20, &m);
    CHECK(g_pl_hits.frame[2] - g_pl_hits.frame[0] == 600);
    g_panel_scale = 125; g_pb_n = 0; pd_panel(&d, W/2, H-20, &m);
    CHECK(g_pl_hits.frame[2] - g_pl_hits.frame[0] == 750);
    CHECK(g_pl_hits.frame[3] == H-20);
    CHECK(g_pl_hits.col[0][0] == g_pl_hits.frame[0]);
    CHECK(g_pl_hits.col[0][2] - g_pl_hits.col[0][0] == 247);

    /* Four visible morale quarters, including when suppression has filled three of them. */
    u32 track = (PX_TRACK >> 8) | (PX_TRACK << 24), quarters = 0;
    for (u32 k = 0; k < g_pb_n; k++) {
        const pb_quad *q = &g_pb[k];
        if (q->argb == track && q->y1-q->y0 == 4 && q->x1-q->x0 > 20) quarters++;
    }
    CHECK(quarters == 4);

    /* Simultaneous aim/reload must remain on two independent tracks, regardless of the longer countdown. */
    pl_ctx c = {0}; c.s = c.t = 1;
    c.idx = c.val = pf_pick(10); c.acc = pf_pick(11);
    for (int shot = 0; shot < 2; shot++) for (int longer_aim = 0; longer_aim < 2; longer_aim++) {
        m.u[0].w[0].shot_reload = shot;
        m.u[0].w[0].salvo_left = shot ? 3 : 0;      /* a shot reload only happens with rounds left in the salvo */
        m.u[0].w[0].aim_s = longer_aim ? 9 : 1;
        m.u[0].w[0].reload_s = 3;
        g_pb_n = 0;
        pl_detail(&d, &c, &m, 0, 0, 240, 50);
        u32 bars = 0;
        for (u32 k = 0; k + 1 < g_pb_n; k++) {
            const pb_quad *q = &g_pb[k], *f = q + 1;
            if (q->argb != track || q->y1-q->y0 != 2 || q->x1-q->x0 < 20) continue;
            u32 color = bars == 0 ? GP_TEXT_9 : shot ? GP_TEXT_12 : GP_TEXT_19;
            float p = bars == 0 ? .4f : .7f;
            CHECK(f->argb == ((color >> 8) | (color << 24)));
            CHECK(f->x1 == snap(q->x0 + (q->x1-q->x0)*p));
            bars++;
        }
        CHECK(bars == 2);
        /* The right-hand countdown follows the clock that actually limits the next shot; a shot reload has no
         * countdown, so the slot keeps the rounds left in the salvo. */
        int salvo = shot && !longer_aim;
        u32 timer_col = longer_aim ? GP_TEXT_9 : salvo ? (pl_low(&m.u[0].w[0]) ? PX_AMBER : PX_MUTE) : GP_TEXT_19;
        u32 timer_argb = (timer_col >> 8) | (timer_col << 24), shot_argb = (GP_TEXT_12 >> 8) | (GP_TEXT_12 << 24);
        u32 digits = 0, shot_digits = 0;
        for (u32 k = 0; k < g_pb_n; k++) {
            if (g_pb[k].x0 > 200 && g_pb[k].argb == timer_argb) digits++;
            if (g_pb[k].x0 > 200 && g_pb[k].argb == shot_argb) shot_digits++;
        }
        CHECK(digits > 0);
        CHECK(shot_digits == 0);
    }

    /* Both waits fill the lower track white and replace the numeric tip, preserving the cyan aim track. */
    for (int wait = PM_WAIT_GUID; wait <= PM_WAIT_ALGN; wait++) {
        pm_wpn *w = &m.u[0].w[0];
        w->wait = wait; w->blocked = 0;
        w->aim = .4f; w->aim_s = 9; w->reload = .7f; w->reload_s = 3;
        g_pb_n = 0;
        pl_detail(&d, &c, &m, 0, 0, 240, 50);
        u32 bars = 0, tips = 0;
        for (u32 k = 0; k + 1 < g_pb_n; k++) {
            const pb_quad *q = &g_pb[k], *f = q + 1;
            if (q->argb == track && q->y1-q->y0 == 2 && q->x1-q->x0 > 20) {
                CHECK(f->argb == GP_ARGB(bars ? PX_WAIT : PX_AIM));
                CHECK(f->x1 == (bars ? q->x1 : snap(q->x0 + (q->x1-q->x0)*.4f)));
                bars++;
            }
            if (q->x0 > 200 && q->argb == GP_ARGB(PX_WAIT)) tips++;
        }
        CHECK(bars == 2 && tips > 0);
        int aiming = 1;
        CHECK(pl_next(w, &aiming) == 0 && !aiming);
        w->blocked = PM_BLOCK_MOVING;
        CHECK(pl_wait(w) == PM_WAIT_NONE && !pl_firing(w));
        w->blocked = 0; w->on = 0;
        CHECK(pl_wait(w) == PM_WAIT_NONE);
        w->on = 1;
    }
    m.u[0].w[0].wait = 0;

    /* Preview all states and the highest-priority label per card in mixed stacks, at both display scales. */
    m.n = 2;
    strcpy(m.wname[0], "MAIN GUN"); strcpy(m.wname[1], "ATGM"); strcpy(m.wname[2], "MACHINE GUN");
    for (u32 i = 0; i < m.n; i++) {
        m.u[i] = unit(10, 10, 0, 2, .4f, 1000);
        for (u32 j = 0; j < PM_COLS; j++) {
            m.u[i].w[j] = wpn(1, 20, 40, 2, 3, .5f);
            fire(&m.u[i], j, 65, .6f);
        }
    }
    m.u[0].w[0].wait = PM_WAIT_ALGN;
    m.u[0].w[1].wait = PM_WAIT_GUID;
    m.u[1].w[0].blocked = PM_BLOCK_MOVING;
    m.u[1].w[1].blocked = PM_BLOCK_DISABLED;
    m.u[0].w[2].blocked = PM_BLOCK_STUNNED;
    m.u[1].w[2].blocked = PM_BLOCK_MOVING;
    CHECK(pl_weapon_block(&m, 0) == PM_BLOCK_MOVING);
    CHECK(pl_weapon_block(&m, 1) == PM_BLOCK_DISABLED);
    CHECK(pl_weapon_block(&m, 2) == PM_BLOCK_STUNNED);
    render(1, &m, "build/panel-fire-status-s100.ppm");
    render(1.5f, &m, "build/panel-fire-status-s150.ppm");
    m.enemy = 1;
    CHECK(!pl_weapon_block(&m, 2));
    m.enemy = 0;

    /* Four vehicles need both their bar and time to fit in every chip. Fuel: empty (red dashes), just under and
     * just over the 40 % amber threshold, full. */
    m.n = 4;
    static const float fuel4[4] = {0, 380, 420, 1000};
    for (u32 i = 0; i < m.n; i++) m.u[i] = unit(10, 10, 100 + i*150, 2, .4f, fuel4[i]);
    render(1, &m, "build/panel-four-vehicles-s100.ppm");
    render(1.5f, &m, "build/panel-four-vehicles-s150.ppm");

    /* Fuel crits: increased consumption and a leak turn the rows red, keeping both numbers on the base-rate scale. */
    m.u[2].fuel_crit = 1;
    m.u[3].fuel_crit = 1;
    render(1, &m, "build/panel-fuel-crit-s100.ppm");
    render(1.5f, &m, "build/panel-fuel-crit-s150.ppm");

    /* The same four as enemies, as panel_model.h leaves them: fuel empty / low / low / normal, state-only morale,
     * no autonomy, no veterancy progress. */
    m.enemy = 1;
    for (u32 i = 0; i < m.n; i++) {
        m.u[i] = unit(10, 10, 100 + i*150, 2, .4f, fuel4[i]);
        pm_fuel_coarse(&m.u[i].fuel, &m.u[i].fuel_max);
        m.u[i].supp = -1; m.u[i].xp = -1; m.u[i].autonomy_s = -1;     /* the max (1800 s) stays */
    }
    render(1, &m, "build/panel-enemy-four-s100.ppm");
    render(1.5f, &m, "build/panel-enemy-four-s150.ppm");
#undef CHECK
}

int main(void)
{
    /* The context transform: an identity matrix must leave the vertices unchanged. */
    static const float id[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    pb_quad q = {3, 4, 10, 20, 0x80112233, 0, 0};
    float a[16], b[16];
    u32 ia[6], ib[6];
    pb_write(&q, 1, a, ia, 0, 0, 0);
    pb_write(&q, 1, b, ib, 0, 0, id);
    if (memcmp(a, b, sizeof a)) { printf("FAIL: identity transform changed the vertices\n"); fails++; }

    /* name markup: every #word goes, wherever it is; #command is reported */
    static const struct { const char *in, *out; int cmd; } tags[] = {
        {"PzAufk LEOPARD 2A4 #reco2", "PzAufk LEOPARD 2A4", 0},
        {"#command FUHRUNGSGRUPPE", "FUHRUNGSGRUPPE", 1},
        {"#command BGS #reco2", "BGS", 1},
        {"A #x B", "A B", 0},
        {"M113 A#1", "M113 A#1", 0},
        {"#reco2", "", 0},
    };
    for (u32 i = 0; i < sizeof tags / sizeof tags[0]; i++) {
        char b[64];
        strcpy(b, tags[i].in);
        int cmd = strip_tags(b);
        if (strcmp(b, tags[i].out) || cmd != tags[i].cmd) {
            printf("FAIL: tags '%s' -> '%s' cmd %d\n", tags[i].in, b, cmd); fails++;
        }
    }

    /* tabular digits: a proportional font (a narrow '1' as Bombardier's) gives every digit the widest advance with
     * the glyph centred in it, leaves words alone, follows a font swap, and pf_num of its own result is itself */
    {
        static pf_glyph g[PF_LAST - PF_FIRST + 1];
        const pf_size *src = &pf_sizes[14 - PF_MIN_PX];
        for (int c = PF_FIRST; c <= PF_LAST; c++) g[c - PF_FIRST] = src->g[c - PF_FIRST];
        g['0' - PF_FIRST].adv16 = 7 * 16; g['1' - PF_FIRST].adv16 = 3 * 16 + 6; g['7' - PF_FIRST].adv16 = 6 * 16;
        for (int c = '2'; c <= '9'; c++) if (c != '7') g[c - PF_FIRST].adv16 = 7 * 16;
        pf_size f = *src;
        f.g = g;
        const pf_size *n = pf_num(&f);
        if (wd_text_w(n, "11:11") != wd_text_w(n, "00:00") || wd_text_w(n, "1") != 7 ||
            pf_glyph_for(n, '1')->x != g['1' - PF_FIRST].x + 2 || pf_glyph_for(n, '0')->x != g['0' - PF_FIRST].x ||
            wd_text_w(n, "EMPTY") != wd_text_w(&f, "EMPTY") || pf_num(n) != n) {
            printf("FAIL: tabular digits\n"); fails++;
        }
        static pf_glyph g2[PF_LAST - PF_FIRST + 1];
        for (int c = PF_FIRST; c <= PF_LAST; c++) g2[c - PF_FIRST] = g[c - PF_FIRST];
        g2['0' - PF_FIRST].adv16 = 9 * 16;
        f.g = g2;
        if (wd_text_w(pf_num(&f), "1") != 9) { printf("FAIL: tabular digits after a font swap\n"); fails++; }
    }

    check_indicators();
    check_sim_table();
    samples();

    /* hover: the mouse over the middle weapon button of a single unit */
    {
        pm_model m;
        memset(&m, 0, sizeof m);
        m.n = 1; strcpy(m.name, "AH-1J Cobra"); strcpy(m.wname[0], "M197"); strcpy(m.wname[1], "Hydra 70");
        strcpy(m.wname[2], "FFAR");
        m.u[0] = unit(5.35f, 6, 150, 2, 0.62f, 836);
        m.u[0].w[0] = wpn(1, 512, 750, 32, 160, -1);
        m.u[0].w[1] = wpn(1, 3, 38, 0, 4, 0.55f);
        m.u[0].w[2] = wpn(0, 0, 14, 0, 2, -1);
        g_pl_click.col[1] = 1;
        g_ui_mouse[0] = W / 2; g_ui_mouse[1] = H - 20 - 85; g_ui_mouse_ok = 1;
        render(1.0f, &m, "build/panel-hover-s100.ppm");
        if (!wd_in(g_pl_hits.col[1], g_ui_mouse[0], g_ui_mouse[1])) { printf("FAIL: hover point misses column 2\n"); fails++; }
        g_ui_mouse_ok = 0; g_pl_click.col[1] = 0;

        /* tooltips: each chip readout under the mouse is named */
        static const struct { int k; const char *tip, *out; } tips[] = {
            {PL_TIP_VET, "VETERANCY", "build/panel-tip-vet-s100.ppm"},
            {PL_TIP_HPNUM, "HEALTH", "build/panel-tip-health-s100.ppm"},
            {PL_TIP_HPSEG, "HEALTH", 0},
            {PL_TIP_MORALE, "SUPPRESSION", "build/panel-tip-morale-s100.ppm"},
            {PL_TIP_FUEL, "AUTONOMY", "build/panel-tip-fuel-s100.ppm"},
        };
        m.u[0].has_fuel = 1; m.u[0].fuel = 300; m.u[0].fuel_max = 500; m.u[0].autonomy_s = 200; m.u[0].autonomy_max_s = 333;
        render(1.0f, &m, "build/panel-tip-none-s100.ppm");
        for (u32 t = 0; t < sizeof tips / sizeof tips[0]; t++) {
            const float *r = g_pl_hits.tip[0][tips[t].k];
            float mx = (r[0] + r[2]) / 2, my = (r[1] + r[3]) / 2;
            const char *got = r[2] > r[0] ? pl_tip_text(&m, mx, my) : 0;
            if (!got || strcmp(got, tips[t].tip)) {
                printf("FAIL: tooltip %d is '%s', want '%s'\n", tips[t].k, got ? got : "(none)", tips[t].tip); fails++;
            }
            if (tips[t].out) {
                g_ui_mouse[0] = mx; g_ui_mouse[1] = my; g_ui_mouse_ok = 1;
                render(1.0f, &m, tips[t].out);
                g_ui_mouse_ok = 0;
            }
        }
        if (pl_tip_text(&m, g_pl_hits.name[0] + 2, g_pl_hits.name[1] + 2)) { printf("FAIL: tooltip on the name\n"); fails++; }
    }
    return fails ? 1 : 0;
}
