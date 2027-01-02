# Purchase button: points and income per tick — WarGame3.exe build 131544

The reverse-engineering findings below come from static analysis; nothing here has been tested in game.
The decimal-formatting implementation has host regression coverage (see below). Hypotheses are marked as such.
The button is the one in the far upper left that opens the unit purchase list (`ProdMenu_MainButton`):
it shows the player's points and, next to them, the income per tick (e.g. `79  +7`).

## UI side

Class `TUIWargame2InGameHUDProdMenu` (`Wargame` namespace), vtable `1A0087C`, slot 23 = update `11DFC50`
(called every frame). Constructor/builder `11D8E90` (stores the main button at `this+0x104`, key `ProdMenu_MainButton`).
The update uses the same proxy-module scheme as `panel-notes.md`: `ProxyModule(proxy, key)` is `131B2E0`, the key comes from
the table at `[0x2026170]`, and every module has a revision counter at `+0x8`.

| Step | Address | What |
| --- | --- | --- |
| Player proxy | `118ACA0` | proxy for the local player |
| Refresh trigger | `11DFDCB`..`11DFDED` | module with key `[0x2026170]+0xC0`; if its `+8` revision differs from `this+0x1A4`, redo the text |
| Points | `11DFE12` | `1318D00(table, playerId)`: `[table+0x24]` is a list of 8-byte (playerId, amount) pairs (count `+0x28`); the result is that amount minus every matching pair in the 20-byte entries at `+0x34` (count `+0x38`), each holding a (id, amount) list at `+0xC`/`+0x10`. So the shown value is points minus queued spend. Formatted with the key `HUD_PROD` (`11DFE22`) via `1184CB0`, then pushed to the button text through the target's vtable slot 1 (`11E000A`) |
| Income module | `11DFEB6`..`11DFEC5` | module with key `[0x2026170]+0xC4` (`B1BF80`) on the player proxy |
| Income value | `11DFEDA`/`11DFEDF` | game-mode value is `[[this+0x138]...+0xC]` (`5BFDB0` returns `[x+0x14]`, `[mode+0xC]` compared with 3 and 2). Mode 3 reads module `+0x58`, any other mode reads `+0x5C`. `-1` means no income and hides it |
| Mode 2 extra | `11DFEF4`..`11DFF1A` | adds `+0x30` of a second module (key `+0x1C`) after reading `+0x18` of the key `+0x84` module (`1317C70`, `13173A0`) |
| Income text | `11DFF4C` / `11DFFA1` | mode 3 formats key `HUD_PROINC`, otherwise `HUD_PROCOM`, with the income as `%1`. Skipped when `[this's team record+0x19] != 0` |

## Sim -> UI

`TWargameInGameTeamProductionIATo3D` (vtable `1A136F4`, slots 5/6/9/10 = `131B7A0`, `13521D0`, `1351D90`, `1352F30`)
copies the sim's team-production message into the UI module. The copy at `1352160` does
`ui+0x54 = msg+0x94`, `ui+0x58 = msg+0x9C`, `ui+0x5C = msg+0xA4`; `1353050` does the same per dirty bit
(`msg+0x10` bits 28/29/30 -> the three fields, then `ui+0x4C++`, the revision). So the income on screen is whatever the sim
puts in `msg+0x9C` (mode 3) or `msg+0xA4`. Not found yet: the sim code that computes those two numbers.

## Constants (sim, `TWargameTeamProductionModuleDescriptor`)

