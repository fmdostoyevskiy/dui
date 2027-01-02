/* What a module is: one wg_module that names its settings, its rows on the options page, its installer and its switch.
 * The list is modules/list.h; the core (wgmod.c) walks it. Requires u32. */
#ifndef WGMOD_MODULE_H
#define WGMOD_MODULE_H

#include "text.h"
#include "version.h"
#include "colors.h"
#include "modules/list.h"

/* ---- a row of the options page ---- */

enum { ST_TOGGLE, ST_PERCENT, ST_METRES, ST_NUMBER, ST_THOUSANDTHS, ST_CHOICE, ST_COLOR };
enum { ST_LIVE, ST_RESTART };
/* The sub-tabs. START also has every ST_MAIN row. */
enum { ST_START, ST_PANELS, ST_LABELS, ST_SIGHT, ST_ORDERS, ST_ARTILLERY, ST_LOG, ST_COLORS, ST_SUBS,
       ST_HUD = ST_PANELS, ST_FIELD = ST_SIGHT, ST_EVENTS = ST_LOG };   /* as library 1.0 called them */

typedef struct {
    int sub, place;               /* the sub-tab it is on, and its place there: the rows of all modules are put in this order */
    const char *group;            /* the heading it is under, or 0; rows of one heading follow each other */
    const char *section, *key;    /* in dui.ini */
    const char *label, *hint;
    int kind, when;
    u32 *value;                   /* what runs now */
    const int *needs;             /* the feature it belongs to, itself a row: this one is greyed while that is off */
    const char *zero;             /* shown for 0, or 0 */
    const char *unit;             /* ST_THOUSANDTHS: the unit the thousandths are of */
    const char *const *names, *const *ini;   /* ST_CHOICE: shown, and written to dui.ini */
    u32 lo, hi, step;             /* evenly spaced steps, or */
    u32 list[8], listed;          /* the steps themselves, ascending */
    int main;                     /* the switch of a whole feature */
} st_row;

/* tests/check-settings.py reads these lines: one macro per row, the arguments in this order. */
#define ST_TINT(sub,place,group,section,key,label,hint,which,needs) \
    {sub,place,group,section,key,label,hint,ST_COLOR,ST_LIVE,&g_co[which],needs,0,0,0,0,0,0,1,{0},0,0}
#define ST_SWITCH(sub,place,group,section,key,label,hint,when,var,needs) \
    {sub,place,group,section,key,label,hint,ST_TOGGLE,when,(u32 *)&var,needs,0,0,0,0,0,1,1,{0},0,0}
/* A switch for a whole feature: it stands out on its sub-tab and is on START as well, with the way there. */
#define ST_MAIN(sub,place,group,section,key,label,hint,when,var,needs) \
    {sub,place,group,section,key,label,hint,ST_TOGGLE,when,(u32 *)&var,needs,0,0,0,0,0,1,1,{0},0,1}
#define ST_STEPS(sub,place,group,section,key,label,hint,kind,var,needs,zero,unit,lo,hi,step) \
    {sub,place,group,section,key,label,hint,kind,ST_LIVE,&var,needs,zero,unit,0,0,lo,hi,step,{0},0,0}
#define ST_LIST(sub,place,group,section,key,label,hint,kind,var,needs,zero,unit,count,...) \
    {sub,place,group,section,key,label,hint,kind,ST_LIVE,&var,needs,zero,unit,0,0,0,0,0,{__VA_ARGS__},count,0}
#define ST_PICK(sub,place,group,section,key,label,hint,var,names,ini,last) \
    {sub,place,group,section,key,label,hint,ST_CHOICE,ST_RESTART,&var,0,0,0,names,ini,0,last,1,{0},0,0}

/* ---- the module ---- */

#define WG_GUARD_TABLES 5
typedef struct { const struct wg_fingerprint *at; u32 n; } wg_guards;

typedef struct {
    u32 library;                         /* the library version it was made for (version.h): WG_LIBRARY_AT(1,0), or WG_LIBRARY
                                          * for one that comes with the library. Another one keeps it off */
    void (*config)(const char *ini);     /* reads its settings; before anything is installed */
    const st_row *rows; u32 row_count;   /* WG_ROWS(..): its settings on the options page */
    int *on;                             /* its switch; 0 for one without. Off: nothing below happens, and the log says so */
    wg_guards guards[WG_GUARD_TABLES];   /* {WG_GUARDS(..), ..}: the game's code and tables it was written against
                                          * (patch.h), its own and those of the library it uses. One that differs
                                          * switches the module off */
    void (*install)(void);               /* stages its hooks and patches (patch.h) and adds its handlers (handlers.h) */
    void (*installed)(int ok);           /* after that transaction; ok 0: it was rolled back and the module disabled */
    void (*disable)(void);               /* more to clear than the switch: from now on its hooks only forward to the game */
    u32 needs;                           /* WG_NEEDS(..): the modules that take this one along when they are disabled */
    u32 uses;                            /* the same, but it goes on without them, with less */
    int service;                         /* hooks for others: installed only when a module that is on needs or uses it */
} wg_module;
#define WG_NEEDS(id) (1u << WF_##id)
#define WG_ROWS(table) .rows = table, .row_count = sizeof table/sizeof table[0]
#define WG_GUARDS(table) {table, sizeof table/sizeof table[0]}

static const wg_module *g_modules[WF_COUNT];   /* by id; filled in modules/modules.h */

#endif
