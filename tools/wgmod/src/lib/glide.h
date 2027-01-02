/* A unit's position changes when the game steps, about fifteen times a second, and what is drawn at it jumped along. A glide
 * is the straight way from where a thing was shown to where it is now, walked in the time its last steps took: the producer
 * (glider_step) starts a new one with each step, the render thread (glide_at) asks in every frame where on it the thing is.
 * It is about one step behind a unit on the move and exactly on it soon after it stops. los_glide.h does the same, at
 * the same pace, for what the line-of-sight mesh is worked out from. Values only. */
#ifndef WGMOD_GLIDE_H
#define WGMOD_GLIDE_H

#define GLIDE_STEP_MS 70                 /* until a thing's own steps are known */
#define GLIDE_LEAST_MS 30
#define GLIDE_PAUSE_MS 250               /* a longer time between two steps is a pause, not a step */
#define GLIDE_JUMP 100.0f                /* metres: further than any unit travels in a step */
#define GLIDE_STILL .05f                 /* metres: less is not movement */
typedef struct { float from[3], to[3], length_ms; long long began; } wg_glide;   /* length_ms 0: at rest in `to` */
typedef struct { u32 id; wg_glide way; float step_ms; long long stepped; } wg_glider;

/* A step came ms after the one before: how long the way to the new place takes. A little longer than the last steps did, so
 * that the next one comes before the way ends. */
static float glide_pace(float *step_ms, float ms)
{
    if (ms <= GLIDE_PAUSE_MS) *step_ms = (*step_ms+ms)/2;
    float length = *step_ms*1.1f;
    return length > GLIDE_LEAST_MS ? length : GLIDE_LEAST_MS;
}

static void glide_at(const wg_glide *g, long long now, float *out)
{
    float t = g->length_ms > 0 ? (float)elapsed_us(g->began,now)/1000/g->length_ms : 1;
    if (!(t < 1)) { for (u32 i = 0; i < 3; i++) out[i] = g->to[i]; return; }
    for (u32 i = 0; i < 3; i++) out[i] = g->from[i]+(g->to[i]-g->from[i])*t;
}

/* Thing id is at `at` now. 1 when that is somewhere else than before. */
static int glider_step(wg_glider *g, u32 id, const float *at, float units, long long now)
{
    float far = 0;
    for (u32 i = 0; i < 3; i++) { float d = at[i]-g->way.to[i]; far += d*d; }
    if (g->id != id || !(far <= units*units*GLIDE_JUMP*GLIDE_JUMP)) {
        g->id = id; g->step_ms = GLIDE_STEP_MS; g->stepped = now;
        g->way.length_ms = 0; g->way.began = now;
        for (u32 i = 0; i < 3; i++) g->way.from[i] = g->way.to[i] = at[i];
        return 1;
    }
    if (!(far > units*units*GLIDE_STILL*GLIDE_STILL)) return 0;
    float shown[3], ms = (float)elapsed_us(g->stepped,now)/1000;
    glide_at(&g->way,now,shown);
    g->way.length_ms = glide_pace(&g->step_ms,ms);
    for (u32 i = 0; i < 3; i++) { g->way.from[i] = shown[i]; g->way.to[i] = at[i]; }
    g->way.began = g->stepped = now;
    return 1;
}
#endif
