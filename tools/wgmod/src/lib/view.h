#ifndef WG_VIEW_H
#define WG_VIEW_H
/* Which way ground captions read upright on screen: they turn by the native minimap's rotation, so with
 * RotateCameraSnap90 they move in the same quarter turns as the map, and with RotateWithCamera off they keep
 * the world frame. The UI thread writes the snapshot from the minimap widget (view_follow_minimap); the
 * producers on the IA thread lay their ground captions out in it. Values only, no pointers.
 *
 * Axes are {right x, right y, down x, down y}: unit ground directions that run toward screen right
 * and screen bottom. With no minimap seen yet they are the world's own, +x right and +y down, the frame
 * every caption used before (los_labels_draw.h: text top at world -y). */
static volatile float g_view_right[2] = {1,0};

/* Minimap widget +0xD0 is the applied map rotation in radians (snap transition included). Native Draw derives
 * it with 0x53D7E0 from (0,-1) to the camera's ground direction f (camera +0x194/+0x198): theta =
 * -sign(f.x)*acos(-f.y), so the direction facing screen top is (-sin theta, -cos theta). Screen right is that
 * turned a quarter back from +y (view_axes), (cos theta, -sin theta); theta 0 is the world frame. See
 * tools/re/minimap-notes.md. */
static void view_set_angle(float theta)
{
    if (!(theta > -100 && theta < 100)) return;
    float c, s;
    __asm__("fsincos" : "=t"(c), "=u"(s) : "0"(theta));
    g_view_right[0] = c; g_view_right[1] = -s;
}

static void view_axes(float *axes)
{
    float x = g_view_right[0], y = g_view_right[1], squared = x*x+y*y;
    /* The two words are written apart: renormalise a torn pair, fall back on a bad one. */
    if (!(squared > .25f && squared < 4)) { x = 1; y = 0; squared = 1; }
    float length = wg_sqrt(squared);
    x /= length; y /= length;
    /* Screen down is right turned a quarter toward +y: at the world frame, (1,0) gives (0,1). A camera turn
     * is a rotation, so the same turn holds at every heading. */
    axes[0] = x; axes[1] = y; axes[2] = -y; axes[3] = x;
}

/* Turned by more than about half a degree: worth re-laying the captions. */
static int view_axes_moved(const float *a, const float *b)
{ return a[0]*b[0]+a[1]*b[1] < .99996f; }

/* The camera's eye in world coordinates, for ground ribbons that pull toward it (orders.h). The UI thread
 * writes it from the camera's world-to-clip matrix (camera.h); the render thread reads it. Three
 * words written apart: a torn read mixes two nearby frames' eyes, which only moves a ribbon by its pull's share
 * of the camera's step. */
static volatile float g_view_eye[3];
static volatile u32 g_view_eye_tick, g_view_eye_set;
static int g_view_camera_ok;   /* install_orders: the camera chain's layouts match this build */

/* m is row-vector world-to-clip (clip = (p,1)*m, as ep_on_screen). A perspective eye is the one point whose clip
 * x, y and w are all 0: three planes, solved by Cramer's rule. 0 for a singular (orthographic) matrix. */
static int view_eye_from_matrix(const float *m, float *eye)
{
    static const u32 col[3] = {0,1,3};
    float a[3][3], b[3];
    for (u32 r = 0; r < 3; r++) {
        for (u32 i = 0; i < 3; i++) a[r][i] = m[i*4+col[r]];
        b[r] = -m[12+col[r]];
    }
    float det = a[0][0]*(a[1][1]*a[2][2]-a[1][2]*a[2][1])-a[0][1]*(a[1][0]*a[2][2]-a[1][2]*a[2][0])+
                a[0][2]*(a[1][0]*a[2][1]-a[1][1]*a[2][0]);
    if (!(det > 1e-20f || det < -1e-20f)) return 0;
    for (u32 k = 0; k < 3; k++) {
        float c[3][3];
        for (u32 r = 0; r < 3; r++) for (u32 i = 0; i < 3; i++) c[r][i] = i == k ? b[r] : a[r][i];
        eye[k] = (c[0][0]*(c[1][1]*c[2][2]-c[1][2]*c[2][1])-c[0][1]*(c[1][0]*c[2][2]-c[1][2]*c[2][0])+
                  c[0][2]*(c[1][0]*c[2][1]-c[1][1]*c[2][0]))/det;
        if (!(eye[k] > -1e9f && eye[k] < 1e9f)) return 0;
    }
    return 1;
}

