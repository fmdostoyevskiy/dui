/* Bounded text builder for captions and log lines. Text that does not fit is cut; the buffer is always terminated.
 * Requires u32 and log_s().
 *
 *     sbuf b = SBUF(160);
 *     sb_s(&b,"dui: "); sb_i(&b,count); sb_log(&b);
 */
#ifndef WGMOD_TEXT_H
#define WGMOD_TEXT_H

typedef struct { char *b; u32 n, cap; } sbuf;
#define SBUF(size) {(char[size]){0},0,size}   /* storage lives until the end of the enclosing block */

static inline void sb_clear(sbuf *s) { s->n = 0; s->b[0] = 0; }

static inline void sb_s(sbuf *s, const char *t)
{
    while (*t && s->n+1 < s->cap) s->b[s->n++] = *t++;
    s->b[s->n] = 0;
}

static inline void sb_u(sbuf *s, u32 v)
{
    char t[11], *q = t+10;
    *q = 0;
    do *--q = (char)('0'+v%10); while (v /= 10);
    sb_s(s,q);
}

static inline void sb_i(sbuf *s, int v)
{
    if (v < 0) sb_s(s,"-");
    sb_u(s,v < 0 ? 0u-(u32)v : (u32)v);
}

/* The low `digits` (at most 8) hex digits of v. */
static inline void sb_hex(sbuf *s, u32 v, u32 digits)
{
    char t[9];
    t[digits] = 0;
    for (u32 i = digits; i-- > 0; v >>= 4) t[i] = "0123456789ABCDEF"[v & 15];
    sb_s(s,t);
}
static inline void sb_x(sbuf *s, u32 v) { sb_s(s,"0x"); sb_hex(s,v,8); }

/* Fixed point, `decimals` (at most 4) places. For the log. */
static inline void sb_f(sbuf *s, float v, u32 decimals)
{
    if (!(v == v)) { sb_s(s,"nan"); return; }
    if (v < 0) { sb_s(s,"-"); v = -v; }
    if (v > 4e9f) { sb_s(s,"big"); return; }
    u32 scale = 1;
    for (u32 i = 0; i < decimals; i++) scale *= 10;
    u32 whole = (u32)v, part = (u32)((v-(float)whole)*(float)scale+.5f);
    if (part >= scale) { whole++; part -= scale; }
    sb_u(s,whole); sb_s(s,".");
    while (scale /= 10) { char digit[2] = {(char)('0'+part/scale%10),0}; sb_s(s,digit); }
}

/* minutes:seconds */
static inline void sb_clock(sbuf *s, u32 seconds)
{ sb_u(s,seconds/60); sb_s(s,seconds%60 < 10 ? ":0" : ":"); sb_u(s,seconds%60); }

/* Ends the line, even a cut one, and logs it. */
static inline void sb_log(sbuf *s)
{
    if (s->n+1 >= s->cap) s->n = s->cap-2;
    sb_s(s,"\n");
    log_s(s->b);
}

#endif
