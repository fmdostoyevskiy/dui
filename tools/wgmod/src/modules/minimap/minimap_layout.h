/* Upright compass letters on the inset minimap rim: pure drawing, so the host test renders it (tests/rail.c). */
#ifndef WGMOD_MINIMAP_LAYOUT_H
#define WGMOD_MINIMAP_LAYOUT_H

#include "lib/draw.h"

typedef struct { float x, y; } mm_label;

/* The native north texture starts pointing up, then receives the map's north angle
 * and (when enabled) the minimap's current camera rotation. cs/sn are that sum's
 * cosine/sine. Intersect each bearing with an inset rectangle, including on wide maps. */
static int mm_arrange(mm_label out[4], const float *r, float scale, const pf_size *font, float cs, float sn)
{
    if (!(scale > 0 && scale <= 8) || !(cs >= -1.01f && cs <= 1.01f && sn >= -1.01f && sn <= 1.01f)) return 0;
    float norm = cs*cs+sn*sn;
    if (!(norm > 0.98f && norm < 1.02f)) return 0;
    float w = r[2]-r[0], h = r[3]-r[1];
    if (!(w >= 64*scale && h >= 64*scale && w < 32768 && h < 32768)) return 0;
    float cx = (r[0]+r[2])*0.5f, cy = (r[1]+r[3])*0.5f;
    static const char letters[] = "NESW";
    float dx = sn, dy = -cs;
    for (int i = 0; i < 4; i++) {
        const pf_glyph *g = pf_glyph_for(font,letters[i]);
        float rx = w*0.5f-8*scale-g->w*0.5f, ry = h*0.5f-8*scale-g->h*0.5f;
        float ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
        float t = ax > 0.00001f ? rx/ax : 1e9f;
        if (ay > 0.00001f && ry/ay < t) t = ry/ay;
        out[i].x = snap(cx+dx*t-g->w*0.5f)-g->x;
        out[i].y = snap(cy+dy*t-g->h*0.5f)-g->y;
        float next = -dy; dy = dx; dx = next;  /* clockwise: N, E, S, W */
    }
    return 1;
}

static void mm_draw(pdraw *d, const pf_size *font, const mm_label label[4])
{
    static const char letters[] = "NESW";
    for (int i = 0; i < 4; i++) {
        char text[2] = {letters[i],0};
        pd_text(d,font,label[i].x+1,label[i].y+1,text,GP_TEXT_2);
        pd_text(d,font,label[i].x,label[i].y,text,GP_LINE_0);
    }
}

#endif
