/* Small helpers shared by every feature: no game or Windows calls. Requires u32. */
#ifndef WGMOD_UTIL_H
#define WGMOD_UTIL_H

/* The DLL has no libm. NaN for a negative v, as the instruction gives. */
static inline float wg_sqrt(float v)
{
    float root;
    __asm__("sqrtss %1, %0" : "=x"(root) : "x"(v));
    return root;
}

/* Whether this is the first time `bit` of *mask is asked about: one log line per milestone, from any thread. */
static inline int first_time(volatile u32 *mask, u32 bit)
{
    u32 one = 1u << bit;
    return !(*mask & one) && !(__sync_fetch_and_or(mask,one) & one);
}

static inline int same_text(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

/* 16 bits for a power-of-two table of game objects: the high half of the product, which every address bit reaches (the
 * low half ignores the high ones, so objects a large power of two apart would all share a slot). */
static inline u32 pointer_hash(const void *p) { return ((u32)(__SIZE_TYPE__)p >> 4)*2654435761u >> 16; }

/* The baked fonts' glyph rows hold 4-bit coverage, high nibble first. Finds the next run of equal, non-zero coverage
 * from column *x: returns the coverage (1..15) with the run in *from .. *x, or 0 at the end of the row. */
static inline u32 glyph_run(const unsigned char *row, u32 width, u32 *from, u32 *x)
{
#define GLYPH_COVERAGE(i) (row[(i)/2] >> ((i) & 1 ? 0 : 4) & 15u)
    u32 at = *x;
    while (at < width && !GLYPH_COVERAGE(at)) at++;
    if (at >= width) return 0;
    u32 coverage = GLYPH_COVERAGE(at);
    *from = at;
    do at++; while (at < width && GLYPH_COVERAGE(at) == coverage);
    *x = at;
    return coverage;
#undef GLYPH_COVERAGE
}

#endif
