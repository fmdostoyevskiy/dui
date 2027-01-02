/* What other modules put on the rail at the right edge of the screen. The rail (modules/rail) knows only what is listed
 * here; without it nobody asks for any of this. A module adds its part in its installer. Everything is called on the
 * HUD's thread, behind the module's own guard. */
#ifndef WGMOD_RAIL_PARTS_H
#define WGMOD_RAIL_PARTS_H

/* ---- a page: what the players button opens after the roster, a list of timed lines ---- */

#define RAIL_LINES 20
#define RAIL_TEXT 192
typedef struct {
    u32 id;                  /* given back for a click; another one once the line says something else */
    u32 time_ms, count;      /* shown as a clock, and as "x3" from two on */
    int clickable, bad;      /* bad: in red */
    char text[RAIL_TEXT];
} rail_line;
typedef struct { rail_line line[RAIL_LINES]; u32 count; } rail_lines;

typedef struct {
    u32 feature;
    const int *on;
    const char *button, *tip, *title, *empty;   /* on the button while it is open, in the button's tip, its heading, no lines */
    void (*lines)(rail_lines *out);               /* newest first */
    void (*click)(u32 id);
} rail_page;

/* ---- a tool: while it is open, its buttons take the place of the markers and of the players button ---- */

#define RAIL_TOOL_BUTTONS 5    /* four, and the one below them */
typedef struct {
    u32 feature;
    const char *label[RAIL_TOOL_BUTTONS], *tip[RAIL_TOOL_BUTTONS];
    int (*open)(void);
    u32 (*lit)(void);          /* bit per button that is switched on */
    void (*click)(int button);
} rail_tool;

#define RAIL_PARTS 4
static const rail_page *g_rail_page[RAIL_PARTS];
static const rail_tool *g_rail_tool[RAIL_PARTS];      /* the first open one is shown */

static void rail_page_add(const rail_page *page)
{
    for (u32 i = 0; i < RAIL_PARTS; i++) {
        if (g_rail_page[i] == page) return;
        if (!g_rail_page[i]) { g_rail_page[i] = page; return; }
    }
    log_s("dui: too many pages for the rail\n");
}
static void rail_tool_add(const rail_tool *tool)
{
    for (u32 i = 0; i < RAIL_PARTS; i++) {
        if (g_rail_tool[i] == tool) return;
        if (!g_rail_tool[i]) { g_rail_tool[i] = tool; return; }
    }
    log_s("dui: too many tools for the rail\n");
}

#endif
