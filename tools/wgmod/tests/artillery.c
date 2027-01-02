/* Artillery marker ring layout (artillery_ring.h): the design's rules for aiming, firing, landing, cancelling,
 * unit vs progress mode (and the room a wider ring gives), the marker's end and a smoke salvo's countdown. Pure layout; the sim reads are checked in game (dui.log). */
#include <stdio.h>
#include <string.h>
typedef unsigned int u32;
#include "modules/artillery/artillery_ring.h"

static int failed;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n",__FILE__,__LINE__,#c); failed = 1; } } while (0)
static int near(float a, float b) { return a-b < .01f && b-a < .01f; }
static u32 count(const ar_layout *l, u32 kind)
{
    u32 n = 0;
    for (u32 i = 0; i < l->arcs; i++) n += l->arc[i].kind == kind;
    return n;
}
static ar_piece p[AR_MAX_PIECES];
static ar_layout l;

int main(void)
{
    /* The weapon card's AP: cluster families (stock MLRS 37..44, the 2-round 54) count from 34, kinetic from 4. */
    CHECK(ar_card_ap(37) == 3 && ar_card_ap(44) == 10 && ar_card_ap(54) == 20 && ar_card_ap(64) == 30);
    CHECK(ar_card_ap(5) == 1 && ar_card_ap(33) == 29);
    CHECK(!ar_card_ap(0) && !ar_card_ap(1) && !ar_card_ap(3) && !ar_card_ap(4) && !ar_card_ap(34) && !ar_card_ap(65));

    /* One gun aiming 4 s, 2 gone: half its ring filled, 4 notches (a closed ring has no end notch). */
    memset(p,0,sizeof p);
    p[0].total = 4; p[0].aim_units = 4; p[0].aim_done = 2;
    ar_layout_ring(p,1,1,&l);
    CHECK(l.aiming && l.aim_left == 2 && !l.done && l.remaining == 4 && l.total == 4);
    CHECK(l.arcs == 1 && l.arc[0].kind == AR_ARC_COLOUR && near(l.arc[0].a0,0) && near(l.arc[0].a1,180));
    CHECK(l.notches == 4 && near(l.track[0][1],360));
    /* The fill keeps its fraction: 2.5 of 4 s gone fills 225 degrees, and 1.5 s still to go reads as 2 (rounded up). */
    p[0].aim_done = 2.5f;
    ar_layout_ring(p,1,1,&l);
    CHECK(l.aim_left == 2 && near(l.arc[0].a1,225));
    p[0].aim_done = 2.1f;
    ar_layout_ring(p,1,1,&l);
    CHECK(l.aim_left == 2 && near(l.arc[0].a1,189));

    /* Four guns of 5 (20 rounds: unit mode). Gun 0 fired 2: the first landed, the second 2 s into its 4 s flight. */
    memset(p,0,sizeof p);
    for (u32 i = 0; i < 4; i++) { p[i].total = 5; p[i].aim_units = 4; p[i].aim_done = 4; }
    p[0].fired = 2; p[0].round[0].travel = 4; p[0].round[1].travel = 4; p[0].round[1].left = 2;
    ar_layout_ring(p,4,1,&l);
    CHECK(l.total == 20 && l.remaining == 19 && l.in_air == 1 && !l.done && l.aiming);
    CHECK(near(l.track[0][0],2.5f) && near(l.track[0][1],87.5f) && near(l.track[1][0],92.5f));
    {   /* gun 0: colour over its 3 unfired rounds, white over the second half of round 2's unit */
        float slice = 85.0f/5;
        int colour = 0, white = 0;
        for (u32 i = 0; i < l.arcs; i++) {
            const ar_arc *a = &l.arc[i];
            if (a->a1 > 90) continue;
            if (a->kind == AR_ARC_COLOUR) colour = near(a->a0,2.5f+2*slice) && near(a->a1,87.5f);
            if (a->kind == AR_ARC_WHITE) white = near(a->a0,2.5f+1.5f*slice) && near(a->a1,2.5f+2*slice);
        }
        CHECK(colour && white);
    }
    /* Seconds left keep their fraction: 1.3 s of a 4 s flight leaves 0.325 of the unit white, no whole-second step. */
    p[0].round[1].left = 1.3f;
    ar_layout_ring(p,4,1,&l);
    {
        float slice = 85.0f/5;
        int white = 0;
        for (u32 i = 0; i < l.arcs; i++)
            if (l.arc[i].kind == AR_ARC_WHITE && l.arc[i].a1 < 90)
                white = near(l.arc[i].a0,2.5f+(2-1.3f/4)*slice) && near(l.arc[i].a1,2.5f+2*slice);
        CHECK(white && l.in_air == 1);
    }

    /* Four guns of 6 (24 rounds: progress mode): one white band from landed to fired, no per-round arcs. */
    memset(p,0,sizeof p);
    for (u32 i = 0; i < 4; i++) { p[i].total = 6; p[i].aim_units = 4; p[i].aim_done = 4; p[i].fired = 3; }
    for (u32 i = 0; i < 4; i++) for (u32 r = 0; r < 3; r++) { p[i].round[r].travel = 5; p[i].round[r].left = r ? 3 : 0; }
    ar_layout_ring(p,4,1,&l);
    CHECK(l.total == 24 && l.remaining == 20 && l.in_air == 8 && count(&l,AR_ARC_WHITE) == 4);

    /* The same 24 rounds on a ring twice the reference's room (four times its radius): one unit per round,
     * each gun's two rounds in the air drain in their own units (6 per gun with free ends: 7 notches). */
    CHECK(near(ar_room(AR_ROOM_REF_M*4),2) && near(ar_room(AR_ROOM_REF_M/2),1) && near(ar_ring_room(AR_ROOM_REF_M*4,0),1));
    CHECK(near(ar_stroke_scale(AR_ROOM_REF_M*4*10,10),AR_ROOM_REF_M*2*10/AR_STROKE_DIV));
    ar_layout_ring(p,4,2,&l);
    CHECK(l.total == 24 && l.remaining == 20 && l.in_air == 8 && count(&l,AR_ARC_WHITE) == 8 && l.notches == 4*7);
    /* Room 1.2 holds 24 rounds too; 1.1 (22) does not, and draws the progress band again. */
    ar_layout_ring(p,4,1.2f,&l);
    CHECK(count(&l,AR_ARC_WHITE) == 8);
    ar_layout_ring(p,4,1.1f,&l);
    CHECK(count(&l,AR_ARC_WHITE) == 4);

    /* Cancelled: a gun that never fired goes dark and leaves the total; one cut after 2 keeps only those 2. */
    memset(p,0,sizeof p);
    for (u32 i = 0; i < 3; i++) { p[i].total = 5; p[i].aim_units = 4; p[i].aim_done = 4; }
    p[0].cut = 1;
    p[1].cut = 1; p[1].fired = 2; p[1].round[0].travel = 4; p[1].round[1].travel = 4; p[1].round[1].left = 1;
    p[2].fired = 5; for (u32 r = 0; r < 5; r++) p[2].round[r].travel = 4;
    ar_layout_ring(p,3,1,&l);
    CHECK(l.total == 7 && l.remaining == 1 && count(&l,AR_ARC_DARK) == 2 && !l.done && !l.aiming);

    /* The last round lands: no "done" look, the marker goes. */
    p[1].round[1].left = 0;
    ar_layout_ring(p,3,1,&l);
    CHECK(l.done && l.remaining == 0);

    /* A long aim (20 s) on a narrow arc keeps only every 5th notch. */
    memset(p,0,sizeof p);
    for (u32 i = 0; i < 4; i++) { p[i].total = 4; p[i].aim_units = 20; }
    ar_layout_ring(p,4,1,&l);
    CHECK(l.aim_left == 20 && l.notches == 4*5);
    /* A ring with twice the room has space for every second's notch (85/20 x 2 = 8.5 degrees each). */
    ar_layout_ring(p,4,2,&l);
    CHECK(l.notches == 4*21);

    /* A landed smoke salvo, one gun, 70 s cloud with 35 s left: white over the second half, 7 notches (no end). */
    ar_layout_smoke(1,175,350,&l);
    CHECK(!l.done && !l.aiming && l.remaining == 0 && l.arcs == 1 && l.arc[0].kind == AR_ARC_WHITE);
    CHECK(near(l.arc[0].a0,180) && near(l.arc[0].a1,360) && l.notches == 7 && near(l.notch[1].angle,360.0f/7));

    /* Four guns, 3/8 of it left: the band joins the arcs as one length (340 degrees), so it starts 5/8 along,
     * in gun 2's arc, and covers guns 2 and 3; notches at the 8 arc ends and the 6 marks off them. */
    ar_layout_smoke(4,30,80,&l);
    CHECK(l.arcs == 2 && near(l.arc[0].a0,182.5f+(340.0f*5/8-170)) && near(l.arc[0].a1,267.5f));
    CHECK(near(l.arc[1].a0,272.5f) && near(l.arc[1].a1,357.5f) && l.notches == 6+8);

    /* Its very end: nothing left, only the tracks; a full life fills every arc. */
    ar_layout_smoke(2,0,350,&l);
    CHECK(l.arcs == 0 && l.pieces == 2);
    ar_layout_smoke(2,350,350,&l);
    CHECK(l.arcs == 2 && near(l.arc[0].a0,2.5f) && near(l.arc[1].a1,357.5f));

    if (!failed) puts("artillery: ring aim, rounds in the air, progress bands, a wide ring's room, cancelling, removal and smoke countdown pass");
    return failed;
}
