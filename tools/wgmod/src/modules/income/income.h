/* Purchase-button points and per-tick income, build 131544. Requires config.h, game_api.h and patch.h.
 * Only the three integer-format calls in ProdMenu::Update are redirected. The
 * original update retains its queued-spend calculation, mode-specific additions,
 * localisation, revision checks and no-income / team visibility rules.
 * The shared command-zone income is the team total divided by the team's player count
 * with an integer division (0xC1D9F0). A sim-side call redirect records the dividend
 * and divisor, so the button can show the exact share (rounded to a tenth).
 */
#ifndef WGMOD_INCOME_H
#define WGMOD_INCOME_H

#include "lib/record_table.h"

#define GameAlloc          ((fn_alloc)0x00528A20)
#define FmtStringCtor      ((fn_ptr_ptr)0x004E6B00)
#define TextFromParametric ((fn_ptr_ptr)0x007310B0)
#define TextDtor           ((fn_void)0x00732230)
#define VT_ARG_NONE        0x0197E9B4  /* TArgForLocalisedFormat<NotAParameter> */

#define INCOME_VT_TEXT_STRING 0x019FC974u /* lstring format, char[] argument */
#define INCOME_VT_ARG_TEXT    0x0197EB2Cu
#define INCOME_VT_ARG_STRING  0x019FC95Cu
#define IncomeTextCopy ((fn_ptr_ptr)0x00730FE0)
typedef void *(__attribute__((cdecl)) *income_fn_format)(void *, void *, const int *);
#define IncomeFormatInt ((income_fn_format)0x01184CB0)

/* Full signed-int range, including INT_MIN, without float rounding or overflow.
 * tenth is the decimal digit (0..9) of a non-negative value; points always pass 0.
 */
static void income_decimal(char out[14], int value, u32 tenth)
{
    char reverse[10];
    u32 magnitude = value < 0 ? 0u - (u32)value : (u32)value;
    u32 n = 0, at = 0;
    do { reverse[n++] = (char)('0' + magnitude % 10); } while (magnitude /= 10);
    if (value < 0) out[at++] = '-';
    while (n) out[at++] = reverse[--n];
    out[at++] = '.'; out[at++] = (char)('0' + tenth % 10); out[at] = 0;
}

static void *income_text(void *out, void *format, const int *value, u32 tenth)
{
    u32 *obj = GameAlloc(0x44);
    if (!obj) return IncomeFormatInt(out, format, value);
    char decimal[14];
    income_decimal(decimal, *value, tenth);
    /* Native owning parametric text: format at +8 (vtable + 16-byte lstring),
     * string argument at +1C, then eight unused arguments. Both constructors
     * retain/copy their input. No caller stack pointer survives this function.
     * Its native deleting destructor releases both retained values and the 0x44
     * allocation, including when the UI resolves the text on a later frame.
     */
    obj[0] = INCOME_VT_TEXT_STRING; obj[1] = 0;
    obj[2] = INCOME_VT_ARG_TEXT;
    IncomeTextCopy(&obj[3], format);
    obj[7] = INCOME_VT_ARG_STRING;
    FmtStringCtor(&obj[8], decimal);
    for (int i = 9; i < 17; i++) obj[i] = VT_ARG_NONE;
    return TextFromParametric(out, obj);
}

static void *__attribute__((cdecl)) income_format(void *out, void *format, const int *value)
{ return income_text(out, format, value, 0); }

/* ---- Exact shared income ------------------------------------------------------------------
 * Each player's TWargameTacticalBattleTeamDescriptionModule M: every update 0xBC59B5 zeroes
 * M+0x48, 0xBC9772 adds each held zone's income of the team, then 0xBC5E8C calls
 * 0xC1D9F0(M, players), which stores M+0x48 / players (unsigned) into M+0x48 and M+0x4C.
 * M+0x4C reaches the UI module's +0x5C through the IATo3D bridge at M+0xC (0xC1DCC0 ->
 * bridge+0xA8 -> +0xA4 -> buffer+0x5C), the bridge's UI buffers being at +0x18/+0x1C/+0x20.
 * The sim thread publishes the division through a record_table.h.
 */
#define INCOME_SLOTS 64
#define IncomeTeamSplit ((fn_void_int)0x00C1D9F0)
#define IncomeModule    ((fn_ptr_u32)0x0131B2E0)

typedef struct { u32 total, players, share; } income_split_data;
RECORD_TABLE(g_income_split,income_split_data,INCOME_SLOTS);
static const void *g_income_ui; /* UI thread: the module ProdMenu::Update read the income from */

/* Sim thread, replacing the call at 0xBC5E8C. */
static void THISCALL income_split_hook(void *module, int players)
{
    const u8 *m = module;
    u32 total = *(const u32 *)(m + 0x48);
    IncomeTeamSplit(module, players);
    const u8 *b = *(const u8 *const *)(m + 0xC);
    if (!b) return;
    income_split_data d = {total, (u32)players, *(const u32 *)(m + 0x4C)};
    const void *buf[3];
    bridge_buffers(b, buf);
    record_store(&g_income_split, b, buf, &d);
}

/* Tenths digit of value + remainder/players, or 0 when the record does not describe the
 * shown number. value = UI +0x5C (the truncated share) plus the stock mode-2 addition;
 * a carry from rounding up is folded into *value. */