`TWargameTunableConstante` in `pc\ndf\patchable\gfx\gdconstanteoriginal.ndfbin` (instance #2) is read by the team production module
(vtable `19AF480`). Its registration is at `C19700`; `C16210` copies it to globals at `203C830`..`203C99C`:

| Field | Offset | Global | Value |
| --- | --- | --- | --- |
| `TimeBeforeEarningCommandPoints` | `+0x30` | `203C830` | 4 (seconds; converted to ticks at `C17550`/`C175E0`) |
| `TimeBeforeEarningConquestPoints` | `+0x34` | `203C834` | 4 |
| `IncomeMultiplierInPercent` | `+0x38` | `203C940` | 0, 60, 80, 100, 120, 140 |
| `DefaultIncomeMultiplierIndex` | `+0x48` | `203C83C` | 3 |
| `MoneyWinLocalisationTokensInEconomyMode` | `+0x4C` | `203C950` | six tokens |
| `MoneyWinPerAllianceInConquestMode` | `+0x5C` | `203C960` | 21 rows x 6 columns |
| `DefaultMoneyWinPerAllianceRateInConquestMode` | `+0x6C` | `203C840` | 3 |

`MoneyWinPerAllianceInConquestMode`: column = income setting index; row 0 is all zeros; at the 100% column rows 1-2 give 7,
rows 3-4 give 14, ... rows 19-20 give 70 (7 x ceil(row/2)); the other columns are that value x 0.6/0.8/1.2/1.4, rounded.
Hypothesis: the row is the number of command zones the team holds (or its score gain), so a `+7` at normal income means row 1 or 2.
In the reference screenshot (Conquest, normal income, team holds two zones, team gain `[+2]`) the button shows `+7`, which fits
row 2 but does not prove it.

## Open

- Sim code that fills `msg+0x9C` / `msg+0xA4`, and what the row index is.
- Which `[mode+0xC]` value is Conquest / Economy / Destruction (3 uses `HUD_PROINC`, the rest `HUD_PROCOM`).
- Text of `HUD_PROD`, `HUD_PROINC`, `HUD_PROCOM` (in the ingame `.dic`, keyed by hash).

## Decimal display in wgmod

`tools/wgmod/src/modules/income/income.h` redirects only the calls to the integer-format factory `1184CB0` at
`11DFE58` (available points), `11DFF7F` (mode 3 income), and `11DFFD4` (other income).
`[income] decimals=1` is the default; `0` keeps the original counters after restart.
One decimal place is displayed (`79.0`, `+7.0`). Points and the mode-3 income are whole numbers in the
sim, so their digit is zero. The other income (`HUD_PROCOM`) is a truncated share; see below.

The hook retains the original localised format and replaces its integer argument with an owning string.
It builds the native 0x44-byte `TParametricLocalisedText<lstring, char[2], ...>` layout:
vtable `19FC974`, refcount `+4`, format argument at `+8` (vtable `197EB2C`, lstring at `+C`),
string argument at `+1C` (vtable `19FC95C`, interned string at `+20`), and eight unused arguments
at `+24`..`+40`. The native string constructor `4E6B00` copies a null-terminated string;
the template's array extent does not limit the retained string's length.
`730FE0` copies/retains the format and `7310B0` puts the parametric object into the output lstring.
The native destructor `1187910` releases both retained arguments and frees the 0x44-byte allocation.
An allocation failure falls back to the original integer factory.

All three call patches install in one transaction, guarded by fingerprints of the full purchase update,
factories, argument layouts and native formatter/destructor routines. The stock update still handles
queued-spending deductions (including clamping available points to zero), revisions, mode-2 extra income,
the `-1` sentinel and team visibility checks. No simulation fields are changed.

`sh tools/wgmod/tests/run-startup.sh` validates the executable fingerprints and three calls, exercises
each redirected call with zero, positive and negative values including both signed-int limits, checks
allocation fallback and patch rollback, and retains/destroys output text through the real native
copy/refcount/destructor paths with mocked allocation and string storage. Native Windows validation
of text appearance, button width and live mode changes remains pending.

## Shared command-zone income (exact share)

The non-mode-3 income (UI `+0x5C`) is a per-player share of the team's zone income, truncated:

| Step | Address | What |
| --- | --- | --- |
| Reset | `BC59B5` -> `C19C50` | every player's `TWargameTacticalBattleTeamDescriptionModule` M: `M+0x48 = 0` |
| Accumulate | `BC9772` -> `C14790` | for each held zone (`BC94D0` second half), its income (`C173D0(..)+0x24`) is added to `M+0x48` of the holder and every allied player |
| Divide | `BC5E8C` -> `C1D9F0(M, n)` | `n = A64D30(team)` (team player count); `M+0x48 = M+0x48 / n` (unsigned `div`, `n == 0` gives 0); `M+0x4C` = the same, publish via vtable `+0x54` on change |
| Publish | `C1DCC0` (M vtable `19AF23C` slot 21) | bridge `M+0xC` (`TWargameTacticalBattleTeamDescriptionIATo3D`, vtable `1A136A0`): `+0x98/+0xA0/+0xA8` <- `M+0x40/+0x44/+0x4C` |
| Bridge | `1352360` (slot 6), `1353050` (slot 10) | pending `+0xA8` -> current `+0xA4` (dirty bit 30) -> UI buffer `[bridge+0x18]` `+0x5C` |

The money is paid per zone on the zone's own timer (`BC9667` -> `B77DD0(currency, amount, split=1, stat=1)`
on the holder), and `B77DD0` splits it across the team when the holder's `+0x76` flag is set
(which setting drives that flag is not traced):
`BB1B60` lists the holder's allies (`B7ABA0`, `+0x5C` alliance test) whose `+0x13C` state is `0xA`
(`B7ABE0`), and the holder is appended (`9295C0`). Each of the `k` players gets `amount / k` (`B43E40`). The remainder
goes to `B43F40(rem, k)` on each player's account, which adds it to `+0x50` and pays one extra point each time
that reaches `k`. So over time every player is paid exactly `amount / k`, fractions carried.
With the flag clear, or no player behind the holder, the whole amount goes to the holder.
The shown figure (`total / A64D30(team)`) is therefore the real per-player income while the counts agree;
wgmod only removes its truncation. The divisors differ: `A64D30` versus allies in state `0xA`, which may
leave out departed players (untested).
The mode-3 value (`M+0x44`, `C17EA5`) is a per-player integer (`A64B50(..)+0x38`) and is not split.
`C18E80` (Conquest rules) splits *victory score* between players with float shares and a rotating
remainder; that is not money.

wgmod redirects `BC5E8C` to record `(M+0x48 before the call, n, M+0x4C after)` with the bridge's three
buffer pointers (seqlocked slot per bridge, as in the panel suppression capture), and `11DFEC5`
(the ProdMenu income-module lookup) to remember the UI module. The `11DFFD4` formatter then shows
`value + round10(total % n / n)` when the record names that module, `total / n` equals the recorded
share and the module's `+0x5C`. Otherwise (no record, stale copy, n out of range) it shows `.0`.
The button text is rebuilt only when the `[0x2026170]+0xC0` module's revision changes (`11DFDCB`).
A fraction-only change (same truncated share, so nothing republished) therefore appears at the next
such refresh. Untested in game: how often that revision moves.
