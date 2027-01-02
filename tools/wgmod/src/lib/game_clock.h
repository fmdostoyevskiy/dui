/* The simulation's clock, readable from any thread. */
#ifndef WGMOD_GAME_CLOCK_H
#define WGMOD_GAME_CLOCK_H

#include "lib/pointers.h"

#ifndef PANEL_NO_GAME
/* Sim time in seconds: 0xBB04D0 = ticks [[0x201D318]+0xD0] * 0.2 (0xAAEDF0). -1 outside a match.
 * Between ticks it runs on with the wall clock, by at most one tick (so a paused game stops within 0.2 s), which
 * keeps the bars and countdowns smooth instead of stepping 5 times a second. */
#ifndef SIM_CLOCK     /* tests/orders.c points it at a mock */
#define SIM_CLOCK 0x0201D318
#endif
static int sim_ticks(void)
{
    const u8 *c = *(const u8 *const *)SIM_CLOCK;
    return readable(c, 0xD4) ? *(const int *)(c + 0xD0) : -1;
}
static float sim_now(void)
{
    static int last_tick = -1;
    static u32 last_ms;
    int tick = sim_ticks();
    if (tick < 0) return -1;
    u32 ms = GetTickCount();
    if (tick != last_tick) { last_tick = tick; last_ms = ms; }
    u32 dt = ms - last_ms;
    if (dt > 200) dt = 200;
    return (float)tick * 0.2f + (float)dt * 0.001f;
}
#endif

#endif
