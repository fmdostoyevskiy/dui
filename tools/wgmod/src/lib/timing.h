/* Times between two readings of the performance counter. */
#ifndef WGMOD_TIMING_H
#define WGMOD_TIMING_H

static long long g_clock_frequency;

static u32 elapsed_us(long long start, long long end)
{
    return end >= start && g_clock_frequency > 0 ?
        (u32)((double)(end - start) * 1000000.0 / (double)g_clock_frequency) : 0;
}

#endif
