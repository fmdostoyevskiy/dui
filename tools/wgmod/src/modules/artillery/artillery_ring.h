/* ------------------------------------------------------------------------------------------------ */
/* Artillery salvo marker: the ring's layout, from per-gun state only (no game memory)              */
/*
 * The user's design, canvas "Artillery order marker", board "Marker (hairline arc)" (project/Marker.dc.html):
 *  - one ring per stack order, split into one arc per gun (up to four), 5 degrees between arcs;
 *  - a gun still aiming: its arc is cut into one unit per second of aim, filled in the owner's colour as it goes
 *    (smoothly, not a second at a time, as a round's white unit drains);
 *  - a gun firing: one unit per round. Owner colour = not fired, white = in the air (a white unit drains smoothly
 *    over that round's own flight time), track only = landed, black = will never be fired (the order
 *    was cancelled or the gun was lost; those rounds leave the total). The kinds' names are the design's; the
 *    colours drawn are ar_emit's (artillery.h): track = label colour, "owner" = its lighter shade, "white" = teal;
 *  - more than 20 rounds in the whole group: plain progress bands, the same colours, no per-round timers. That
 *    is a small ring's limit: a wider ring has room for more (ar_room), and the limit grows with it (user, 2026-12-12);
 *  - remaining/total covers the group; "AIM Ns" shows the longest aim left while any gun aims, then "DISP Nm" the
 *    ring's radius (the widest gun's effective dispersion) in displayed metres, until a smoke countdown takes over;
 *  - no "done" look: the marker goes when the last round lands. A smoke salvo's marker stays instead (user,
 *    2026-12-12) and counts down the first cloud's life: ar_layout_smoke.
 * Angles are degrees clockwise from the ring's top, as the design's SVG.
 */
#ifndef WGMOD_ARTILLERY_RING_H
#define WGMOD_ARTILLERY_RING_H

#include "lib/util.h"

#define AR_MAX_PIECES   4
#define AR_MAX_ROUNDS   64          /* per gun; stock salvos are 1..40 */
#define AR_UNIT_LIMIT   20          /* group rounds up to which every round is its own unit, at room 1 */
#define AR_GAP_DEG      5.0f
#define AR_MAX_ARCS     (AR_MAX_PIECES*(AR_MAX_ROUNDS+2))
#define AR_MAX_NOTCHES  (AR_MAX_PIECES*(AR_MAX_ROUNDS+2))

/* The room a ring has for its units. Up to AR_ROOM_REF_M (displayed metres of radius) the strokes scale with the
 * ring, in the design's proportions, so every such ring looks the same and holds the same: room 1. Past it the
 * strokes grow only as the square root of the radius (ar_stroke_scale), so the ring's length gains on its strokes'
 * width by room = sqrt(r/AR_ROOM_REF_M), and every angle a unit or notch needs shrinks by that much: a ring twice as
 * wide as the reference holds 1.4 times the units, four times as wide twice the units. */
#define AR_ROOM_REF_M   60.0f
#define AR_STROKE_DIV   115.0f      /* the design's stroke scale: radius / 115 */

static float ar_sqrt(float v) { return v > 0 ? wg_sqrt(v) : 0; }
static float ar_room(float radius_m) { return radius_m > AR_ROOM_REF_M ? ar_sqrt(radius_m/AR_ROOM_REF_M) : 1; }
/* For a ring of radius r in any unit, u of that unit to the displayed metre (unknown: 0, room 1). */
static float ar_ring_room(float r, float u) { return u > 0 ? ar_room(r/u) : 1; }
static float ar_stroke_scale(float r, float u) { return r/AR_STROKE_DIV/ar_ring_room(r,u); }

enum { AR_ARC_COLOUR, AR_ARC_WHITE, AR_ARC_DARK };

/* The AP value the weapon card shows for a damage family (TAmmunition Arme), 0 for a family without one. The
 * families are two AP tables end to end, not AP values: 5..33 are kinetic AP 1..29, 34..64 HEAT and cluster
 * AP 0..30 (0x11EF4BD fills the card's APPOWER this way). 1, 3 and 4 are small arms, HE and the like. */
