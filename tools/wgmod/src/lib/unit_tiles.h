/* ------------------------------------------------------------------------------------------------ */
#ifndef WGMOD_UNIT_TILES_H
#define WGMOD_UNIT_TILES_H

#include "lib/draw.h"

/* A unit's status tiles and lock-on tile: pure drawing (no game memory)                             */
/*
 * The battlefield labels' redesign, shared with the selection panel. Everything here only queues shapes on a pdraw (draw.h), so the host test (tests/label-tile.c) renders it with the
 * same code the game runs. labels.h reads the label and calls these.
 */

static float ut_unit(float plate_h)   /* mockup pixels -> screen pixels: the mockup plate is 34 px at 1x */
{
    float u = plate_h / 34.0f;
    return u < 0.5f ? 0.5f : u > 4 ? 4 : u;
}
static float ut_px(float v) { float r = snap(v); return r < 1 ? 1 : r; }

/* The lock-on tile's side and its gap to the plate, for a plate plate_h tall at HUD scale s. The design is 17 px and
 * 4 px at the plate's scale, which reads well from the default label size up (LabelsSize 3, LabelsVerticalMargin 3:
 * 1.15 * (26 + 12) = 43.7 px). On smaller plates the tile shrinks half as fast as the plate, as vanilla's own aiming
 * icon keeps its size and sits 1 px off, and the gap closes faster than the plate, down to the flash halo's width. */
#define UT_PLATE_DEFAULT 43.7f
static void ut_tile_slot(float plate_h, float s, float *side, float *gap)
{
    float u = ut_unit(plate_h), u0 = ut_unit(UT_PLATE_DEFAULT * s), halo = ut_px(2 * u);
    *side = ut_px(17 * (u < u0 ? (u + u0) / 2 : u));
    *gap = 4 * u;
    if (u < u0) *gap *= (u / u0) * (u / u0);
    if (*gap < halo) *gap = halo;
}
static u32 ut_fade(u32 rgba, float f) { return (rgba & ~0xFFu) | (u32)((rgba & 0xFF) * f + 0.5f); }

/* The plate rectangle on the pixel grid. Labels sit at fractional screen positions, so each edge of the plate (and
 * of the morale ring drawn on it) rounds to its own pixel: as a unit moves, the plate and ring grow and shrink by a
 * pixel on alternate sides. Here the size is whole pixels and each corner lands a quarter pixel past a pixel
 * boundary, clear of the pixel centres whether the rasteriser puts them at n or at n + 0.5, so every edge covers the
 * same pixels each frame and the plate moves in whole-pixel steps. The corner moves by at most half a pixel. */
static float ut_floor(float v) { float i = (float)(int)v; return i > v ? i - 1 : i; }
static void ut_plate_snap(const float *r, float *o)
{
    float x = ut_floor(r[0] + 0.25f) + 0.25f, y = ut_floor(r[1] + 0.25f) + 0.25f;
    float w = (float)(int)(r[2] - r[0] + 0.5f), h = (float)(int)(r[3] - r[1] + 0.5f);
    o[0] = x; o[1] = y; o[2] = x + w; o[3] = y + h;
}

/* A trapezoid: x0..x1 along the bottom (y1), the top corners shifted by t0 / t1. Batched only; the FillRect path draws
 * the bottom rectangle. */
static void ut_quad(pdraw *d, float x0, float y0, float x1, float y1, float t0, float t1, u32 rgba)
{
    if (!g_panel_batch || (t0 == 0 && t1 == 0)) { pd_rect(d, x0, y0, x1, y1, rgba); return; }
    if (!(rgba & 0xFF) || y1 <= y0 || x1 < x0 || x1 + t1 < x0 + t0 || (x1 <= x0 && x1 + t1 <= x0 + t0)) return;
    if (g_pb_n >= PB_MAX && !PB_SPILL(d)) { g_pb_dropped++; return; }
    pb_quad *q = &g_pb[g_pb_n++];
    q->x0 = x0; q->y0 = y0; q->x1 = x1; q->y1 = y1; q->t0 = t0; q->t1 = t1;
    q->argb = (rgba >> 8) | (rgba << 24);
    d->rects++;
}