static u32 income_split_tenth(const void *ui, int *value)
{
    income_split_data d;
    if (!record_find(&g_income_split, ui, &d) || !d.players || d.players > 1000) return 0;
    if (d.total / d.players != d.share || *(const u32 *)((const u8 *)ui + 0x5C) != d.share) return 0;
    if (*value < 0 || *value == 0x7FFFFFFF) return 0;
    u32 rem = d.total % d.players;
    u32 tenth = (rem * 20 + d.players) / (2 * d.players); /* nearest tenth, halves up */
    if (tenth == 10) { ++*value; tenth = 0; }
    return tenth;
}

/* UI thread, replacing the income module lookup at 0x11DFEC5. */
static void *THISCALL income_module_hook(void *proxy, u32 key)
{
    void *m = IncomeModule(proxy, key);
    g_income_ui = m;
    return m;
}

/* Non-mode-3 income (0x11DFFD4): shared command-zone income. */
static void *__attribute__((cdecl)) income_format_shared(void *out, void *format, const int *value)
{
    int shown = *value;
    u32 tenth = income_split_tenth(g_income_ui, &shown);
    return income_text(out, format, &shown, tenth);
}

static const u32 g_income_calls[] = {0x011DFE58u, 0x011DFF7Fu, 0x011DFFD4u};

static const wg_fingerprint g_income_guards[] = {
    {0x11DFC50,0x3ED,0xECE280A0u}, /* purchase update: both modes, hidden income and three call sites */
    {0x1184CB0,0xD6,0xCE44060Au}, /* original integer format / allocation-failure fallback */
    {0x528A20,0x33,0xC269119Du}, /* game allocator */
    {0x730FE0,0x38,0xC9CAACEAu}, /* lstring copy / retained format */
    {0x4E6B00,0x3D,0x2CA96AD9u}, /* owning narrow string constructor */
    {0x7310B0,0x2C,0x7A1E8CD2u}, /* parametric lstring constructor */
    {0x19FC974,0x8,0xAB805141u}, /* owning text/string parametric vtable */
    {0x197EB2C,0x14,0xE47BE2C2u}, /* lstring argument vtable */
    {0x19FC95C,0x14,0x8B2F4B49u}, /* string argument vtable */
    {0x197E9B4,0x14,0x95F7E272u}, /* unused argument vtable */
    {0x1187910,0x8B,0x2170D962u}, /* native parametric destructor / 0x44 allocation */
    {0x1174410,0x17D,0x255DE560u}, /* native formatter / argument offsets */
    {0x1187720,0x2F,0x2029B0AAu}, /* native string argument destructor */
    {0xBC9BC0,0x75,0xABF6208Fu}, /* native string argument formatter */
    {0xBC9C40,0x86,0x8B51F457u}, /* native string argument expansion */
    {0x928F00,0x7B,0x70F1CF88u}, /* native lstring argument formatter */
    {0x732230,0x26,0xAA7374E0u}, /* lstring destructor */
};

/* Exact shared income: sim-side division call and UI-side module lookup. */
#define INCOME_SPLIT_CALL  0x00BC5E8Cu /* call 0xC1D9F0 */
#define INCOME_MODULE_CALL 0x011DFEC5u /* call 0x131B2E0, income module */
static const wg_fingerprint g_income_split_guards[] = {
    {0xC1D9F0,0x2E,0x5BCF9F7Du}, /* M+0x48 / players -> M+0x48, M+0x4C */
    {0xBC5DBF,0xDB,0xE4AA8D66u}, /* per-player module, team player count, division call */
    {0xBC59A0,0x1A,0x69279CC8u}, /* per-update reset call */
    {0xBC96C9,0xCA,0x2A3241AAu}, /* held zone income added to allied players' modules */
    {0xC14790,0xA,0xCDBB884Au}, /* M+0x48 += income */
    {0xC19C50,0x8,0x79917E8Cu}, /* M+0x48 = 0 */
    {0xC1DCC0,0x58,0x7C6D565Bu}, /* M+0x4C -> bridge (M+0xC) +0xA8 */
    {0x1352360,0x76,0xED26BF22u}, /* bridge +0xA8 -> +0xA4 */
    {0x1353050,0x70,0x3DAF1354u}, /* bridge +0xA4 -> UI buffer (+0x18) +0x5C */
    {0x131B2E0,0x67,0xCCEF330Cu}, /* proxy module lookup */
};

static void install_income(void)
{
    if (!g_income_decimals) return;
    if (!images_match(g_income_guards,sizeof g_income_guards/sizeof g_income_guards[0])) {
        log_s("dui: decimal points/income disabled (build/layout fingerprint mismatch)\n");
        return;
    }
    int split = images_match(g_income_split_guards,sizeof g_income_split_guards/sizeof g_income_split_guards[0]);
    if (!split) log_s("dui: exact shared income disabled (build/layout fingerprint mismatch)\n");
    patch_call(g_income_calls[0], (void *)income_format);
    patch_call(g_income_calls[1], (void *)income_format);
    patch_call(g_income_calls[2], split ? (void *)income_format_shared : (void *)income_format);
    if (split) {
        patch_call(INCOME_SPLIT_CALL, (void *)income_split_hook);
        patch_call(INCOME_MODULE_CALL, (void *)income_module_hook);
    }
}

#endif