static u32 ar_card_ap(u32 family)
{
    if (family >= 34 && family <= 64) return family-34;
    return family >= 5 && family < 34 ? family-4 : 0;
}

/* One round a gun fired: seconds of its flight time, seconds left (0 = landed). Fractions are kept, so the white
 * unit drains with every refresh instead of a step a second. */
typedef struct { float travel, left; } ar_round_view;

typedef struct {
    u32 total;          /* rounds the gun's salvo had when the order started (its ammo allowing) */
    u32 fired;          /* rounds seen leaving it, in firing order, at most total */
    u32 cut;            /* 1: it will fire no more (order cancelled, gun lost) */
    u32 aim_units;      /* whole seconds of its aim, at least 1 */
    float aim_done;     /* seconds of it gone, with their fraction: the fill grows smoothly (0..aim_units) */
    ar_round_view round[AR_MAX_ROUNDS];
} ar_piece;

typedef struct { float a0, a1; u32 kind; } ar_arc;
typedef struct { float angle; u32 major; } ar_notch;

typedef struct {
    u32 pieces;
    float track[AR_MAX_PIECES][2];      /* each gun's arc, the gray track under everything */
    u32 arcs, notches;
    ar_arc arc[AR_MAX_ARCS];
    ar_notch notch[AR_MAX_NOTCHES];
    u32 remaining, total;               /* group: rounds not landed of the rounds that will be fired */
    u32 aiming, aim_left;               /* any gun aiming; the longest whole seconds of aim left */
    u32 in_air;
    u32 done;                           /* nothing left to land: remove the marker */
} ar_layout;

static void ar_add_arc(ar_layout *l, float a0, float a1, u32 kind)
{
    if (a1-a0 < .01f || l->arcs >= AR_MAX_ARCS) return;
    ar_arc *a = &l->arc[l->arcs++];
    a->a0 = a0; a->a1 = a1; a->kind = kind;
}
static void ar_add_notch(ar_layout *l, float angle, u32 major)
{
    if (l->notches >= AR_MAX_NOTCHES) return;
    l->notch[l->notches].angle = angle; l->notch[l->notches].major = major; l->notches++;
}

/* room: ar_room of the ring this layout is drawn on; 1 keeps a small ring's rules. */
static void ar_layout_ring(const ar_piece *piece, u32 k, float room, ar_layout *l)
{
    if (!(room >= 1)) room = 1;
    l->pieces = k = k > AR_MAX_PIECES ? AR_MAX_PIECES : k;
    l->arcs = l->notches = l->remaining = l->total = l->aiming = l->aim_left = l->in_air = 0;
    l->done = 1;
    u32 group = 0;
    for (u32 i = 0; i < k; i++) group += piece[i].total;
    int unit_mode = (float)group <= (float)AR_UNIT_LIMIT*room+.001f;
    float gap = k > 1 ? AR_GAP_DEG : 0;
    u32 edge = k > 1;                    /* an arc with free ends gets a notch at both ends */
    for (u32 i = 0; i < k; i++) {
        const ar_piece *p = &piece[i];
        float a = (float)i*(360.0f/(float)k)+gap/2, b = (float)(i+1)*(360.0f/(float)k)-gap/2, span = b-a;
        l->track[i][0] = a; l->track[i][1] = b;
        u32 n = p->total > AR_MAX_ROUNDS ? AR_MAX_ROUNDS : p->total;
        u32 fired = p->fired > n ? n : p->fired;
        if (!n || (p->cut && !fired)) { ar_add_arc(l,a,b,AR_ARC_DARK); continue; }   /* nothing fired, nothing will be */
        if (!fired) {
            /* Aiming: one unit per second, filled as the seconds go. */
            u32 u = p->aim_units ? p->aim_units : 1;
            float done = p->aim_done > (float)u ? (float)u : p->aim_done > 0 ? p->aim_done : 0;
            float slice = span/(float)u;
            l->aiming = 1; l->done = 0;
            l->remaining += n; l->total += n;
            u32 left = (u32)((float)u-done+.999f);   /* whole seconds still to go, rounded up as a countdown reads */
            if (left > l->aim_left) l->aim_left = left;
            ar_add_arc(l,a,a+done*slice,AR_ARC_COLOUR);
            for (u32 j = 0; j < u+edge; j++) {
                if (slice*room < 6 && j%5) continue;
                ar_add_notch(l,a+(float)j*slice,u <= 10 || j%5 == 0);
            }
            continue;
        }
        u32 planned = p->cut ? fired : n, landed = 0;
        for (u32 r = 0; r < fired; r++) if (!(p->round[r].left > 0)) landed++;
        l->total += planned; l->remaining += planned-landed; l->in_air += fired-landed;
        if (landed < planned) l->done = 0;
        float slice = span/(float)n;
        if (fired < n) ar_add_arc(l,a+(float)fired*slice,b,p->cut ? AR_ARC_DARK : AR_ARC_COLOUR);
        if (unit_mode) {
            for (u32 r = 0; r < fired; r++) {
                float travel = p->round[r].travel > 0 ? p->round[r].travel : 1, left = p->round[r].left;
                if (!(left > 0)) continue;
                if (left > travel) left = travel;
                ar_add_arc(l,a+((float)(r+1)-left/travel)*slice,a+(float)(r+1)*slice,AR_ARC_WHITE);
            }
            for (u32 j = 0; j < n+edge; j++) ar_add_notch(l,a+(float)j*slice,n <= 10 || j%5 == 0);
        } else {
            if (fired > landed) ar_add_arc(l,a+(float)landed*slice,a+(float)fired*slice,AR_ARC_WHITE);
            u32 step = n <= 10 ? 1 : 5;
            for (u32 j = 0; j < n+edge; j++) {
                if (j%step) continue;
                ar_add_notch(l,a+(float)j*slice,n <= 10 || j%10 == 0);
            }
        }
    }
}

