/* Rendering, build 131544. Uses live render-owned resources inside their callbacks.
 * The owned task lifecycle is in los_render_task.h; no IA pointers/queries here. */
#ifndef WGMOD_LOS_MESH_H
#define WGMOD_LOS_MESH_H

typedef struct {
    float position[3];
    u32 colour;
    float u, v, extrude[2], width, dash;
} los_mesh_vertex;
typedef struct {
    u32 vertices, indices, short_indices, base_vertex, handle;
} los_mesh_allocation;
typedef void (THISCALL *fn_los_mesh_allocate)(void *, los_mesh_allocation *, u32, u32, u32, u32);
typedef void (THISCALL *fn_los_mesh_commit)(void *, u32);
_Static_assert(sizeof(los_mesh_vertex) == 0x28, "Fire Pos. vertex stride");
_Static_assert(sizeof(los_mesh_allocation) == 0x14, "Fire Pos. allocation result");

/* The line shader (LoS.cg) adds a vertex's colour to the picture as light: the frame is linear until the end, when the post
 * processing raises it to 1/2.2, and nothing turns our colours into light first. So every channel came out far too bright,
 * and the darker ones the most: violet as lilac, blue as white. Its solid style also covers the ground by half at most.
 * With [los] true_colours the colour is turned into light here, and the vertex picks the shader's dashed style, held in the
 * middle of a dash: that one puts out colour and alpha as they are, blended as colour+ground*(1-alpha).
 * LOS_LIGHT: how much light full brightness is. The exposure follows the scene and only the GPU knows it, so this is a
 * middle value; the map's own tint stays. White is left as it was: the grid and the boundary were tuned with it.
 * From DUI-karolcha-edition; notes: tools/re/los-notes.md, Colours. */
#define LOS_LIGHT 0.3f
#define LOS_TEXT_LIGHT 0.6f  /* captions: thin strokes on a dark plate, white ones too (the solid style all but loses their soft edges) */
#define LOS_DASH_U 4387.5f   /* fract(2*U/13000-0.5) = 0.175, where a dash covers fully */
static int g_los_text;       /* render thread: what is drawn now is a caption's glyphs (los_overlay_label_glyph) */
static int los_mesh_white(u32 argb) { return (argb >> 16 & 0xFF) >= 0xF0 && (argb >> 8 & 0xFF) >= 0xF0 && (argb & 0xFF) >= 0xF0; }
static u32 los_mesh_light(u32 argb, float light)
{
    u32 a = argb >> 24, out = a << 24;
    for (u32 shift = 0; shift < 24; shift += 8) {
        float c = (float)(argb >> shift & 0xFF)/255;
        out |= (u32)(c*c*(.8f+.2f*c)*light*(float)a+.5f) << shift;      /* within 0.01 of c^2.2 */
    }
    return out;
}

static void los_mesh_point(los_mesh_vertex *vertex, float x, float y, float z, u32 colour)
{
    static const los_mesh_vertex blank;
    *vertex = blank;                     /* stores, no call: there are a hundred thousand in a frame */
    vertex->position[0] = x; vertex->position[1] = y; vertex->position[2] = z;
    vertex->colour = colour;
    /* The line shader masks V outside its middle stripe and fades solid lines by
     * saturate(U / 13000). V=0 and U=0 each suppress the entire primitive, even with
     * nonzero vertex alpha. Use the stripe center and the fully faded-in distance.
     * Keep extrusion zero to preserve positions and width/dash zero for solid style. */
    vertex->u = 13000.0f;
    vertex->v = 0.5f;
    if (g_los_true_colours && (g_los_text || !los_mesh_white(colour))) {
        /* Most points have the colour of the one before. Render thread only. */
        static struct { u32 colour; int text; u32 light; } last;
        if (last.colour != colour || last.text != g_los_text) {
            last.colour = colour; last.text = g_los_text;
            last.light = los_mesh_light(colour,g_los_text ? LOS_TEXT_LIGHT : LOS_LIGHT);
        }
        vertex->colour = last.light;
        vertex->u = LOS_DASH_U; vertex->width = 1;   /* the shader's style: 0 solid, 1 dashed */
    }
}

/* corner: where the quad's four corners are among the allocation's vertices. */
static void los_mesh_quad_corners(const los_mesh_allocation *allocation, u32 quad, const u8 *corner)
{
    u32 base = allocation->base_vertex, a = base+corner[0], b = base+corner[1], c = base+corner[2], d = base+corner[3];
    if (allocation->short_indices) {                            /* same winding as 1308F70 */
        unsigned short *out = (unsigned short *)allocation->indices+quad*6;
        out[0] = (unsigned short)a; out[1] = (unsigned short)d; out[2] = (unsigned short)b;
        out[3] = (unsigned short)a; out[4] = (unsigned short)c; out[5] = (unsigned short)d;
    } else {
        u32 *out = (u32 *)allocation->indices+quad*6;
        out[0] = a; out[1] = d; out[2] = b; out[3] = a; out[4] = c; out[5] = d;
    }
}

static void los_mesh_quad_indices(const los_mesh_allocation *allocation, u32 quad)   /* each with corners of its own; 64 at most */
{
    u8 first = (u8)(quad*4), corner[4] = {first,(u8)(first+1),(u8)(first+2),(u8)(first+3)};
    los_mesh_quad_corners(allocation,quad,corner);
}

static int los_mesh_allocated(const los_mesh_allocation *allocation, u32 vertices)
{
    return allocation->vertices && allocation->indices &&
        (!allocation->short_indices || allocation->base_vertex <= 65536u - vertices);
}

#include "los_record.h"
#include "los_build.h"
#include "los_soft.h"
#include "los_overlay_draw.h"
#include "los_extras_draw.h"
#include "modules/orders/orders.h"

#include "los_render_task.h"

#endif
