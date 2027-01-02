/* The running match, as the HUD's thread sees it: the local player's team, and the lead that wins (lib/score.h). Requires base.h. */
#ifndef WGMOD_MATCH_H
#define WGMOD_MATCH_H

#include "lib/score.h"

/* The local player's team (TTeam; +0x5C is its number), or 0. */
static u8 *local_team(void)
{
    void *game = *(void **)0x201D31C;
    return readable(game,4) ? ((fn_ptr)0x70AC20)(game) : 0;
}

/* The lead that wins under the running match's rules, as a fraction; 0 when the score ratio does not decide it. */
#define MATCH_MARGIN 0x2026358u
static float match_win_margin(void)
{
    /* The campaign's rules (end condition 5) judge against the target score instead. */
    u8 *world = *(u8 **)0x201D318;
    u8 *rules = readable(world,0x40) ? *(u8 **)(world+0x3C) : 0;
    if (!readable(rules,8) || *(u32 *)(rules+4) == 5) return 0;
    float margin = *(const float *)MATCH_MARGIN; /* the game's PalierVictoireMineure, 0.1 as shipped */
    return margin > 0 && margin < 100 ? margin : 0;
}

/* The two sides' scores and the score limits each time the rail has read them (WH_SCORE); own: the local player's side, 0
 * or 1, or -1. */
typedef void (*score_fn)(int own, const int *score, const int *target);

#endif