/* A landed smoke salvo's ring: the guns' tracks as before, and one white band for the first cloud's life left,
 * left of life (any unit), across the arcs end to end as one length. It drains clockwise, from the first arc's
 * start towards the last arc's end, as a round in the air drains in its unit. A notch every seventh of the life
 * (every 10 s of the stock 70 s cloud) and at the arcs' free ends. */
#define AR_SMOKE_MARKS  7
static void ar_layout_smoke(u32 k, u32 left, u32 life, ar_layout *l)
{
    l->pieces = k = k < 1 ? 1 : k > AR_MAX_PIECES ? AR_MAX_PIECES : k;
    l->arcs = l->notches = l->remaining = l->total = l->aiming = l->aim_left = l->in_air = l->done = 0;
    float gap = k > 1 ? AR_GAP_DEG : 0, each = 360.0f/(float)k-gap, length = each*(float)k;
    for (u32 i = 0; i < k; i++) {
        l->track[i][0] = (float)i*(360.0f/(float)k)+gap/2;
        l->track[i][1] = l->track[i][0]+each;
    }
    if (!life) life = 1;
    if (left > life) left = life;
    float from = length*(1-(float)left/(float)life);   /* the band covers [from, length] of the joined arcs */
    for (u32 i = 0; i < k; i++) {
        float s0 = (float)i*each, s1 = s0+each;
        if (s1 <= from) continue;
        ar_add_arc(l,l->track[i][0]+(from > s0 ? from-s0 : 0),l->track[i][1],AR_ARC_WHITE);
    }
    for (u32 j = k > 1 ? 1 : 0; j < AR_SMOKE_MARKS; j++) {
        float s = length*(float)j/(float)AR_SMOKE_MARKS;
        u32 i = (u32)(s/each);
        if (i >= k) i = k-1;
        float in = s-(float)i*each;
        if (k > 1 && (in < .01f || each-in < .01f)) continue;   /* on an arc's end, which has its own notch */
        ar_add_notch(l,l->track[i][0]+in,1);
    }
    for (u32 i = 0; k > 1 && i < k; i++) { ar_add_notch(l,l->track[i][0],1); ar_add_notch(l,l->track[i][1],1); }
}

#endif
