#ifndef WG_TEXT_ASCII_H
#define WG_TEXT_ASCII_H
/* Wide string character -> printable ASCII for the panel font, shared by the panel and the LoS captions
 * (accents dropped, typographic quotes and dashes simplified, anything else '?'). */
static char wg_ascii(u32 c)
{
    static const char latin[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
    if (c >= 32 && c < 127) return (char)c;
    if (c >= 0xC0 && c <= 0xFF) return latin[c - 0xC0];
    if (c == 0x2018 || c == 0x2019 || c == 0xB4) return '\'';
    if (c == 0x201C || c == 0x201D) return '"';
    if (c == 0x2013 || c == 0x2014 || c == 0x2212) return '-';
    if (c == 0xA0) return ' ';
    if (c == 0xD7) return 'x';
    if (c >= 0x100 && c < 0x180)     /* Latin Extended-A: the base letter */
        return "AaAaAaCcCcCcCcDdDdEeEeEeEeEeGgGgGgGgHhHhIiIiIiIiIiJjJjKkkLlLlLlL"
               "lLlNnNnNnnNnOoOoOoEeRrRrRrSsSsSsSsTtTtTtUuUuUuUuUuUuWwYyYZzZzZzs"[c - 0x100];
    return '?';
}

/* Text the panel font draws (panel_glyphs.h) is ASCII where wg_ascii has one, UTF-8 for any other character. */

/* The character at *s, which moves past it; 0 for a broken or cut-off sequence. *s must not be at the end. */
static inline u32 wg_utf8_next(const char **s)
{
    const unsigned char *p = (const unsigned char *)*s;
    u32 c = *p++, more = c >= 0xF0 && c < 0xF8 ? 3 : c >= 0xE0 && c < 0xF0 ? 2 : c >= 0xC0 && c < 0xE0 ? 1 : 0;
    if (more) c &= 0x3Fu >> more;
    else if (c >= 0x80) c = 0;
    for (; more; more--) {
        if ((*p & 0xC0) != 0x80) { c = 0; break; }
        c = c << 6 | (*p++ & 0x3Fu);
    }
    *s = (const char *)p;
    return c;
}

/* A UTF-16 string for the panel font, without spaces at its end; returns its length. Line breaks and tabs become
 * spaces, a surrogate pair one '?'. Stops before a character that does not fit, never inside one. */
static inline u32 wg_text(const unsigned short *s, u32 len, char *out, u32 cap)
{
    u32 n = 0;
    for (u32 i = 0; i < len; i++) {
        u32 c = s[i];
        if (c == '\n' || c == '\r' || c == '\t') c = ' ';
        if (c < 32 || c == 127 || (c >= 0xDC00 && c < 0xE000)) continue;
        char a = wg_ascii(c);
        u32 size = a != '?' || c == '?' || (c >= 0xD800 && c < 0xDC00) ? 1 : c < 0x800 ? 2 : 3;
        if (n+size >= cap) break;
        if (size == 1) out[n++] = a;
        else {
            if (size == 2) out[n++] = (char)(0xC0 | c >> 6);
            else { out[n++] = (char)(0xE0 | c >> 12); out[n++] = (char)(0x80 | (c >> 6 & 0x3F)); }
            out[n++] = (char)(0x80 | (c & 0x3F));
        }
    }
    while (n && out[n-1] == ' ') n--;
    out[n] = 0;
    return n;
}

/* Unit names carry the game's text markup: "#command", "#reco2" and other "#tag" words (drawn as icons in vanilla),
 * at the start or after the name. Removes every word starting with '#' in place and returns 1 when one of them was
 * #command. */
static int pm_strip_tags(char *s)
{
    int cmd = 0, word_start = 1;
    char *w = s, *p = s;
    while (*p) {
        if (*p == '#' && word_start) {
            char *e = p + 1;
            while (*e && *e != ' ') e++;
            if (e - p == 8 && p[1] == 'c' && p[2] == 'o' && p[3] == 'm' && p[4] == 'm' && p[5] == 'a' && p[6] == 'n' &&
                p[7] == 'd')
                cmd = 1;
            while (*e == ' ') e++;
            p = e;
            continue;
        }
        word_start = *p == ' ';
        *w++ = *p++;
    }
    while (w > s && w[-1] == ' ') w--;
    *w = 0;
    return cmd;
}
#endif
