# Right HUD rail — WarGame3.exe build 131544

Static analysis and host rendering/input tests; native Windows playtesting pending.
The HTML reference is `Icon rail HUD-html.zip`, `Main.dc.html`, with preview controls omitted.
The rail opens its roster leftward because its 44px strip is anchored to the right screen edge.

## Draw and lifetime

The in-game main container vtable `1A024D8` has deleting destructor `11EBA30`, draw
`11FA310` (thiscall, ret4), input `10D4F00` (thiscall, ret8). The replacement wraps
draw and destructor. Native children get first refusal on input (modal windows and
the message editor), then the rail consumes its area before the outer battlefield layer.
Each frame discovers the visible score, flare, speed, minimap (`1A02AF8`) and order
(`19FFEEC`) widgets through the bounded intrusive child tree. No UI object crosses
into the IA/LoS thread. Root teardown clears pointers, pressed/hovered state, roster
state and the atomic LoS control word.

Native draw routines still perform their own updates/layout. Their DrawChildren
calls to `10C4B90` are conditionally suppressed only during a valid main-container
replacement draw:

| Widget vtable | Native draw | Replaced DrawChildren call |
| --- | --- | --- |
| Score/time `1A00D70` | `11E4820` | `11E48F1` |
| Flare buttons `1A00514` | `11E3860` | `11E38F4` |
| Speed dropdown `1A02BC0` | `120FD20` | `120FD4B` |

The score's visual container is at `score+C0`, vtable `1A00DCC`; its style guide at
`visual+B0` supplies the existing drawer chain and HUD scale. Draw after native
children so data is current, using `panel.h`, `panel_layout.h`'s palette/text helpers
and `panel_gdifont.h`. Geometry fits between minimap bottom and order top (6 HUD px
padding), with native score top / screen bottom minus 190 HUD px as fallbacks.
Inadequate space or unavailable data leaves native drawing/input in place. The queue
holds 32768 quads and is flushed mid-draw when it fills (`PB_SPILL`, `panel.h`): text is
one quad per run of equal coverage, so no fixed capacity holds. A full event log of long
lines is about 39,000 quads at 1.25x and over 90,000 at 2.5x, and before the flush the
rows drawn last were silently lost. Shared allocations still use 1024-quad chunks.

## Native score model (UI thread)

`11E4820` calls `11E2020`, refreshing the native score model even when its children
are not drawn. Read the already populated fields, without interpreting simulation
game modes or guessing a score cap:

| Object | Field |
| --- | --- |
| Visual `1A00DCC` | `+DC` team pointer vector, `+E0` count (at most two) |
| Team `19FC3B0` | `+B8` title, `+C0` player list, `+D4` current score (`118BF20`) |
| Title `19FC2E0` | `+454` native integer bar; `+763` gain text enabled |
| Integer bar | `+7C` clamped numerator, `+80` denominator/target (`117E8E0`) |
| Title gain | TUIText module at `+458`, text at module `+8` (`10E7370`) |
| Player list `19FC364` | `+C4` item pointers, `+C8` count (`118ACD0`) |
| Player item `19FC294` | `+DC` name text (`118BD20`), `+EC` score (`118BE40`), `+F0` ping (`118BD50`) |

### Who has left

Surrender and disconnect are scripted: `TWorld.PlayerSurrender(camp, is_by_disconnect)` in `eugen/game/world`
(`pc\python\final\eugen.ipk` in `ZZ_Win.dat`, patch 48574; `XYZ0` header + zlib + Python 2.5 marshal). Native code
reaches it through the IA world's (`[201D31C]`) vtable slot `+28`: the surrender network action (`B2C8F0`, flag 0) and
the tactical disconnect listener (`C18E3E` -> `B333F0`, flag 1). In a started match it shows the notification
`Hud().GetHudLDHintManager().LDLocalizedHintSet(token, GetEliminationWarningsDuration(), name, True)` with the token
`SURRENDER` (voluntary) or `LEFT_GAME` (disconnect, or already defeated), then calls `camp.ApplySurrender(flag)`
(`B785D0`): if `TTeam+13C` is `0xA` (playing, set by the ctor at `B76092`) it becomes `3 + 4*flag`, i.e. 3 surrendered
or 7 left (`B7F1D0`). `TTeam.HasSurrender` tests `== 3`. A "camp"/`TTeam` is one player; an alliance is a side.
`NET_DISC` is only the local player's own disconnect (`OnJoueurDisconnected`).