/* A convex polygon (n <= 8 points, either winding) as trapezoids, one per band between its corners' heights. */
static void ut_convex(pdraw *d, const float (*p)[2], int n, u32 rgba)
{
    float ys[8];
    int m = 0;
    if (n > 8) n = 8;
    for (int i = 0; i < n; i++) {   /* the corners' distinct heights, sorted */
        float y = p[i][1];
        int j = 0, dup = 0;
        for (; j < m; j++) if (ys[j] == y) dup = 1;
        if (dup) continue;
        for (j = m++; j > 0 && ys[j - 1] > y; j--) ys[j] = ys[j - 1];
        ys[j] = y;
    }
    for (int s = 0; s + 1 < m; s++) {
        float ya = ys[s], yb = ys[s + 1], la = 1e30f, ra = -1e30f, lb = 1e30f, rb = -1e30f;
        for (int i = 0; i < n; i++) {   /* the edges spanning the band give its left and right sides */
            const float *a = p[i], *b = p[(i + 1) % n];
            if (a[1] > b[1]) { const float *t = a; a = b; b = t; }
            if (!(a[1] <= ya && b[1] >= yb && b[1] > a[1])) continue;
            float k = (b[0] - a[0]) / (b[1] - a[1]), xa = a[0] + (ya - a[1]) * k, xb = a[0] + (yb - a[1]) * k;
            if (xa + xb < la + lb) { la = xa; lb = xb; }
            if (xa + xb > ra + rb) { ra = xa; rb = xb; }
        }
        if (!(ra > -1e29f)) continue;
        ut_quad(d, lb, ya, rb, yb, la - lb, ra - rb, rgba);
    }
}

/* sin and cos of t turns, t in 0..1 (no libm in the DLL): a 15-degree table turned by the rest. */
static void ut_sincos(float t, float *s, float *c)
{
    static const float tab[24][2] = {   /* {sin, cos} of 15 * k degrees */
        {0, 1}, {0.258819f, 0.965926f}, {0.5f, 0.866025f}, {0.707107f, 0.707107f}, {0.866025f, 0.5f},
        {0.965926f, 0.258819f}, {1, 0}, {0.965926f, -0.258819f}, {0.866025f, -0.5f}, {0.707107f, -0.707107f},
        {0.5f, -0.866025f}, {0.258819f, -0.965926f}, {0, -1}, {-0.258819f, -0.965926f}, {-0.5f, -0.866025f},
        {-0.707107f, -0.707107f}, {-0.866025f, -0.5f}, {-0.965926f, -0.258819f}, {-1, 0}, {-0.965926f, 0.258819f},
        {-0.866025f, 0.5f}, {-0.707107f, 0.707107f}, {-0.5f, 0.866025f}, {-0.258819f, 0.965926f}};
    float x = t * 24;
    int k = (int)x;
    if (k < 0) k = 0;
    if (k > 23) k = 23;
    float r = (x - k) * 0.2617994f, r2 = r * r, sr = r - r * r2 / 6, cr = 1 - r2 / 2 + r2 * r2 / 24;
    *s = tab[k][0] * cr + tab[k][1] * sr;
    *c = tab[k][1] * cr - tab[k][0] * sr;
}

/* The part of a ring (radii ri..ro) from a to b turns, clockwise from 12 o'clock. */
#define UT_ARC_STEPS 24
static void ut_arc(pdraw *d, float cx, float cy, float ri, float ro, float a, float b, u32 rgba)
{
    if (!(b > a)) return;
    int n = (int)((b - a) * UT_ARC_STEPS + 0.999f);
    if (n < 1) n = 1;
    float s0, c0;
    ut_sincos(a, &s0, &c0);
    for (int i = 1; i <= n; i++) {
        float s1, c1;
        ut_sincos(a + (b - a) * i / n, &s1, &c1);
        float q[4][2] = {{cx + ro * s0, cy - ro * c0}, {cx + ro * s1, cy - ro * c1},
                         {cx + ri * s1, cy - ri * c1}, {cx + ri * s0, cy - ri * c0}};
        ut_convex(d, q, 4, rgba);
        s0 = s1; c0 = c1;
    }
}

/* ---- status tiles: labels.h (below 25 %, refilling) and the selection panel (selection_layout.h) ---- */

