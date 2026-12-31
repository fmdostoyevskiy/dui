/* Rendering, build 131544. Uses live render-owned resources inside their callbacks.
 * The owned task lifecycle is in los_render_task.h; no IA pointers/queries here. */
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

static void los_mesh_point(los_mesh_vertex *vertex, float x, float y, float z, u32 colour)
{
    memset(vertex, 0, sizeof *vertex);
    vertex->position[0] = x; vertex->position[1] = y; vertex->position[2] = z;
    vertex->colour = colour;
    /* The line shader masks V outside its middle stripe and fades solid lines by
     * saturate(U / 13000). V=0 and U=0 each suppress the entire primitive, even with
     * nonzero vertex alpha. Use the stripe center and the fully faded-in distance.
     * Keep extrusion zero to preserve positions and width/dash zero for solid style. */
    vertex->u = 13000.0f;
    vertex->v = 0.5f;
}

static void los_mesh_quad_indices(const los_mesh_allocation *allocation, u32 quad)
{
    static const u32 order[6] = {0, 3, 1, 0, 2, 3}; /* same winding as 1308F70 */
    for (u32 i = 0; i < 6; i++) {
        u32 index = allocation->base_vertex + quad * 4 + order[i];
        if (allocation->short_indices)
            ((unsigned short *)allocation->indices)[quad * 6 + i] = (unsigned short)index;
        else ((u32 *)allocation->indices)[quad * 6 + i] = index;
    }
}

static int los_mesh_allocated(const los_mesh_allocation *allocation, u32 quads)
{
    return allocation->vertices && allocation->indices &&
        (!allocation->short_indices || allocation->base_vertex <= 65536u - quads * 4);
}

#include "los_overlay_draw.h"
#include "los_extras_draw.h"
#include "orders.h"

#include "los_render_task.h"
