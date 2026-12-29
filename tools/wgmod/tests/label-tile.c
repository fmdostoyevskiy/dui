/* Host render of the label lock-on tile (src/label_draw.h) in each state, no game needed.
 *
 * The queued quads go through pb_write (the code that fills the game's vertex batch) and are rasterised triangle by
 * triangle at pixel centres, beside a stand-in label plate. Checks the ring's sweep, the locked colours and the halo,
 * then writes build/label-tile.ppm (1x and 2x rows, then the six LabelsSize plates at their real size).
 * Usage: tests/run-label-tile.sh */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

typedef unsigned int u32;
typedef unsigned char u8;
#define THISCALL
typedef void (*fn_void)(void *);
typedef void *(*fn_ptr)(void *);
typedef float (*fn_float)(void *);

#define W 1005
#define H 250
static float fb[H][W][3];

static void blend(int x, int y, u32 argb)
{
    if (x < 0 || y < 0 || x >= W || y >= H) return;
    float a = (argb >> 24) / 255.0f;
    float c[3] = {((argb >> 16) & 255) / 255.0f, ((argb >> 8) & 255) / 255.0f, (argb & 255) / 255.0f};
    for (int k = 0; k < 3; k++) fb[y][x][k] = fb[y][x][k] * (1 - a) + c[k] * a;
}
static void host_fill(void *drawer, void *ctx, const float *r, const u8 *c, int layer)
{
    (void)drawer; (void)ctx; (void)r; (void)c; (void)layer;
}
#define FillRect host_fill
static float snap(float v) { return (float)(int)(v + 0.5f); }
static int heap_ptr(const void *p) { return p != 0; }
#define IMAGE_LO 0x00400000u
#define IMAGE_HI 0x02268000u
static void log_s(const char *s) { fputs(s, stdout); }
static int bytes_match(u32 a, const u8 *e, u32 n) { (void)a; (void)e; (void)n; return 1; }
static void *hook(u32 a, const u8 *e, u32 n, void *to) { (void)a; (void)e; (void)n; (void)to; return 0; }
static void QueryPerformanceCounter(long long *t) { *t = 0; }
static void QueryPerformanceFrequency(long long *t) { *t = 1; }
#define WINAPI
typedef void *HANDLE;
static HANDLE GetModuleHandleA(const char *n) { (void)n; return 0; }
static void *GetProcAddress(HANDLE h, const char *n) { (void)h; (void)n; return 0; }
static int g_panel_redraw = 1;
static int g_panel_batch = 1;
#define PANEL_NO_GAME
static int g_panel_detail_always;
static u32 g_panel_scale = 100;
#define PB_SPILL(d) 0

#define WG_HOST_NOGUARD   /* guards run their body once: the asm is i386 (tests/crash-log.c covers it) */
#include "../src/fault_guard.h"
#include "../src/panel.h"
#include "../src/label_draw.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static float edge(const float *a, const float *b, float px, float py)
{
    return (b[0] - a[0]) * (py - a[1]) - (b[1] - a[1]) * (px - a[0]);
}
static void tri(const float *a, const float *b, const float *c, u32 argb, int closed)
{
    float x0 = a[0], x1 = a[0], y0 = a[1], y1 = a[1];
    const float *p[2] = {b, c};
    for (int i = 0; i < 2; i++) {
        if (p[i][0] < x0) x0 = p[i][0];
        if (p[i][0] > x1) x1 = p[i][0];
        if (p[i][1] < y0) y0 = p[i][1];
        if (p[i][1] > y1) y1 = p[i][1];
    }
    for (int y = (int)y0; y <= (int)y1; y++)
        for (int x = (int)x0; x <= (int)x1; x++) {
            float px = x + 0.5f, py = y + 0.5f;
            float e0 = edge(a, b, px, py), e1 = edge(b, c, px, py), e2 = edge(c, a, px, py);
            /* a pixel centre on a quad's diagonal belongs to its first triangle only */
            if (closed ? (e0 >= 0 && e1 >= 0 && e2 >= 0) || (e0 <= 0 && e1 <= 0 && e2 <= 0)
                       : (e0 > 0 && e1 > 0 && e2 > 0) || (e0 < 0 && e1 < 0 && e2 < 0))
                blend(x, y, argb);
        }
}
static void flush(void)
{
    u32 n = g_pb_n;
    float *v = malloc(16 * 4 * n + 16);
    u32 *idx = malloc(4 * 6 * n + 4);
    pb_write(g_pb, n, v, idx, 0, 0, 0);
    for (u32 k = 0; k < n; k++) {
        const u32 *t = idx + 6 * k;
        u32 argb = ((u32 *)(v + 4 * t[0]))[3];
        tri(v + 4 * t[0], v + 4 * t[1], v + 4 * t[2], argb, 1);
        tri(v + 4 * t[3], v + 4 * t[4], v + 4 * t[5], argb, 0);
    }
    free(v); free(idx);
    g_pb_n = 0;
}

