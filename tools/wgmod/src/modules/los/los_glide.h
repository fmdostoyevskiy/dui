/* A moving unit's position only changes when the simulation steps, a few times a second, while meshes are made more often
 * than that: taken as it is, the view stood still and then jumped. Here it travels from each position to the next in a
 * straight line, in the time the last few steps took, so meshes started at even intervals lie at even distances. It is
 * that much behind the unit while it moves, and exactly on it soon after it stops. What else changes with every step goes
 * along: how far a helicopter sees, and what forest costs it, depend on its height over the ground. Interface only. */
#ifndef WGMOD_LOS_GLIDE_H
#define WGMOD_LOS_GLIDE_H

#define LOS_GLIDE_STEP_MS 200            /* until a unit's own steps are known */
#define LOS_GLIDE_MIN_MS 30
#define LOS_GLIDE_MAX_MS 250             /* a longer time between two steps is a pause, not a step */
#define LOS_GLIDE_JUMP 100.0f            /* metres: further than any unit travels in a step */
#define LOS_GLIDE_STILL .1f              /* metres: less is not movement */
#define LOS_GLIDE_STILL_FOREST .0005f
enum { LOS_GLIDE_RANGE = 3, LOS_GLIDE_RADIUS, LOS_GLIDE_FOREST, LOS_GLIDE_VALUES };   /* after x, y and z */
static struct {
    u32 id, map;
    int moving;                          /* under way to target */
    float from[LOS_GLIDE_VALUES], target[LOS_GLIDE_VALUES];
    float step_ms, length_ms;            /* between the unit's last steps; of the line it is on */
    long long began, stepped, last;      /* the line, the last change, the last call */
} g_los_glide;
/* Since the last report (profile=1). */
static struct { u32 steps, step_ms, longest_ms, starts, shown; } g_los_motion_stats;

/* Where the view from a unit at position is now, LOS_GLIDE_VALUES of both. Returns whether it is still on its way there. */
static int los_glide(u32 id, u32 map, const float *position, float units, long long now, float *out)
{
    float ms = (float)los_elapsed_us(g_los_glide.last,now)/1000, far = 0;
    int known = g_los_glide.last && g_los_glide.id == id && g_los_glide.map == map && ms < 500;
    if (known) for (u32 i = 0; i < 3; i++) {
        float d = position[i]-g_los_glide.target[i];
        far += d*d;
    }
    int stepped = far > units*units*LOS_GLIDE_STILL*LOS_GLIDE_STILL;
    for (u32 i = LOS_GLIDE_RANGE; i < LOS_GLIDE_VALUES; i++)
        stepped |= !los_close(position[i],g_los_glide.target[i],i == LOS_GLIDE_FOREST ? LOS_GLIDE_STILL_FOREST : units*LOS_GLIDE_STILL);
    g_los_glide.last = now;
    if (!known || far > units*units*LOS_GLIDE_JUMP*LOS_GLIDE_JUMP) {
        if (!known) g_los_glide.step_ms = LOS_GLIDE_STEP_MS;
        g_los_glide.id = id; g_los_glide.map = map; g_los_glide.moving = 0; g_los_glide.stepped = now;
        memcpy(g_los_glide.target,position,sizeof g_los_glide.target);
        memcpy(out,position,sizeof g_los_glide.target);
        return 0;
    }
    float t = 1;
    if (g_los_glide.moving) t = (float)los_elapsed_us(g_los_glide.began,now)/1000/g_los_glide.length_ms;
    if (t >= 1) { t = 1; g_los_glide.moving = 0; }
    for (u32 i = 0; i < LOS_GLIDE_VALUES; i++)
        out[i] = g_los_glide.moving ? g_los_glide.from[i]+(g_los_glide.target[i]-g_los_glide.from[i])*t : g_los_glide.target[i];
    if (stepped) {
        float step = (float)los_elapsed_us(g_los_glide.stepped,now)/1000;
        if (step <= LOS_GLIDE_MAX_MS) {
            g_los_glide.step_ms = (g_los_glide.step_ms+step)/2;
            g_los_motion_stats.steps++; g_los_motion_stats.step_ms += (u32)(step+.5f);
            if (step > (float)g_los_motion_stats.longest_ms) g_los_motion_stats.longest_ms = (u32)(step+.5f);
        }
        /* A little longer than the step, so that the next one comes before the line ends. */
        g_los_glide.length_ms = g_los_glide.step_ms*1.1f;
        if (g_los_glide.length_ms < LOS_GLIDE_MIN_MS) g_los_glide.length_ms = LOS_GLIDE_MIN_MS;
        memcpy(g_los_glide.from,out,sizeof g_los_glide.from);
        memcpy(g_los_glide.target,position,sizeof g_los_glide.target);
        g_los_glide.began = g_los_glide.stepped = now; g_los_glide.moving = 1;
    }
    return g_los_glide.moving;
}
#endif