/* The same snapshot's world-to-clip matrix, and the HUD root's size in pixels (rail.h; without the
 * rail camera.h's), so the render thread can
 * tell how big a ground caption shows on screen (artillery.h). A torn copy mixes two nearby frames' matrices: a
 * caption may pick its neighbouring font size for one frame. */
static volatile float g_view_clip[16], g_view_screen[2];

static void view_set_camera(const float *m, u32 tick)
{
    float eye[3];
    if (!view_eye_from_matrix(m,eye)) return;
    for (u32 i = 0; i < 3; i++) g_view_eye[i] = eye[i];
    for (u32 i = 0; i < 16; i++) g_view_clip[i] = m[i];
    g_view_eye_tick = tick; g_view_eye_set = 1;
}

static void view_set_screen(float w, float h)
{
    if (w > 100 && w < 20000 && h > 100 && h < 20000) { g_view_screen[0] = w; g_view_screen[1] = h; }
}

/* Pixels on screen between two world points, both in front of the camera; 0 without a recent camera and screen. */
static float view_screen_distance(const float *a, const float *b, u32 now)
{
    if (!g_view_eye_set || now-g_view_eye_tick > 1000 || !(g_view_screen[0] > 0)) return 0;
    float m[16], s[2][2];
    for (u32 i = 0; i < 16; i++) m[i] = g_view_clip[i];
    for (u32 k = 0; k < 2; k++) {
        const float *p = k ? b : a;
        float c[4];
        for (u32 i = 0; i < 4; i++) c[i] = p[0]*m[i]+p[1]*m[4+i]+p[2]*m[8+i]+m[12+i];
        if (!(c[3] > 1e-6f)) return 0;
        s[k][0] = c[0]/c[3]*g_view_screen[0]/2; s[k][1] = c[1]/c[3]*g_view_screen[1]/2;
    }
    float dx = s[1][0]-s[0][0], dy = s[1][1]-s[0][1], squared = dx*dx+dy*dy;
    if (!(squared < 1e12f)) return 0;
    float length = wg_sqrt(squared);
    return length;
}

/* How big things look, as of one moment: a pixel covers (x,y,z,1).w * k world units across the line of sight. */
typedef struct { float w[4], k; int ok; } view_lens;
static void view_lens_get(view_lens *o, u32 now)
{
    o->ok = 0;
    if (!g_view_eye_set || now-g_view_eye_tick > 1000 || !(g_view_screen[1] > 0)) return;
    float up = 0;
    for (u32 i = 0; i < 4; i++) { o->w[i] = g_view_clip[i*4+3]; if (i < 3) up += g_view_clip[i*4+1]*g_view_clip[i*4+1]; }
    if (!(up > 1e-20f)) return;
    o->k = 2/(wg_sqrt(up)*g_view_screen[1]); o->ok = 1;
}
/* 0 when unknown or behind the camera. */
static float view_pixel(const view_lens *l, float x, float y, float z)
{
    if (!l->ok) return 0;
    float w = x*l->w[0]+y*l->w[1]+z*l->w[2]+l->w[3];
    return w > 0 && w < 1e12f ? w*l->k : 0;
}

/* The newest eye if one was written within the last second. */
static int view_eye(float *eye, u32 now)
{
    if (!g_view_eye_set || now-g_view_eye_tick > 1000) return 0;
    for (u32 i = 0; i < 3; i++) eye[i] = g_view_eye[i];
    return 1;
}
#endif
