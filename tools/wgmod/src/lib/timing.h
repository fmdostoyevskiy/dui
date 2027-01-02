/* Times between two readings of the performance counter. */
#ifndef WGMOD_TIMING_H
#define WGMOD_TIMING_H

static long long g_los_frequency;

static u32 los_elapsed_us(long long start, long long end)
{
    return end >= start && g_los_frequency > 0 ?
        (u32)((double)(end - start) * 1000000.0 / (double)g_los_frequency) : 0;
}

#endif
