/* Unit orders, and bought units on their way: its settings in dui.ini and on the options page. Requires module.h. */
#ifndef WGMOD_ORDERS_CONFIG_H
#define WGMOD_ORDERS_CONFIG_H

static int g_orders = 1;         /* [orders] enabled: own selected units' current and queued orders (orders.h) */
static int g_orders_always;      /* [orders] always: every own unit's, selected or not */
static u32 g_orders_always_opacity = 100;   /* [orders] always_opacity: percent, of units that are not selected */
static int g_orders_incoming = 1; /* [orders] incoming: arrows for bought units that have not come yet (incoming.h) */

static void orders_config(const char *path)
{
    g_orders = (int)GetPrivateProfileIntA("orders", "enabled", 1, path) != 0;
    g_orders_always = (int)GetPrivateProfileIntA("orders", "always", 0, path) != 0;
    g_orders_always_opacity = GetPrivateProfileIntA("orders", "always_opacity", 100, path);
    if (g_orders_always_opacity < 10 || g_orders_always_opacity > 100) g_orders_always_opacity = 100;
    g_orders_incoming = (int)GetPrivateProfileIntA("orders", "incoming", 1, path) != 0;
}

static const st_row orders_rows[] = {
    ST_SWITCH(ST_FIELD,70,"ORDERS AND ARTILLERY","orders","enabled","Unit orders","The current order's route, then the queued ones.",ST_RESTART,g_orders,&g_los_overlay),
    ST_SWITCH(ST_FIELD,80,"ORDERS AND ARTILLERY","orders","always","Always show orders","All your units. Off: selected ones, fading out once deselected.",ST_LIVE,g_orders_always,&g_orders),
    ST_STEPS(ST_FIELD,90,"ORDERS AND ARTILLERY","orders","always_opacity","Strength when not selected","Lower values make the orders of units that are not selected fainter.",ST_PERCENT,g_orders_always_opacity,&g_orders_always,0,0,20,100,10),
    ST_SWITCH(ST_FIELD,100,"ORDERS AND ARTILLERY","orders","incoming","Bought units on their way","A dashed arrow, blue or red as your side, from where they will enter to where you sent them.",ST_LIVE,g_orders_incoming,&g_orders),
    ST_TINT(ST_COLORS,20,"ORDERS","colors","move","Move","A move, by the shortest way.",CO_MOVE,&g_orders),
    ST_TINT(ST_COLORS,30,"ORDERS","colors","fast_move","Fast move","A move by road.",CO_FAST,&g_orders),
    ST_TINT(ST_COLORS,40,"ORDERS","colors","reverse","Reverse","Driving backwards.",CO_REVERSE,&g_orders),
    ST_TINT(ST_COLORS,50,"ORDERS","colors","attack_move","Attack-move","Moving, and stopping to fire.",CO_HUNT,&g_orders),
    ST_TINT(ST_COLORS,60,"ORDERS","colors","attack","Attack","The line to the target of an attack order.",CO_ATTACK,&g_orders),
    ST_TINT(ST_COLORS,70,"ORDERS","colors","unload","Unload","Where passengers get out.",CO_UNLOAD,&g_orders),
    ST_TINT(ST_COLORS,80,"ORDERS","colors","load","Load","On the way into a transport.",CO_LOAD,&g_orders),
    ST_TINT(ST_COLORS,90,"ORDERS","colors","altitude","Land, climb and descend","The circle around the helicopter.",CO_ALTITUDE,&g_orders),
    ST_TINT(ST_COLORS,100,"ORDERS","colors","evacuate","Evacuate","The circle where a plane is sent home.",CO_EVACUATE,&g_orders),
    ST_TINT(ST_COLORS,110,"ORDERS","colors","supply","Supply","On the way to resupply.",CO_SUPPLY,&g_orders),
    ST_TINT(ST_COLORS,120,"ORDERS","colors","other","Any other order","Orders without a colour of their own.",CO_OTHER,&g_orders),
    ST_TINT(ST_COLORS,130,"BOUGHT UNITS","colors","bought_blue","Bought units, left side","When your team is on the left of the score.",CO_BOUGHT_BLUE,&g_orders_incoming),
    ST_TINT(ST_COLORS,140,"BOUGHT UNITS","colors","bought_red","Bought units, right side","When your team is on the right of the score.",CO_BOUGHT_RED,&g_orders_incoming),
};

#endif
