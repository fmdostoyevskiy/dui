/* Who is winning, by the game's own rule. Pure arithmetic. */
#ifndef WGMOD_SCORE_H
#define WGMOD_SCORE_H

enum { SCORE_DRAW, SCORE_AHEAD, SCORE_BEHIND };
/* The game's result rule (0xC15750 with the ratio from 0xC17840): the leader's score over the other's, each at least 1,
 * minus one. Below the first victory step it is a draw. */
static int score_state(int ours, int theirs, float margin)
{
    float a = ours > 1 ? (float)ours : 1.0f, b = theirs > 1 ? (float)theirs : 1.0f;
    if (a > b) return margin > a/b-1.0f ? SCORE_DRAW : SCORE_AHEAD;
    return margin > b/a-1.0f ? SCORE_DRAW : SCORE_BEHIND;
}
/* Early on a few points decide that ratio, so the standing counts only once either side has a quarter of the points that
 * end the match. A match without such a limit has nothing to wait for. */
static int score_open(const int *score, const int *target)
{
    if (target[0] <= 0 && target[1] <= 0) return 1;
    for (int i = 0; i < 2; i++) if (target[i] > 0 && (float)score[i] >= (float)target[i]*.25f) return 1;
    return 0;
}

#endif