typedef struct { float x0, y0, x1, y1, t0, t1; } ut_part;   /* 24-unit glyph grid, as the spec's SVGs */
typedef struct { u32 n; ut_part p[6]; } ut_glyph;
static const ut_glyph ut_glyphs[7] = {
    {3, {{5, 13, 19, 21, 0, 0}, {5, 8, 19, 13, 0, -5}, {7, 4, 12, 6.6f, 0, 0}}},                    /* 0 fuel: jerrycan */
    {2, {{10, 3.5f, 14, 20.5f, 0, 0}, {3.5f, 10, 20.5f, 14, 0, 0}}},                                /* 1 repair: plus */
    {0, {{0}}},                                                                                     /* 2 panic: never a tile */
    {6, {{5, 9, 8.5f, 20, 0, 0}, {5, 7, 8.5f, 9, 1, -1}, {10.2f, 9, 13.7f, 20, 0, 0},               /* 3 bullets */
         {10.2f, 7, 13.7f, 9, 1, -1}, {15.4f, 9, 18.9f, 20, 0, 0}, {15.4f, 7, 18.9f, 9, 1, -1}}},
    {3, {{10.5f, 3, 13.5f, 7, 1.5f, -1.5f}, {10.5f, 7, 13.5f, 18, 0, 0}, {7, 15, 17, 20, 3.5f, -3.5f}}}, /* 4 missile */
    {2, {{9, 4, 15, 10, 3, -3}, {9, 10, 15, 21, 0, 0}}},                                            /* 5 shell */
    {2, {{4, 6, 20, 9, 0, 0}, {5, 10, 19, 20, 0, 0}}},                                              /* 6 supply: crate */
};

static void ut_tile(pdraw *d, float x, float y, float sz, u32 index, int refill)
{
    pd_rect(d, x, y, x + sz, y + sz, GP_BLOCK_22);
    pd_rect(d, x + 1, y + 1, x + sz - 1, y + sz - 1, refill ? GP_BLOCK_30 : GP_TEXT_8);
    const ut_glyph *g = &ut_glyphs[index];
    float gs = sz * 0.7f / 24, gx = x + (sz - 24 * gs) / 2, gy = y + (sz - 24 * gs) / 2;
    for (u32 i = 0; i < g->n; i++) {
        const ut_part *p = &g->p[i];
        ut_quad(d, gx + p->x0 * gs, gy + p->y0 * gs, gx + p->x1 * gs, gy + p->y1 * gs, p->t0 * gs, p->t1 * gs, GP_BLOCK_22);
    }
}

/* ---- lock-on tile ---- */

/* The user's "Lock-on tile" design (label-notes.md "Redesign"). Timing: one phase is 0.4 s (picked on the design's
 * test bench). A shot flashes for one phase; continuous fire blinks flash / dim one phase each. */
#define UT_PHASE_MS     400
#define UT_FIRING_MS    (2 * UT_PHASE_MS)   /* a shot keeps the unit "firing" for one blink period */
#define UT_HELD_OPACITY 0.45f

/* The design's createFirePulse: while firing, flash for a phase, dim for a phase, repeat, starting with a flash. The
 * wave runs on its own clock, not the shots'. When firing stops, a flash in progress finishes and no new one starts. */
typedef struct { u32 start, flash_end; u8 on; } ut_pulse;
static int ut_pulse_update(ut_pulse *p, u32 now_ms, int firing)
{
    if (!firing) {
        p->on = 0;
        /* 0: no flash. An ended one is forgotten, or the clock's wrap would bring it back after 25 days. */
        if (p->flash_end && (int)(p->flash_end - now_ms) <= 0) p->flash_end = 0;
        return p->flash_end != 0;
    }
    if (!p->on) { p->on = 1; p->start = now_ms; }
    u32 phase = (now_ms - p->start) / UT_PHASE_MS;
    if (phase & 1) return 0;
    p->flash_end = p->start + (phase + 1) * UT_PHASE_MS;
    return 1;
}

/* One layer of the tile at opacity op. The glyph is the design's 24-unit SVG
 * (ring r 7 / stroke 2.4, four ticks, dot r 2), 13.5 of the tile's 17. Mockup colours map to the palette:
 * #141618 -> GP_BLOCK_10, border #A3B7C0 -> GP_TEXT_4, white -> GP_BLOCK_2 / GP_LINE_1, track white 28 % ->
 * GP_BLOCK_21. */