static void fill(float x0, float y0, float x1, float y1, u32 rgb)
{
    for (int y = (int)y0; y < (int)y1; y++) for (int x = (int)x0; x < (int)x1; x++) blend(x, y, 0xFF000000u | rgb);
}

/* A stand-in plate (34 design px tall) with the tile slot left of it, as labels.h places it. */
static void label(float px, float py, float u, float p, int firing, int dimmed, float *tile)
{
    float h = snap(34 * u), w = snap(40 * u);
    fill(px, py, px + w, py + h, 0x6A7A88);
    fill(px + 1, py + 1, px + w - 1, py + h - 1, 0x28364A);
    float sz, gap;
    lr_tile_slot(h, 1, &sz, &gap);
    float x1 = snap(px - gap), y0 = snap(py + (h - sz) / 2);
    tile[0] = x1 - sz; tile[1] = y0; tile[2] = sz;
    if (p < 0) return;
    pdraw d = {0, 0, 1, 0, 0};
    lr_lock_tile(&d, x1 - sz, y0, sz, p, firing, dimmed, u);
    flush();
}

/* ---- lock-on tile state: a turret replayed the way the sim runs it ----
 * Sim ticks every 0.2 s; the UI draws every 16 ms and sees the record of the last tick, its clock running on between
 * ticks (sim_now). The turret: idle (1) -> aiming (2, clock start..end) -> aimed (3) once now + 0.18 > end, and it
 * fires on that tick (0xD8DD8D, 0xD8DF29). */
typedef struct {
    u32 target;
    int state, rounds, rec;
    float aim0, aim1;
} sim_tur;

static lr_aim_mem g_m;
static lr_aim_out g_o;
static sim_tur g_t;
static float g_t_ms;   /* frame clock, ms */

/* Draw frames until sim time `until` (s). */
static void frames(float until)
{
    for (; g_t_ms < until * 1000; g_t_ms += 16) {
        lr_aim_in in;
        memset(&in, 0, sizeof in);
        in.now = g_t_ms / 1000;
        in.ms = (u32)g_t_ms;
        in.rec = g_t.rec;
        in.target = g_t.target; in.turret = 0x1000; in.tstate = g_t.state; in.rounds = g_t.rounds;
        in.aim_start = g_t.aim0; in.aim_end = g_t.aim1;
        g_o = lr_aim_step(&g_m, &in);
    }
}
static int near(float a, float b, float e) { return fabsf(a - b) <= e; }

