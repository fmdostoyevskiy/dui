/* Ribbons on the ground with the soft edges of the boundary and the grid (los_soft_draw.h): order lines, arrowheads, circles,
 * artillery rings, weapon ranges. Their hard edges showed as steps, and crawled as the camera moved. */
#ifndef WGMOD_LOS_RIBBON_H
#define WGMOD_LOS_RIBBON_H

/* A place along a ribbon: across is of length 1 and to the right of the way, tilt how much the ground rises
 * that way; pull: the share of its distance to the camera
 * it is drawn nearer. */
typedef struct { float at[3], across[2], half, tilt, pull; u32 colour; } los_ribbon_row;
enum { LOS_RIBBON_START = 1, LOS_RIBBON_END = 2 };      /* these ends are soft too */
static struct { float camera[16], eye[3], most; } g_los_ribbon;

/* Then los_ribbon as often as wanted, and los_soft_flush. */
static void los_ribbon_begin(void *batch, float units)
{
    int known = los_record_camera(g_los_ribbon.camera);
    los_soft_begin(batch,known ? g_los_ribbon.camera : 0,LOS_DRAW_FILL);      /* no pull of its own */
    g_los_soft_out.white = 0xFFFFFF;                                          /* and white is white */
    los_line_view(g_los_soft_out.camera);
    if (!view_eye(g_los_ribbon.eye,GetTickCount())) g_los_ribbon.eye[0] = 2e9f;
    g_los_ribbon.most = units*LOS_LINE_PIXEL_MAX;
}

/* Both ends beyond the same side of the screen. */
static int los_ribbon_unseen(const float *m, const float *a, const float *b)
{
    u32 out[2];
    for (u32 k = 0; k < 2; k++) {
        const float *p = k ? b : a;
        float x = p[0]*m[0]+p[1]*m[4]+p[2]*m[8]+m[12], y = p[0]*m[1]+p[1]*m[5]+p[2]*m[9]+m[13];
        float w = p[0]*m[3]+p[1]*m[7]+p[2]*m[11]+m[15], edge = w*LOS_CULL_MARGIN;
        out[k] = (u32)(x > edge) | (u32)(x < -edge) << 1 | (u32)(y > edge) << 2 | (u32)(y < -edge) << 3 | (u32)(w <= 0) << 4;
    }
    return (out[0] & out[1]) != 0;
}

/* The row's points into the batch; clear: as the far side of a soft end, moved by dx, dy. */
static u32 los_ribbon_points(const los_ribbon_row *r, u32 points, int clear, float dx, float dy)
{
    u32 first = g_los_soft_out.points, rgb = r->colour & 0xFFFFFF;
    los_line_edge e = {r->half,r->half,1};
    if (points == 4) {
        float pixel = los_line_pixel_across(r->at,r->across[0],r->across[1],g_los_ribbon.most);
        if (r->half > 0) e = los_line_edge_of(r->half,pixel);
        else { e.outer = pixel*.5f; e.inner = 0; }      /* an arrowhead's point */
    }
    u32 full = clear ? rgb : (u32)((float)(r->colour >> 24)*e.part+.5f) << 24 | rgb;
    for (u32 i = 0; i < points; i++) {
        float off = los_line_off(&e,points,i);
        float v[3] = {r->at[0]+dx+r->across[0]*off,r->at[1]+dy+r->across[1]*off,r->at[2]+r->tilt*off+26};
        if (g_los_ribbon.eye[0] < 1e9f) los_pulled(v,g_los_ribbon.eye,r->pull);
        los_soft_point(0,v[0],v[1],v[2]-26,los_line_clear(points,i) ? rgb : full);
    }
    return first;
}

static int los_ribbon(const los_ribbon_row *r, u32 n, u32 caps)
{
    const float *m = g_los_soft_out.camera;
    u32 points = m ? 4 : 2, last = 0, flushes = 0;
    int joined = 0;
    for (u32 i = 0; i+1 < n; i++) {
        if (m && los_ribbon_unseen(m,r[i].at,r[i+1].at)) { joined = 0; continue; }
        if (!los_soft_room(points*4,(points-1)*3)) return 0;
        if (flushes != g_los_soft_out.flushes) joined = 0;
        u32 from = joined ? last : los_ribbon_points(&r[i],points,0,0,0);
        float dx = r[i+1].at[0]-r[i].at[0], dy = r[i+1].at[1]-r[i].at[1], length = wg_sqrt(dx*dx+dy*dy);
        int start = m && !i && (caps & LOS_RIBBON_START), end = m && i+2 == n && (caps & LOS_RIBBON_END);
        if (!(length > 1e-3f)) start = end = 0; else { dx /= length; dy /= length; }
        if (start) {
            float pixel = los_line_pixel_across(r[i].at,dx,dy,g_los_ribbon.most);
            los_line_quads(los_ribbon_points(&r[i],points,1,-dx*pixel,-dy*pixel),from,points,0);
        }
        last = los_ribbon_points(&r[i+1],points,0,0,0);
        los_line_quads(from,last,points,0);
        if (end) {
            float pixel = los_line_pixel_across(r[i+1].at,dx,dy,g_los_ribbon.most);
            los_line_quads(last,los_ribbon_points(&r[i+1],points,1,dx*pixel,dy*pixel),points,0);
        }
        joined = 1; flushes = g_los_soft_out.flushes;
    }
    return 1;
}

/* The row a pair of points stands for, left and right of the way. */
static void los_ribbon_pair(los_ribbon_row *r, const los_overlay_point *p, u32 colour, float pull)
{
    float x = p[1].position[0]-p[0].position[0], y = p[1].position[1]-p[0].position[1], width = wg_sqrt(x*x+y*y);
    for (u32 k = 0; k < 3; k++) r->at[k] = (p[0].position[k]+p[1].position[k])*.5f;
    r->across[0] = width > 0 ? x/width : 0; r->across[1] = width > 0 ? y/width : 0;
    r->tilt = width > 0 ? (p[1].position[2]-p[0].position[2])/width : 0;
    r->half = width*.5f; r->pull = pull; r->colour = colour;
}
#endif