The rail links each roster row to its team:

| Step | Source |
| --- | --- |
| Row -> id | `score+D0`: count in the low 27 bits, `+D4` dense `(id, row)` pairs (`11D20F0`, filled in `11E2020`). The ping listener `11DD090` is the score's interface at `+B0` (vtable `1A00DBC`, thunk `sub ecx,B0`) |
| Id -> player record | `131B290(&id, [[score+B4]+2C])`, cdecl; null for the sentinel id (`512150`) |
| Record -> player index | `record+20`, 0..19 (`90FDC0` maps it to a network slot; `record+24` is the side) |
| Index -> team | IA world `+40` team pointers, `+44` count; `team+5C` is the team number (`B7A7A0`, `TTeam.InitWithTeamNumAndAllianceNum`), matched against the same index by the disconnect listener (`C18E1E`). Vtable `19A5C04` (`TTeam`) or `1993D9C` (`sipTTeam`, as created from Python) |

States 3 and 7 sink the row in grey. When a row cannot be linked, the fallback is the ping: `11DD090` writes -1 for a
player missing from the network performance table (16-byte entries, slot then ping), as after a disconnect, and the
rail marks a player gone once its ping has read and then stays -1 for 3 s; AI and the host never read. Each state
change is logged (`wgmod: roster: NAME, team N surrendered`), and an unlinked row once per match.

Texts resolve through `73D470`, existing `wide_text` ASCII conversion and `504300`
handle release, as in the bottom HUD. Hidden/removed rows and missing pointers are
excluded. Gains use the native formatted label (`118BAF0`), including which team
has a positive gain. Unknown score targets show `--` rather than a fabricated cap.
Native non-ASCII names have the same transliteration limitations as the bottom panel.

## Game clock

The old score/time panel had the match clock; the rail's clock block (top of the rail, `rail_layout.h`) reads it from
the match rules object instead of the native widget. Confirmed working in game (2026-11-16). The first build captured
the pointer at creation and showed nothing in a real match (no `game clock` lines in `wgmod.log`, cause not known); the
current one reads it directly and logs why it is hidden (see below).

| Object | Field |
| --- | --- |
| Rules `19AEF88` (base) / `19AEFFC` TimeDestruction / `19AF070` StrategicBattle / `19AF0E4` Conquest / `19AF158` Economy | one of the five vtables; slot 5 is the tick `C1D240` in all of them, slot 1 is `70AC20` (`mov eax,[ecx+64]`) |
| `+08` | float seconds. The base tick `AB4BC0` does `-= dt` when the timer-mode object's mode is 1 and `+= dt` when it is 2 |
| `+64` | timer-mode object (built in the ctor `C13100`, the `vtable+4` getter returns it); `+08` int = mode (1 countdown, 2 count-up) |
| `+4C` / `+50` | vector of 8-byte (minutes, seconds) pairs; `+5C` is a parallel array of fired flags |

`C1D240` (called every sim tick) turns `+08` into minutes and seconds and, once per match, fires pair `[0]` (`A94EB0`/`A94C10`:
the half-time announcement) and `[1]` (quarter) when the clock equals the pair and the seconds are zero. It only does so
when the timer mode is 1, so the clock then counts the time left and the match length is `2 * pair[0]` (cross-check:
`4 * pair[1]`, with a 4 s tolerance; inconsistent or missing pairs give no length). Elapsed = length - left. That is why a
countdown match with no usable pairs shows only the countdown and a click does nothing. A count-up match shows `+08` as
elapsed. Other modes show nothing.

