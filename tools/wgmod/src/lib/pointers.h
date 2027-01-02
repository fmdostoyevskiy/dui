/* Checks for pointers out of the game's memory, beyond those of game_api.h. readable() is heap_ptr + probe for objects
 * that may also be static. */
#ifndef WGMOD_POINTERS_H
#define WGMOD_POINTERS_H

static int obj_ptr(const void *p) { return (__SIZE_TYPE__)p >= 0x10000u; }
static int vt_ptr(const void *p) { return (__SIZE_TYPE__)p >= IMAGE_LO && (__SIZE_TYPE__)p < IMAGE_HI; }
/* The float at p+o, already checked. */
static float float_at(const u8 *p, u32 o) { float f; memcpy(&f, p + o, 4); return f; }
/* A widget's own flags (+26: bit 0 shown, +27: bit 0 hidden by its parent), not those of its parents. */
static int widget_shown(const u8 *w) { return (w[0x26] & 1) && !(w[0x27] & 1); }
#ifndef PANEL_NO_GAME   /* the host renders have no engine memory; the ones that need it bring their own */
static int readable(const void *p, u32 n) { return obj_ptr(p) && probe_readable(p, n); }
#endif

#endif