static void ut_tile_layer(pdraw *d, float x0, float y0, float sz, float p, float op)
{
    int locked = p >= 1;
    float x1 = x0 + sz, y1 = y0 + sz;
    u32 ink = ut_fade(locked ? GP_BLOCK_10 : GP_LINE_1, op), edge = ut_fade(locked ? GP_BLOCK_2 : GP_TEXT_4, op);
    pd_rect(d, x0, y0, x1, y0 + 1, edge);
    pd_rect(d, x0, y1 - 1, x1, y1, edge);
    pd_rect(d, x0, y0 + 1, x0 + 1, y1 - 1, edge);
    pd_rect(d, x1 - 1, y0 + 1, x1, y1 - 1, edge);
    pd_rect(d, x0 + 1, y0 + 1, x1 - 1, y1 - 1, ut_fade(locked ? GP_BLOCK_2 : GP_BLOCK_10, op));

    float g = sz * 13.5f / 17 / 24, cx = x0 + sz / 2, cy = y0 + sz / 2;   /* g: screen px per glyph unit */
    float ro = 8.2f * g, ri = 5.8f * g;
    if (!locked) ut_arc(d, cx, cy, ri, ro, p, 1, ut_fade(GP_BLOCK_21, op));
    ut_arc(d, cx, cy, ri, ro, 0, p, ink);

    /* Ticks: M12 1.5V5 M12 19V22.5 M1.5 12H5 M19 12H22.5, stroke 1.8, on whole pixels. */
    float w = ut_px(1.8f * g), a = snap(cx - w / 2), b = snap(cy - w / 2);
    float n0 = snap(cy - 10.5f * g), n1 = snap(cy - 7 * g), f0 = snap(cy + 7 * g), f1 = snap(cy + 10.5f * g);
    float e0 = snap(cx - 10.5f * g), e1 = snap(cx - 7 * g), r0 = snap(cx + 7 * g), r1 = snap(cx + 10.5f * g);
    if (n1 <= n0) n1 = n0 + 1;
    if (f1 <= f0) f1 = f0 + 1;
    if (e1 <= e0) e1 = e0 + 1;
    if (r1 <= r0) r1 = r0 + 1;
    pd_rect(d, a, n0, a + w, n1, ink);
    pd_rect(d, a, f0, a + w, f1, ink);
    pd_rect(d, e0, b, e1, b + w, ink);
    pd_rect(d, r0, b, r1, b + w, ink);
    if (locked) {   /* centre dot, an octagon */
        float o[8][2];
        for (int i = 0; i < 8; i++) {
            ut_sincos(i / 8.0f, &o[i][0], &o[i][1]);
            o[i][0] = cx + 2 * g * o[i][0]; o[i][1] = cy - 2 * g * o[i][1];
        }
        ut_convex(d, o, 8, ink);
    }
}

/* The tile, side sz, at x0,y0. p = aim progress 0..1 (1 = locked: white tile, dark glyph, centre dot).
 * flashing: full opacity and a halo 2 design px outside the tile (white 55 % -> GP_LINE_8); it overrides the rest.
 * dimmed (locked only): 45 % opacity. */
static void ut_lock_tile(pdraw *d, float x0, float y0, float sz, float p, int flashing, int dimmed, float u)
{
    if (!(p >= 0)) p = 0;
    if (p > 1) p = 1;
    int locked = p >= 1;
    if (flashing && locked) {
        float h = ut_px(2 * u);
        pd_frame(d, x0 - h, y0 - h, x0 + sz + h, y0 + sz + h, h, GP_LINE_8);
        ut_tile_layer(d, x0, y0, sz, p, 1);
        return;
    }
    ut_tile_layer(d, x0, y0, sz, p, locked && dimmed ? UT_HELD_OPACITY : 1);
}

/* ---- lock-on tile state (pure: labels.h fills the input from the label and its sim record) ---- */

#define UT_NO_TARGET 0xFFFFFFFFu

/* One frame of one label. With a sim record (rec), everything comes from the turret the game's label shows (the first
 * engaged one): its target handle, its aim clock and the rounds left in its weapons' stocks. Without one, only the game's own aim value and the label's ammo fractions. */
typedef struct {
    float now;              /* sim time (sim_now), < 0 unknown */
    u32 ms;                 /* real time */
    int rec;                /* a fresh sim record with an engaged turret */
    u32 target, turret;     /* rec: the turret's target handle (T+0x120) and the turret itself */
    int tstate;             /* rec: turret state T+0x84: 0/1 idle, 2 aiming, 3..6 aimed */
    float aim_start, aim_end;   /* rec: the aim clock T+0x2C / T+0x28 */
    int rounds;             /* rec: rounds in the turret's stocks (reserve + loaded), < 0 unknown */
    float aim;              /* no rec: the game's aim progress 0..1 */
    int ammo_drop;          /* no rec: one of the label's ammo fractions went down */
} ut_aim_in;