The rules object is created at `AAA26A` (`call C15FC0(mode)` then `mov [esi+3C],eax`) inside the start-of-match
stream reader `AAA0E0`. That reader runs on the world itself: its only caller chain is `B5BE4A` `mov ecx,[201D318]` ->
`AB3D40` -> `AAA0E0`, and `AAA271` is the only store of a rules pointer into `world+3C` (the world ctor `AAB3F0` and the
dtors zero it). So the rail reads `[[201D318]+3C]` every frame; no hook. The pointer is trusted only while its vtable is
one of the five above. When `[[world+38]+8]+4` is 3, 4 or 5 (`C68880`) the reader builds `TWargameStrategicGameRules`
(`C0B370`, vtable `19AED00`, the campaign map) instead; it has no `+64` params object and gets no clock. The factory is
also called from `9EC965` and the tick from `9EC764` etc.: those are script-binding wrappers, not a second clock.
`+64` is `TModernWarfareTacticalGameRulesParams` (`19B7578`); its `+08` mode is read from the stream at `AB394D`.

Each time the clock's state changes (once per rules object) the log says why it is hidden (`no world`, `no rules
object`, `rules class ... vtable`, `unreadable timer-mode object`, or the raw mode and seconds when neither reading is
usable) or gives the reading once it shows. The toggle state resets with the rail's other state when the main
container changes.

## Speed availability and actions

`speed+B4` is the native in-game manager; `manager+5C` is its speed dropdown.
The manager sets the speed capability byte `+A6` at `1206F9D..1206FC4`, before
creating the dropdown. `120A3EA..120A412` combines this with the current screen mode
when attaching it. The rail requires the capability, the same manager-owned widget,
and its existing visible ancestry. It does not show speed controls just because the
shared speed-table resource exists. Recheck capability/visibility before an action.

Current speed index is `speed+C0`. The native action `1207850` is thiscall on
`speed+B0`, arguments `(sender, index, context)`, ret12; it writes the new index,
uses the manager's resource table, requests the actual game speed and dirties the
dropdown. Resource path from manager is `+14 -> +3C`, table data/count `+18/+1C`,
16-byte entries. Stock six entries are `.03, .5, .75, 1, 2, 3` (NDF resource #2233).
Availability is the base game's rule for the skirmish controls; no independent
preview/config toggle can expose them in multiplayer.

## Markers, LoS and input

Flare `+C0` masked by `07FFFFFF` is the pair count, `+C4` points to `(id,button)`
pairs, `+DC` is selected flare state (0..3 or 4=none). Read/check pair bounds and
toggle the native button through `118C960`, then call listener `11DCC70` on
`flare+B0`, arguments `(button,id)`, ret8. IDs 0/1/2 select attack/defend/help;
the custom button maps pair ID 3 to callback ID 4 (opens/closes the editor).
The native edit box at `flare+D8` (vtable `19FB090`, created at `11DC676`, submit
calls the listener with id 3) still draws/handles focus, typing and submission.
Its visible flag is never cleared. The flare's rebuild `11D8970` (run from its
layout `11E4BC0` while `flare+E4` is dirty, which `11DE2A0` sets) attaches it to a
fresh container in the button strip only while the MSG button is checked
(`11D8E02..11D8E15`), so "shown" = attached under the flare (parent chain through
`[w+8]-54`), flare state 3, and no placement running (`[flare+E0]+C`, which Enter
starts with the text, listener case 3). `11DE2A0` does not invalidate the flare;
the listener does (`10C11A0(flare,0)` at `11DCE86`), so calls from the rail do too.
State 3 survives the end of a placement (the draw `11E3860` resets only states
0..2), so the rail leaves custom mode itself when a custom placement ends.
Placement: `10C3D20` SetRect moves the editor left of MSG and invalidates its
children (`vt[13]` returns itself, `10C1120`), which DrawChildren lays out again
from the new rectangle. Moving every descendant's rectangle by hand left the text
field's clip rectangle (`+F8`) and text where native layout had put them.
Its rectangle is excluded from the roster's mouse consumption so clicks reach the editor.
The separate native hotkey listener `11DD210` remains installed. Entering LoS uses
native state setter `11DE2A0(flare,4)` to leave marker mode. That setter only changes
buttons/state and marks the layout dirty; it does **not** clear keyboard focus.

The player capture in root `wgmod.log` (2026-11-18) shows the native editor hidden
in state 4 but owning keyboard focus at +128.063s, before window deactivation.
W/D/S still reach the game after focus returns, with no modifiers or LoS session;
the editor retains focus across repeated window switches until +159.094s.
`rh_editor_unfocus` now calls native release `10C1D00(editor+B0)` when the editor
is not displayed, both after `rh_flare_none` and each replacement draw. Release
clears the node's request bit (`+C & 1`) and asks its owner (`+4`, vt+14) to drop
its focused child, through `10C3C40`; descendant links are cleared via `10C19D0`.
This preserves other UI focus, typed text and marker placement. It also clears a
pending request when the editor is not currently focused, preventing later
reacquisition. A displayed MSG editor keeps its native focus and typing. The
temporary keyboard trace and window-message hook have been removed; the new
native dependencies are fingerprinted. Startup regression executes the real release/switch routines on
synthetic nodes, including descendants, visible typing, placement and another
widget's focus. Native Windows validation of the repair remains pending.

Main input context: float mouse position `+20/+24`, blocking byte `+2C`, consumed
byte `+33`, owner at `+34` (owner 2 remains eligible, matching `10E5B40`). Left mouse
transition `+38` is 1=press, 2=release (`10E4200`: writes at `10E4475`/`10E44D4`);
right transitions are `+3C`. Only press/release over the same currently displayed
control invokes an action. Geometry/mode changes and modal blocking cancel a press.
Panel/roster mouse events are marked consumed so they cannot also select/order units.
Old native score/speed mouse handlers are bypassed during replacement; flare input
forwards only to its visible editor. No OS mouse polling or window procedure hook.

LoS activation uses `los_input_active` only after successful LoS installation.
SLT/OPT/WPN/FA call `los_control_toggle` with the existing 1/2/4/8 bits. Stealth and
optics exclude each other; weapons and armor combine. The tool exists only while Alt
(left Alt only) is held: `los_controls_sync` sets bit 16 (`LOS_CONTROL_HELD`) and
restores the saved toggles on press (MESH before the first session). Release saves
the current toggles in bits 8..11 and 13 and clears the live bits, so marker icons return
as soon as Alt is released. Rail teardown clears the live session while retaining
the saved choices.

## Validation

`tests/check-rail.py` verifies 52 native fingerprints, the replaced call targets and
vtable slots against the local executable before host render tests. Runtime checks
all fingerprints before any patch, including native data writers, marker/speed
actions, input producer, lifecycle and shared rectangle/batch helpers. Other existing
wgmod hooks do not overlap these spans.

`tests/run-rail.sh` renders collapsed/expanded, 1x/1.5x and constrained-height rails,
twenty players, long names, unknown ping, LoS combinations and hidden speed controls.
Both 16/32-bit batch indices match FillRect output pixel for pixel; zero dropped
quads, including a log that fills the queue mid-draw. Click tests cover releases without presses, held hover, releases elsewhere,
and modal cancellation. `run-panel.sh` and `run-los.sh` pass too. These tests cannot
establish native focus/modal behavior or live multiplayer/skirmish transitions;
those still require an in-game pass.

While LoS is active, `RH_MESH` replaces `RH_PLAYERS_TOGGLE` in the same rectangle.
It toggles `LOS_CONTROL_MESH` (32) independently of the four existing bits. A separate
hit identity prevents a press made in one Alt state from activating the other action
on release. The roster/log button returns on Alt release; its open state is retained.
