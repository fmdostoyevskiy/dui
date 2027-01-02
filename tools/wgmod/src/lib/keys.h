/* Which keys are down, from the game's own key table, never from Windows. TUserInputAdapter_Win (singleton
 * pointer at 20159A0, stored by its constructor at 7C543F) keeps one byte per key at +18+1+key. Only its
 * message pump writes them, on the window thread (7CB140); 7CB3C0 keeps A4 (left Alt) in step with
 * GetKeyboardState after every key message and 7CB4E0 clears every key when the window loses focus.
 * A byte read is safe from any thread and free of Windows calls.
 * GetAsyncKeyState was polled there before; a thread's first USER32 call makes it a Windows input
 * thread, the suspected reason an IME took over one tester's keyboard whenever LoS was enabled.
 * The table knows the left and the right Shift, Ctrl and Alt (A0..A5), never the one for both (10..12). */
#ifndef WGMOD_KEYS_H
#define WGMOD_KEYS_H

static u8 *const *g_input_adapter = (u8 *const *)0x020159A0;
static short WINAPI game_key_state(int key)      /* as GetAsyncKeyState */
{
    const u8 *adapter = *g_input_adapter;
    return key > 0 && key < 256 && heap_ptr(adapter) && adapter[0x18+1+key] ? (short)0x8000 : 0;
}
static int key_down(u32 key) { return (game_key_state((int)key) & 0x8000) != 0; }

/* For the installers: the input adapter singleton, its use by the window procedure, the keyboard object at +18 and the
 * left Alt byte the pump keeps current. */
static int keys_match(void)
{
    static const wg_fingerprint guards[] = {
        {0x7C543F,0x6,0xA576FCEBu}, {0x7D1B00,0x24,0xCCA18B88u}, {0x7CBE95,0xA,0xB4CBD34Fu}, {0x7CB3C0,0x79,0xD7893AF0u},
        {0x7CC2E4,0x10,0x05F4C091u}
    };
    return images_match(guards,sizeof guards/sizeof guards[0]);
}

#endif