static void state_tests(void)
{
    /* Bug 1: a 0.95 s aim from t = 0. The sim calls it done on the 0.8 s tick (0.98 > 0.95) and fires right away;
     * the ring keeps running smoothly to 0.95 s and the shot's flash waits for it. */
    memset(&g_m, 0, sizeof g_m); g_t_ms = 0;
    g_t = (sim_tur){7, 2, 30, 1, 0, 0.95f};
    frames(0.5f);
    CHECK(near(g_o.p, 0.5f / 0.95f, 0.03f) && !g_o.flashing);
    frames(0.8f);
    g_t.state = 3; g_t.rounds = 29;                      /* aimed and fired on the 0.8 s tick */
    frames(0.9f);
    CHECK(g_o.p < 1 && g_o.p > 0.9f && !g_o.flashing);   /* still aiming on screen */
    frames(0.97f);
    CHECK(g_o.p == 1 && g_o.flashing);                    /* ring done: locked, the held shot flashes */

    /* Bug 2: the first shot flashes for a phase, then the tile is dimmed until the next shot (3-round salvo, 1.5 s
     * between shots, the turret stays aimed). */
    frames(1.30f);
    CHECK(g_o.p == 1 && g_o.flashing);
    frames(1.45f);
    CHECK(!g_o.flashing && g_o.dimmed);
    frames(2.3f);
    CHECK(!g_o.flashing && g_o.dimmed);
    g_t.rounds = 28;                                      /* second shot */
    frames(2.35f);
    CHECK(g_o.flashing);
    frames(3.8f);
    g_t.rounds = 27;                                      /* third: the salvo is spent, 5 s salvo reload */
    /* Bug 3: the turret drops to state 1 and re-aims the same target, and the game's own ring dips meanwhile: not a
     * new target. The reload isn't shown: the tile stays locked and dimmed until the next shot. */
    g_t.state = 1;
    frames(4.2f);
    CHECK(g_o.p == 1 && g_o.flashing);                    /* the last shot's flash finishes first */
    g_t.state = 2; g_t.aim0 = 4.2f; g_t.aim1 = 5.2f;
    frames(6.3f);
    CHECK(g_o.p == 1 && !g_o.flashing && g_o.dimmed);
    g_t.state = 3;
    frames(9.2f);
    CHECK(g_o.p == 1 && !g_o.flashing && g_o.dimmed);
    g_t.rounds = 26;
    frames(9.25f);
    CHECK(g_o.flashing);
    frames(12.5f);

    /* A new target starts over: the ring follows the new aim. */
    g_t.target = 8; g_t.state = 2; g_t.aim0 = 12.6f; g_t.aim1 = 13.6f;
    frames(13.1f);
    CHECK(near(g_o.p, 0.5f, 0.03f) && !g_o.flashing && !g_o.dimmed);
    /* Nothing engaged, then the same handle again: also a new aim. */
    g_t.rec = 0;
    frames(13.3f);
    g_t.rec = 1; g_t.aim0 = 13.3f; g_t.aim1 = 14.3f;
    frames(13.8f);
    CHECK(near(g_o.p, 0.5f, 0.03f));

    /* Without a sim record: the game's aim value, as before (only used if the hooks are off). */
    memset(&g_m, 0, sizeof g_m);
    lr_aim_in in;
    memset(&in, 0, sizeof in);
    in.aim = 0.4f;
    g_o = lr_aim_step(&g_m, &in);
    CHECK(near(g_o.p, 0.4f, 1e-6f));
    in.aim = 1; in.ms = 100; in.ammo_drop = 1;
    g_o = lr_aim_step(&g_m, &in);
    CHECK(g_o.p == 1 && g_o.flashing);
}

static float lum(int x, int y) { return (fb[y][x][0] + fb[y][x][1] + fb[y][x][2]) / 3; }