#define UT_SHOT_WAIT_MS 300   /* longest a shot waits for the aim ring: 0.18 s early plus a frame or two */

typedef struct {
    u8 init, locked, shot, fired, pending;
    u32 pending_ms;      /* a shot seen before the ring finished */
    u32 target, turret;
    int rounds;
    u32 shot_ms;
    ut_pulse pulse;
} ut_aim_mem;

typedef struct { float p; int flashing, dimmed, shot; } ut_aim_out;

/* Aim progress from the turret's own clock, smooth between the sim's 0.2 s ticks. The sim calls the aim done once
 * now + 0.18 s passes its end (0xD8DD8D, so it lands on a tick), up to 0.18 s early; the ring runs to the real end. */
static float ut_aim_clock(const ut_aim_in *in)
{
    if (in->tstate < 2 || in->tstate > 6) return 0;
    float a = in->aim_start, b = in->aim_end;
    if (!(b > a && b - a < 600) || in->now < 0) return 1;   /* no clock: the game shows these as done */
    float p = (in->now - a) / (b - a);
    return p < 0 ? 0 : p > 1 ? 1 : p;
}

/* The user's sequence: aiming fills the ring; locked, it is white; the first shot flashes for a phase; continued fire
 * blinks flash / dim; after the first shot it is dimmed between shots (the salvo reload is not shown: the user
 * dropped it as too noisy, 2026-11-18). Only a new target (handle) starts over:
 * the turret re-aims the same target after every salvo (a spent salvo sends it back to state 1 at 0xD8B3E0), and the
 * game's own ring (min of aim and reload, 0x11CC07C) runs through every reload; neither is a new target. */
static ut_aim_out ut_aim_step(ut_aim_mem *s, const ut_aim_in *in)
{
    ut_aim_out o = {0, 0, 0, 0};
    u32 tgt = in->rec ? in->target : UT_NO_TARGET;
    if (!s->init || tgt != s->target) {
        memset(s, 0, sizeof *s);
        s->init = 1;
        s->target = tgt;
        s->turret = in->turret;
        s->rounds = in->rec ? in->rounds : -1;
    }

    int shot;
    if (in->rec) {
        /* a shot: the turret's rounds went down (a guided missile counts at launch, 0xD9AE70); another turret or a
         * resupply just moves the baseline */
        shot = in->turret == s->turret && in->rounds >= 0 && s->rounds >= 0 && in->rounds < s->rounds;
        s->turret = in->turret;
        s->rounds = in->rounds;
    } else {
        shot = in->ammo_drop;
    }

    float p;
    if (in->rec) {
        /* The sim fires on the tick it calls the aim done (0xD8DF29 right after the state machine), up to 0.18 s
         * before the aim's end: such a shot waits for the ring, at most UT_SHOT_WAIT_MS. */
        p = s->locked ? 1 : ut_aim_clock(in);
        if (!s->locked && shot) { s->pending = 1; s->pending_ms = in->ms; shot = 0; }
        if (p >= 1 || (s->pending && in->ms - s->pending_ms >= UT_SHOT_WAIT_MS)) s->locked = 1;
        if (s->locked && s->pending) { s->pending = 0; shot = 1; }
    } else {
        p = in->aim < 0 ? 0 : in->aim > 1 ? 1 : in->aim;
        s->locked = p >= 1;
        if (!s->locked) { memset(&s->pulse, 0, sizeof s->pulse); s->shot = s->fired = 0; }
    }
    if (s->locked) p = 1;
    o.p = p;
    if (!s->locked) return o;

    if (shot) { s->shot = 1; s->shot_ms = in->ms; o.shot = 1; }

    /* Firing: a shot this frame always starts a flash; otherwise recent shots keep the blink going. */
    int firing = shot || (s->shot && in->ms - s->shot_ms < UT_FIRING_MS);
    o.flashing = ut_pulse_update(&s->pulse, in->ms, firing);
    if (o.flashing) s->fired = 1;
    o.dimmed = s->fired;
    return o;
}

#endif
