/* Whether a battle is on screen. The armory (ShowRoom) shows its units in a 3D scene of its own, with the same
 * tactical feedback proxy and cursor code as a battle, so the battlefield's hooks run there too. The UI roots differ:
 * TUIWargame2InGameMainContainer (ctor 11E8A60, dtor body 11EA500) is built by the in-game bootstrap for every
 * match or replay, TUIWargame2ShowRoomMainContainer (ctor 12C9600) by the armory's. LoS works from the first's
 * construction until it is destroyed or an armory is built. Only the pointer's value is kept, never followed. */
#ifndef WGMOD_LOS_BATTLE_H
#define WGMOD_LOS_BATTLE_H

typedef void *(THISCALL *fn_los_root_ctor)(void *, void *);
typedef void (THISCALL *fn_los_root_dtor)(void *);
static fn_los_root_ctor orig_los_battle_ctor, orig_los_armory_ctor;
static fn_los_root_dtor orig_los_battle_dtor;
static void *volatile g_los_battle;

static void *THISCALL hk_los_battle_ctor(void *root, void *resource)
{
    void *result = orig_los_battle_ctor(root,resource);
    g_los_battle = root;
    return result;
}

static void THISCALL hk_los_battle_dtor(void *root)
{
    /* A new match's root may be up before the old one goes. */
    if (__sync_bool_compare_and_swap(&g_los_battle,root,(void *)0))
        los_controls_end();   /* a new match starts unlatched, also without the rail */
    orig_los_battle_dtor(root);
}

static void *THISCALL hk_los_armory_ctor(void *root, void *resource)
{
    g_los_battle = 0;
    return orig_los_armory_ctor(root,resource);
}

/* Part of the LOS patch transaction: a failed hook turns the whole tool off. */
static int install_los_battle(void)
{
    static const u8 ctor[5] = {0x55,0x8B,0xEC,0x6A,0xFF};
    static const u8 dtor[9] = {0x56,0x8B,0xF1,0xC7,0x06,0xD8,0x24,0xA0,0x01};
    hook(0x11E8A60,ctor,5,(void *)hk_los_battle_ctor,&orig_los_battle_ctor);
    hook(0x11EA500,dtor,9,(void *)hk_los_battle_dtor,&orig_los_battle_dtor);
    hook(0x12C9600,ctor,5,(void *)hk_los_armory_ctor,&orig_los_armory_ctor);
    return orig_los_battle_ctor && orig_los_battle_dtor && orig_los_armory_ctor;
}

#endif