int main(void)
{
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { fb[y][x][0] = .29f; fb[y][x][1] = .325f; fb[y][x][2] = .196f; }

    /* sincos against known angles */
    float s, c;
    lr_sincos(0.125f, &s, &c);  CHECK(s > 0.7070f && s < 0.7072f && c > 0.7070f && c < 0.7072f);
    lr_sincos(0.3f, &s, &c);    CHECK(s > 0.9510f && s < 0.9512f && c > -0.3091f && c < -0.3089f);   /* 108 deg */
    lr_sincos(1.0f, &s, &c);    CHECK(s > -0.0001f && s < 0.0001f && c > 0.9999f);

    /* the pulse: 0.4 s flash / 0.4 s dim while firing; a flash in progress finishes when firing stops */
    {
        lr_pulse q = {0, 0, 0};
        CHECK(!lr_pulse_update(&q, 1000, 0));
        CHECK(lr_pulse_update(&q, 1000, 1) && lr_pulse_update(&q, 1399, 1));
        CHECK(!lr_pulse_update(&q, 1400, 1) && !lr_pulse_update(&q, 1799, 1));
        CHECK(lr_pulse_update(&q, 1800, 1));
        CHECK(lr_pulse_update(&q, 2100, 0) && !lr_pulse_update(&q, 2200, 0));   /* stopped mid-flash: ends at 2200 */
        CHECK(lr_pulse_update(&q, 5000, 1) && lr_pulse_update(&q, 5000, 0));   /* a lone shot gets a whole flash */
        CHECK(lr_pulse_update(&q, 5399, 0) && !lr_pulse_update(&q, 5400, 0));
        CHECK(!lr_pulse_update(&q, 5600, 0));                                   /* stopped in a dim phase: stays dim */
        /* 25 days after the system started the clock passes 2^31: a label that never fired does not flash. */
        lr_pulse old = {0, 0, 0};
        CHECK(!lr_pulse_update(&old, 0x90000000u, 0));
        CHECK(lr_pulse_update(&old, 0x90000000u, 1) && lr_pulse_update(&old, 0x90000001u, 0));
        CHECK(!lr_pulse_update(&old, 0x90000200u, 0) && !lr_pulse_update(&old, 0x20000000u, 0));
    }

    state_tests();

    /* plate snapping: a plate sliding across sub-pixel positions keeps its pixel width, ring band widths and inner
     * span, with pixel centres at n + 0.5 (this rasteriser) or at n (D3D9) */
    for (int conv = 0; conv < 2; conv++) {
        float c = conv ? 0 : 0.5f;
        int w0 = -1, band0 = -1;
        for (int i = 0; i < 40; i++) {
            float raw[4] = {100.03f + i * 0.0731f, 50.11f - i * 0.047f, 181.4f + i * 0.0731f, 75.62f - i * 0.047f}, r[4];
            lr_plate_snap(raw, r);
            CHECK(fabsf(r[0] - raw[0]) <= 0.5f && fabsf(r[1] - raw[1]) <= 0.5f);
            float t = lr_px(3 * lr_unit(r[3] - r[1]));
            /* pixels whose centre lies in [a, b) */
            #define COVER(a, b) ((int)ceilf((b) - c) - (int)ceilf((a) - c))
            int w = COVER(r[0], r[2]), h = COVER(r[1], r[3]);
            int band = COVER(r[0], r[0] + t) + COVER(r[2] - t, r[2]) + COVER(r[1], r[1] + t) + COVER(r[3] - t, r[3]);
            #undef COVER
            CHECK(w == 81 && h == 26);
            if (w0 < 0) { w0 = w; band0 = band; }
            CHECK(w == w0 && band == band0);
        }
    }

    /* the tile's slot on the game's plates, factor * (26 + margin): the design from the default size up; below it a
     * larger share of the plate, closer, never taller than the plate nor closer than the flash halo */
    {
        static const float f[6] = {0.8f, 0.9f, 1, 1.15f, 1.3f, 1.5f};
        for (int m = 6; m <= 16; m += 2) for (float hud = 1; hud < 2.1f; hud += 0.5f) {
            float last = 0, last_gap = 0;
            for (int i = 0; i < 6; i++) {
                float h = f[i] * (26 + m) * hud, u = lr_unit(h), sz, gap;
                lr_tile_slot(h, hud, &sz, &gap);
                CHECK(sz >= last && gap >= last_gap && sz < h && gap >= lr_px(2 * u));
                CHECK(sz >= lr_px(17 * u) && gap <= 4 * u + 0.01f);
                if (h >= LR_PLATE_DEFAULT * hud) CHECK(sz == lr_px(17 * u) && gap == 4 * u);
                last = sz; last_gap = gap;
                if (m == 12 && hud == 1) {
                    printf("label size %d: plate %.1f tile %.0f (was %.0f) gap %.1f (was %.1f)\n", i, h, sz, lr_px(17 * u), gap, 4 * u);
                    float t[3];
                    label(40 + i * 110, 175, h / 34, 0.35f, 0, 0, t);
                }
            }
        }
    }

    static const struct { float p; int firing, dimmed; } st[] = {
        {-1, 0, 0}, {0, 0, 0}, {0.35f, 0, 0}, {0.8f, 0, 0}, {1, 1, 0}, {1, 0, 1}, {1, 0, 0}};
    int n = sizeof st / sizeof *st;
    float t1[7][3], t2[7][3];
    for (int i = 0; i < n; i++) {
        label(40 + i * 135, 20, 1, st[i].p, st[i].firing, st[i].dimmed, t1[i]);
        label(40 + i * 135, 80, 2, st[i].p, st[i].firing, st[i].dimmed, t2[i]);
    }

    /* never aimed: nothing in the slot */
    for (int y = 0; y < (int)t1[0][2]; y++) for (int x = 0; x < (int)t1[0][2]; x++)
        CHECK(fabsf(lum((int)t1[0][0] + x, (int)t1[0][1] + y) - (.29f + .325f + .196f) / 3) < 1e-4f);
    /* 35 %: at 2x the ring is white at 3 o'clock (90 deg), dim track at 9 o'clock (270 deg) */
    {
        float *t = t2[2], cx = t[0] + t[2] / 2, cy = t[1] + t[2] / 2, r = 7 * t[2] * 13.5f / 17 / 24;
        CHECK(lum((int)(cx + r), (int)cy) > 0.95f);
        float l = lum((int)(cx - r), (int)cy);
        CHECK(l > 0.2f && l < 0.5f);
        CHECK(lum((int)(cx + 2), (int)(cy + 2)) < 0.15f);   /* no dot */
    }
    /* locked: white tile, dark dot in the centre */
    {
        float *t = t2[6], cx = t[0] + t[2] / 2, cy = t[1] + t[2] / 2;
        CHECK(lum((int)t[0] + 2, (int)t[1] + 2) > 0.98f);
        CHECK(lum((int)cx, (int)cy) < 0.25f);
        /* dimmed: same tile at 45 % over the backdrop, darker than locked */
        float *dm = t2[5];
        float ld = lum((int)dm[0] + 2, (int)dm[1] + 2);
        CHECK(ld > 0.45f && ld < 0.75f);
        /* firing: halo 2 design px (4 px at 2x) outside the tile */
        float *f = t2[4];
        CHECK(lum((int)f[0] - 2, (int)(f[1] + f[2] / 2)) > 0.5f);
        CHECK(fabsf(lum((int)f[0] - 6, (int)(f[1] + f[2] / 2)) - (.29f + .325f + .196f) / 3) < 1e-4f);
    }

    FILE *o = fopen("build/label-tile.ppm", "wb");
    fprintf(o, "P6 %d %d 255\n", W, H);
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++)
        for (int k = 0; k < 3; k++) fputc((int)(fb[y][x][k] * 255 + 0.5f), o);
    fclose(o);
    printf("label tile: states (full aim, first shot, salvo re-aim, new target) and never / 0 / 35 %% / 80 %% / flash / held / locked at 1x and 2x -> build/label-tile.ppm: %s\n",
           fails ? "FAIL" : "pass");
    return fails != 0;
}
