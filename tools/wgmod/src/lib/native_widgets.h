/* The game's own widgets: drawing, layout and placing (UI thread). */
#ifndef WGMOD_NATIVE_WIDGETS_H
#define WGMOD_NATIVE_WIDGETS_H

#define NW_VT_KIDS      0x010C4DC0   /* the draw-children method (+28) of a container's vtable */
#ifndef WB_TEST
#define WbLayout        ((fn_void)0x010C4250) /* Layout(w): parent first if dirty, own rect, children; sets +0x26 bit 3 */
#endif
#define NW_CHILDREN ((fn_panel_draw)0x010C4B90)
typedef void (THISCALL *nw_rect_fn)(void *, const float *);
#define NW_SET_RECT   ((nw_rect_fn)0x010C3D20)   /* SetRect(w, r): +0x14 = r, laid out, children re-laid out */
#define NW_INVALIDATE ((fn_void_int)0x010C11A0)  /* Invalidate(w, 0): lay w out again before its next draw */

#endif
