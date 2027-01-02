# Unified battlefield event notifications: inventory and replacement map

Scope: the unified event widget, click-to-location, configurable notification
sounds and transient minimap alerts. The inventory below originated as research;
`tools/wgmod/src/modules/events/events.h` now implements the baseline queue and replacement
outputs. Native Windows playtesting remains pending. Findings here are static
analysis of build 131544 and its shipped NDF resources unless stated otherwise.

## Implemented baseline (2026-11-14)

The first implementation uses a 20-row copied-data queue, a configurable burst
merge window, per-category opt-in alarm cues and the rail's hidden/roster/log
cycle. Rows with saved coordinates navigate through the native modern-warfare
camera descriptor. See `tools/wgmod/README.md` and `wgmod.ini` for behavior and
host regression coverage. No extension categories or new minimap-pulse output
are implemented yet.

Additional tracing for this implementation resolved several earlier gaps:

- Anti-spam policy: own-unit physical and suppression damage are both sampled before/after
  `0xC95040`, with separate rolling positive-delta totals (defaults 2 / 200 in 6000 ms).
  The old physical-damage callback is silenced so it cannot bypass admission. Lethal batches
  clear pending totals and produce no damage/suppression row. Consumed totals cannot retrigger
  without new hits. The 1024-unit/64-timestamp cache drops oldest contributions on overflow.
- On-screen filtering: the UI copies `camera+0x10` (world-to-clip 4x4 matrix). The chain is
  HUD `0xBB7F70` -> `+0x44` Space history -> `+0xC` descriptor (`0x19873E8`) -> `+0x2C`
  controller -> `+0x70` camera, as traced in `0x9AABD0` (`esi` is reloaded with the controller
  at `0x9AAC2D`; its scene at `+0x60` is a sibling, not a link of the chain; `0x9AA8C0` reads both).
  Camera vtables `0x19444EC` / `0x195A6F0` share the layout. `0x5A4030` multiplies view and
  projection into `+0x10` and constructs the frustum from it through `0x5378C0` / `0x535530`.
  Clip coordinates use row-vector multiplication, positive W, X/Y/Z in [-W,W]. The
  native frustum bounds at `0x2001990` are initialized by `0x47DBD0` from `0x193D820`
  (-1,-1,-1,1) and `0x193D4E0` (1,1,1,1).
  Damage, suppression and destruction producers only access a locked copied matrix;
  missing/stale snapshots or unit positions skip the event (and hits clear their totals).
  Other categories bypass the filter. Native validation is pending.
- Latest ownership state: queue rows carry copied unit/zone IDs, encoded as ID+1 (0 = absent).
  The default `merge_ms=15000` also replaces opposing states for that ID and category, resetting
  the displayed repetition count. The capture producer `0xC3E6D0` preserves its transferred unit
  at `[ebp+0x10]` (write at `0xC3E71F`). Its two notification calls `0xC3EBBE` / `0xC3EBEF`
  now use a small bridge that passes that unit to the collector and preserves native ret12 cleanup.
  This identifies moving supply units without conflating same-name vehicles. The fallback popup
  path skips ownership categories because their complete producers supply identities and positions.
- `0xC95040` is the actual damage-batch entry (not `0xC95030`, the preceding
  routine's epilogue). A wrapper compares actual physical/suppression damage before/after,
  excluding lethal outcomes; death uses callback `0xA951A0`.
  Own-unit scope is checked explicitly. The old death callback's
  unidentified module exclusion is not inherited.
- `TCommandementZone` vtable `0x19ABE54` stores representative XY at `+0x1C/+0x20`.
  Constructor `0xBBD9D0` receives those floats. At `0xBC4B90..0xBC4BE2` they come
  from geometry lookup `0x958970` (which delegates to `0xDD1760`). Objective and
  corridor rows can therefore save a map target; Z is zero and the camera
  operation computes terrain-relative altitude. The ownership callback
  `0xBFEDE0` is wrapped; the collector mirrors its owner/team/mode predicates. Both applicable
  corridor facts are recorded on a loss, including the case where stock code's
  `else if` would only display the air-corridor loss.
- The flare-placement entry is `0xAA6650`, `thiscall(item, notify)`. Existing
  `item+0x24` denotes an already-created marker; notify=false initialization does
  not create log events. The copied argument at `item+0x20` is the same native
  string passed to the named beacon popup helper.
- `TDescriptorPositionEventsModernWarfare` vtable `0x19873E8`, method `+0x28`
  (`0x9AABD0`), takes an optional-float result followed by a vec3 pointer. It
  performs the camera operation used by Space, without requiring an old history
  entry. Row revisions prevent a stale press from navigating after aggregation.
- Notification cues use the existing sound-manager descriptor's audio resource:
  `0x6C15B0(asset, 0)` obtains an instance; `0x6D3390(instance, -1, 1, -1)` plays it.
  This is the `0xAD65A0` playback sequence after its latency check. Calling it on
  the UI thread bypasses both old gates without modifying shared descriptors.
- Text popups are native again (since 2026-12-25). The hooks on `0xBFC930`, `0xA951A0` and `0xBFEDE0`
  collect their event and then run the original, and the capture bridge calls `0xA93410` after
  collecting. Every HUD sound these reach goes through `0xA953F0`, which stays silenced.
- Player departures (2026-12-25). `TWorld.PlayerSurrender(camp, is_by_disconnect)` in the script
  `eugen/game/world` raises the banner in a started match through
  `Hud().GetHudLDHintManager().LDLocalizedHintSet(token, duration, camp.GetPlayerName(), True)`:
  `LEFT_GAME` ("%1 left the game") for a disconnect, or for a quit after surrendering, and
  `SURRENDER` ("%1 surrenders!") otherwise. A defeated player who never surrendered gets no banner.
  The native method is `0xAD4C30`, `thiscall(const token *, float duration, const wstring_ref *, bool)`,
  ret 0x10; it enqueues message type `0xC` (`0x97DED0`) beside the popups' type 5 (`0x9786E0`). The
  binding calls it at `0xA262A1`; a native caller at `0xBB40E6` uses an unrelated token, and level
  scripts use it for other hints, so the hook filters on the two tokens. A token is the string packed six
  bits a character (`0x502770`). The hook collects, then runs the original.
- The red visuals are left stock (since 2026-12-25). Earlier builds skipped the minimap
  health/suppression warnings (jump `0x120BA40 -> 0x120BC5A`), the removal trail (jump
  `0x120850B -> 0x120864D`) and the own-death effect call `0xC9C03A -> 0xA94B30`, which
  launches a `TLaunchFXFireAndForgetAtPosition` through `0xBB2630` and then queues the Space
  location through `0xBAE530` (still silenced).
- Beacon markers keep the stock pulse; events does not patch minimap Draw. Earlier
  builds replaced the scale at `0x120F3A6` (first with a constant 1, which drew beacons
  4-7x their stock size); that patch is gone. For reference, native scale is
  `min + (max-min)*(1-t)` (or `min + (1-min)*(1-t)` when entry `+0x2C` is set), with
  min/max = `FlareMinScale`/`FlareMaxScale` from scenario `mapia.ndfbin` (stock 0.15/0.25,
  `FlareScaleDuration` 0.5), copied from `*0x204E280 +0x40/+0x44` by `0x120B430`.
  The tick at `0x120BD4A` ping-pongs `t` forever (`0x7CB890` forward, `0x7CD010` reverse,
  mode 0 one-shot animation from `0x7C50A0`), so stock pulses 0.25 -> 0.15 -> 0.25 each second;
  its time average is the midpoint.

The original inventory below retains its research status/uncertainty descriptions
where useful; the resolutions above supersede its pending baseline integration
and zone/camera items. Native payload/calling-convention correctness still needs
in-game validation, beyond the static fingerprints and 32-bit mocked tests.

Executable SHA-256:
`5eaa6d6168c9570ff9789bffb3b2cc16fd908be61263b12fcc1e8b2f09efc75d`.
Addresses below are preferred executable virtual addresses.

## 1. Inventory of events covered by the existing four systems

The stock battlefield alert resource has exactly 17 message types. Together with
nonfatal physical damage and suppression, these give 19 baseline categories.
This is a complete inventory of that popup resource plus the traced damage
warning inputs, not a claim that every possible game event has been decoded.
The extension inventory below covers further useful signal families.

All baseline categories can produce widget rows and notification sounds. All
except the two time announcements can sensibly have a location and minimap
marker. The stock popup callback does not always carry that location: adding
location to objective/corridor rows requires resolving the zone geometry.
Use the event position saved at occurrence, including after a unit dies.

Legend for existing outputs: P = the native battlefield text popup; A = HUD
alert sound; V = separate event-specific HQ/acknowledgement request; S = native
Space position queue; M = a traced transient minimap effect. A dash means no
corresponding output found in the traced producer, not absence of every possible
effect elsewhere. `?` means its exact association needs more tracing.

| Proposed event key | Event admission trigger | Existing outputs to replace | Location / source status |
|---|---|---|---|
| `unit_damaged` | Positive effective physical damage, unit survives. Default scope: own units. | A; M shares health/suppression detector | Unit position. Physical-damage notification callback confirmed; collect before sound throttling. |
| `unit_suppressed` | Suppression increases, including without physical damage. | M shares health/suppression detector | Unit position. UI detector confirmed; independent raw suppression producer integration still needed. |
| `unit_destroyed` | Confirmed combat death, rather than disappearance from view or transfer. | P, A, V, S; minimap removal/death-effect association ? | Death position. Popup callback and separate combat-death location producer confirmed; merge by unit/death, not by callback. |
| `beacon_placed` | A player places a flare/beacon that is published to the viewer. Native text popup is the named other-player case. | P and S for native named beacon case; A via `fumigene`; M flare animation | Beacon position. Popup/Space and broader flare/audio paths confirmed; preserve subtype, author and optional text. |
| `time_half_elapsed` | Native half-time callback fires. | P, V | No map target. Callback confirmed; threshold scheduling upstream not retraced. |
| `time_quarter_remaining` | Native quarter-time-remaining callback fires. | P, V | No map target. Same scheduling qualification. |
| `objective_secured` | Zone new owner equals the local player's team number. | P, A | Zone identity/name confirmed; obtain zone representative position. |
| `objective_lost` | Zone becomes unowned and previous owner was the local player's team. | P, A, unless corridor-loss sound takes that branch | Zone position lookup needed. This is a neutralization transition, distinct from enemy securing it. |
| `objective_secured_by_enemy` | Zone new owner passes the native hostile-team relation test. | P, A | Zone position lookup needed. Do not invent an extra loss for every hostile capture. |
| `fob_captured` | Capture/ownership-transfer path identifies a FOB; local player is new owner. | P, S; M ? | Transfer position confirmed. |
| `fob_lost` | Same transfer; local player is previous owner. | P, A, S; M ? | Transfer position confirmed. |
| `supply_vehicle_captured` | Capture path selects the supply-vehicle message; local player is new owner. | P, S; M ? | Transfer position confirmed. Stock wording says supply truck. |
| `supply_vehicle_lost` | Same transfer; local player is previous owner. | P, A, S; M ? | Transfer position confirmed. |
| `supply_boat_captured` | Capture path identifies naval supply; local player is new owner. | P, S; M ? | Transfer position confirmed. |
| `supply_boat_lost` | Same transfer; local player is previous owner. | P, A, S; M ? | Transfer position confirmed. |
| `air_corridor_secured` | Objective secured transition with air reinforcement link flag, in native applicable game mode. | P; sound comes from parent objective event | Zone position lookup needed. Child fact of objective ownership change. |
| `air_corridor_lost` | Objective lost transition with air link flag. | P, A | Zone position lookup needed. Child fact of objective ownership change. |
| `naval_corridor_secured` | Objective secured transition with naval reinforcement link flag, in native applicable game mode. | P; sound comes from parent objective event | Zone position lookup needed. Child fact of objective ownership change. |
| `naval_corridor_lost` | Objective lost transition with naval link flag. | P, A | Zone position lookup needed. Child fact of objective ownership change. |

### Trigger rules worth making configurable

These are proposed queue policies, not current game settings:

| Event family | Useful admission/filter rules | Repeat/grouping rule |
|---|---|---|
| Physical damage | Own/allied scope when observable; minimum damage amount or fraction of max health; optional off-screen-only filter; unit class/command-unit filter | Aggregate a burst per unit; keep latest position and accumulated damage; a fatal hit becomes a death rather than a second damage alert. |
| Suppression | Any positive increase, minimum accumulated increase, or upward crossing of a chosen suppression percentage | Aggregate per unit; avoid separate damage and suppression sounds for the same impact; reset a threshold latch only after recovery. |
| Death | Actual death; owner scope; category/value filters if desired | Exactly once per unit lifetime, even when popup and location producers both fire. |
| Capture/loss | Actual owner transition; direction and FOB/vehicle/boat category | Once per transfer. A transfer can generate perspectives for both owners; admit only the configured viewer perspective. |
| Objectives/corridors | Owner transition, old/new owner relationship, zone/link type | One ownership-change group with separate objective/air/naval facts; configurable row grouping and one chosen sound per group. |
| Beacons | Viewer-visible creation; self/other-player scope; danger/defend/help subtype and text | Once on placement; text/position updates modify the same beacon event; removal/expiry does not create another placement. |
| Timers | Native callbacks initially; additional configured remaining-time crossings later | Once per threshold per match. Disabled/untimed matches have no invented deadline. |

Sound and minimap settings apply after an event has been admitted. A sound
cooldown must not discard its history row, and visiting a row must not erase the
historical fact. Distinguish event aggregation from sound rate limiting.
On startup/reconnect/observer change, initialize baselines without treating all
current units and states as new transitions. Clear per-match IDs/latches at match
end and handle replay seeking as a baseline reset.

## 2. Useful extensions beyond the original alert list

These are an explicit expansion inventory, not additional confirmed stock
popup types. Each family can use the same row/sound/minimap policy once a reliable
producer and viewer-visible payload are established. A known class or token
alone does not establish a working hook or all of its semantics.

| Event family / possible variants | Sensible trigger | Evidence and remaining work | Existing feedback relevant to replacement |
|---|---|---|---|
| Low/critical health; health restored | Cross configured remaining-health thresholds downward/upward | Health fields and damage application known; derive with latches. No new stock event required. | Existing damage alarm/minimap detector overlaps; health bars remain state displays. |
| Morale worsened/recovered: worried, shaken, panicked | Actual morale-state transition or configurable suppression threshold | `0xC95E00` state recomputation is already hooked by the redesigned panel for copied suppression values. Whole-viewer event collection still needed. | Label morale word/colour; no corresponding one of the 17 popups. |
| Stunned, routed, recovered | Enter/leave the actual stun/rout state | Native label strings exist; `StatusChanged_Id` token exists but its payload/relationship to these states is not decoded. | Over-unit status labels and possibly specific voices; trace before deciding which to suppress. |
| Critical effect applied, expired, repaired | An actual effect instance starts or ends; retain localized effect token | `TCriticalEffectModuleInstance` and effect descriptors found. Effect lifecycle ABI needs tracing. | Floating/over-unit effect text is another feedback path, separate from the 17 popups. |
| Fuel low, empty, replenished | Downward threshold/zero crossing; upward reset after refuel | `FuelChanged_Id` token and fuel module known; payload and producer integration pending. | Fuel indicator, aircraft bingo/evac states, possible voice requests. |
| Ammo low, empty, replenished | Per relevant weapon/stock threshold; distinguish a weapon empty from all usable weapons empty | Weapon/UI stock exists; exact stock transition producer not mapped here. | Weapon/ammo indicators, aircraft Winchester/evac states, possible voice requests. |
| Supply stock low, empty, replenished | Supplier inventory crosses threshold; transfer beginning/end only if useful | Supply tokens include supplier, target, type, stock index and value. Inventory semantics/ABI pending. | Supply indicators and supplying status. A supply transfer is not itself proof of stock exhaustion. |
| Reinforcement produced/spawned/arrived | Production completion; actual world insertion; arrival at configured destination are separate events | Production-finished unit/transport IDs and modular-unit-added-to-world tokens exist. Link lifecycle and filter initial deployment. | Unit appearance animation and production UI; appearance alone does not prove a new reinforcement. |
| Aircraft launched, evacuating, returned, ready | Explicit airport/flight-state transitions; retain manual, bingo, Winchester, damage reasons when available | Airport refit data already traced in `wgmod.c`; launch/evac reason and completion event integration remain. | Airport UI, EVAC/BINGO/WINCHESTER labels and voice paths. An off-map ready aircraft has no current battlefield location. |
| Enemy spotted, identified, contact lost/reacquired | Viewing-team visibility changes: hidden, unidentified, identified | Viewer visibility states documented in `src/modules/los/los_selection.h`. Need whole-viewer change collection and contact identity policy. | Minimap appearance/removal animations and normal icons; never infer death from contact loss. |
| Confirmed hostile destruction / own kill | A viewer-confirmed death and, separately, reliable killer attribution | Death exists globally, but viewer knowledge and attribution must be established. Baseline own-loss callback does not supply a general kill feed. | Visible death/score feedback; event-specific overlap not fully mapped. |
| Veterancy gained | Experience level increases | `ExpLvlChanged_Id`, experience-target/gain tokens exist; resolve source/payload and tier transition. | Unit veterancy badge, possible floating feedback. |
| Loaded, unloaded, passenger/transporter lost | Completed transport state transition, not the issued load order | Unit/company loading tokens exist. Completion versus request and passenger death linkage need decoding. | Unit icons/labels and transport acknowledgements. |
| Movement/order completed or failed | Actual completion/failure transition | `MouvementFinished` token exists. It does not establish a universal order-completed or order-failed signal. | Order acknowledgements and tactical feedback. Usually opt-in due to volume. |
| Economy/score milestones | Cross a configured useful threshold, not every tick/payment | Owner/currency-type/value tokens exist; score and income meanings need tracing. | Currency/score UI. No map target unless tied to a known objective. |
| Team surrendered/eliminated; match started/ended | Explicit team/match lifecycle transition | `SurrenderedTeam` token found; elimination/outcome callbacks not mapped here. | Match/result UI and announcements. Result screens still serve a distinct interaction. |
| Player disconnected/reconnected; chat/system messages | Actual network/chat notification | Departures implemented (see "Player departures" above). Reconnects and chat: no producer mapped here. | Chat/connectivity UI. Optional history integration, normally no location. |

The shipped critical-effect classes provide the following effect families:
reduced speed; fuel loss; limited vision; reduced identification; firing in
motion disabled; firing disabled; reduced rotation; ammunition removal; added
damage; reduced accuracy; reduced helicopter manoeuvrability; disruption;
instant death; increased fuel consumption; forced aircraft evacuation. These
are implementation classes, not a one-to-one list of player-facing labels.
For example, different speed-reduction effects can have different localized
names and durations. Key critical events by effect identity/token, not by the
English display text. Instant death and forced evacuation should share a
causal group with their death/evac events rather than generating duplicate cues.

## 3. Stock outputs to disable or redirect

Disabling an event producer would also remove information needed by the new
queue. Capture a copied event first, then suppress only the replaced output.
Keep normal unit icons, fog/visibility updates, zone ownership state, weapon
effects, and routine selection/order acknowledgements working.

| Stock output | Replacement / suppression boundary | Coverage and qualification |
|---|---|---|
| All 17 battlefield text popups | Intercept `TWargameEventInfoManager` vtable slot `+0x58`, `0xBFC930`, before its repeat lock, or intercept their upstream producers; omit the native enqueue at `0x9786E0` | Covers all MessageList entries. Returning before resource processing also skips the three capture-loss resource sounds, so preserve those facts in the new event policy. Resolve parameters before native temporary objects expire. |
| Damaged/destroyed HUD alarm | Route the corresponding requests at `0xA953F0` through the queue's policy | Damage callback `0xA95120`; destruction callback `0xA951A0`. Different sound descriptors each impose 60 s latency despite sharing `Alerte.wav`. |
| Capture-loss alarm | Suppress popup-resource `HUDSound` execution at `0xBFC9C4`, or by replacing the whole popup output branch | FOB, supply vehicle, and supply boat loss share `acknow_supply_captured_by_enemy`. |
| Objective/corridor HUD sounds | Route the five relevant named keys before legacy priority/cooldown decisions | Calls in `0xBFEDE0`; see complete sound table below. Securing corridors uses the parent objective sound. Losing a corridor chooses a corridor-specific branch. |
| Beacon/flare sound | Route the direct `fumigene` request at `0xAA68A0` via `0xBB3EE0` | Bypasses `0xA953F0`. It occurs before the named-other-player popup condition, so it is broader than the single beacon popup type. This is signal-flare feedback, not a proven weapon-smoke event. |
| Space's independent history | Replace/unbind callback `TInstancePositionEvents::Trigg`, `0x99E5B0`; if retaining Space, make it visit the same new queue as row clicks | Its producer gateway is `0xBAE530` -> `0x991AF0`. Three direct callers: capture, beacon, own combat death. Stop populating the old history when it is no longer used. Reuse camera-moving mechanics, not old history admission. |
| Minimap health/suppression warning | Suppress transient-warning generation in `0x120B740` while retaining snapshot/state tracking | Shared detector can set damage animation flags and append a large alarm item. Gate both forms; do not skip the entire update. The native cooldown is per tracked unit, nominally 10 s in gameplay constants. |
| Minimap appearance/removal/death effects | Gate only the transient effect branches once their cause is decoded | `0x12082C0` uses appearance duration; `0x12084A0` uses removal/death lag and duration. These callbacks also maintain icons: suppressing the callbacks wholesale would break the minimap. Distinguish death, loss of visibility, transport and removal. |
| Minimap beacons/flares | Route the transient pulse/scale component; keep the underlying player marker and its lifecycle | `0x120B430` handles create/update/remove flare snapshots. Decide whether `minimap=0` means no attention pulse or also hiding the player marker; the proposed default is pulse-only. |
| Minimap capture/FOB/supply special effects | Identify the producer/draw association before suppressing | Textures exist but texture names are not proof of trigger conditions. No confirmed per-capture pulse hook yet. |
| Event-specific HQ voice announcements | Optional per-event suppression at the specific request sites, if sound settings should include these | Death and both time announcements call `0xA954B0` separately from HUD audio. Do not disable the generic acknowledgement manager: it also serves normal unit responses. Other extension events need their own overlap audit. |

The design should explicitly distinguish an event cue from ordinary unit speech.
For the initial scope, `sound` controls notification cues; routine unit voices
remain. If it must guarantee silence for a particular event, add control of its
specific HQ announcement as well. Simply muting at the final audio player can
leave the earlier legacy priority gate active and interfere with other sounds.
Suppress legacy requests before those priority side effects and issue new cues
under the new scheduler.

### Complete native HUD sound map

`gfx/everything.ndfbin` #18436 `TSoundManager`, `SoundDescriptors[9]`:

| Key (spelling as shipped) | Event | Sound file | Configured latency |
|---|---|---|---|
| `akcnow_destroyed_unit` | Own unit destruction | `Alerte.wav` | 60 s |
| `akcnow_damaged_unit` | Own surviving physical damage | `Alerte.wav` | 60 s |
| `akcnow_zone_secured_by_player` | Objective secured | `Objectif_Securise.wav` | 5 s |
| `akcnow_zone_lost` | Objective lost, ordinary branch | `Objectif_NonSecurise.wav` | 5 s |
| `akcnow_zone_secured_by_enemy` | Hostile objective secured | `Objectif_NonSecurise.wav` | 5 s |
| `acknow_supply_captured_by_enemy` | Any of the three supply/FOB loss popups | `Alerte.wav` | Omitted; constructor defaults to 0 |
| `fumigene` | Beacon/flare notification | `Fumigene.wav` | Omitted; defaults to 0 |
| `acknow_aerialcorridor_lost` | Air corridor lost | `placeholder_perte_aeroport.wav` | Omitted; defaults to 0 |
| `acknow_maritimecorridor_lost` | Naval corridor lost | `placeholder_perte_aeroport.wav` | Omitted; defaults to 0 |

Sound path: `0xA953F0` (event-manager priority/duration gate) -> `0xBB3EE0`
-> `0xAD65A0` (descriptor latency and actual sound request). The flare path
enters at `0xBB3EE0` directly. Existing descriptor latency must be bypassed or
replaced when the queue owns the new configured sound cooldowns.

## 4. Exact native popup IDs and resources

`ui/components.ndfbin` #2183 `TUIWargame2InGameAlertMessagesResource`.
Resource IDs and order below are from the build 131544 package.

| Index | Resource | Native key suffix (prefix `AlertMsg_`) | Proposed event |
|---|---|---|---|
| 0 | #2184 | `Rens_AllyLaunchBeacon` | `beacon_placed` |
| 1 | #2185 | `Par_ResteMoitieBataille` | `time_half_elapsed` |
| 2 | #2186 | `Par_ResteQuartBataille` | `time_quarter_remaining` |
| 3 | #2187 | `Per_UniteDetruite` | `unit_destroyed` |
| 4 | #2188 | `Zone_SecuredByPlayer` | `objective_secured` |
| 5 | #2189 | `Zone_Lost` | `objective_lost` |
| 6 | #2190 | `Zone_SecuredByEnemy` | `objective_secured_by_enemy` |
| 7 | #2191 | `Att_FOBPrise` | `fob_captured` |
| 8 | #2192 | `Per_FOBPerdue` | `fob_lost` |
| 9 | #2193 | `Att_SupplyPrise` | `supply_vehicle_captured` |
| 10 | #2194 | `Per_SupplyPerdu` | `supply_vehicle_lost` |
| 11 | #2195 | `Aeri_AerialCorridorSecured` | `air_corridor_secured` |
| 12 | #2196 | `Aeri_AerialCorridorLost` | `air_corridor_lost` |
| 13 | #2197 | `Mari_MaritimeCorridorSecured` | `naval_corridor_secured` |
| 14 | #2198 | `Mari_MaritimeCorridorLost` | `naval_corridor_lost` |
| 15 | #2199 | `Unit_SupplyBoatTaken` | `supply_boat_captured` |
| 16 | #2200 | `Unit_SupplyBoatLost` | `supply_boat_lost` |

Only the first three resources explicitly set `LockDuration=10`; the others
default to zero (`0x11B8210` constructor). Popup repeat locks are independent of
sound latency and Space history. The three loss resources #2192/#2194/#2200
carry `HUDSound=acknow_supply_captured_by_enemy`.

## 5. Producer and state evidence

| Address / resource | Observed role |
|---|---|
| `0xBFCDE0` | Registers damage callback `0xA95120` with target-unit, target-team, physical damage type 2, killed=false filters; also registers ownership callback `0xBFEDE0`. |
| `0xA938F0` | Base event registration: target-unit, target-team and killed=true -> `0xA951A0`. |
| `0xA951A0` | Own-player check, resolve unit, category/module exclusion, format unit-death popup, request acknowledgement, request destroyed HUD sound. Excluded module key is obtained through `0xB16650`; its semantic identity has not been established here. Raw death collection should not silently inherit that exclusion. |
| `0xC95030` / `0xC953xx` | Damage processing / typed event publication. Inspect effective damage and killed flag before accepting or aggregating a new unit event. |
| `0xC9F910` | Physical damage at damage module `+0x19C`, max `+0x194`; suppression at `+0x190`. |
| `0xC9BF20` -> call at `0xC9C03A` -> `0xA94B30` | Separate own combat-death location/visual path; `0xA94B84` queues the Space location. Not another death fact. |
| `0xC3EAxx` / `0xC3EBxx` | Select FOB / supply boat / supply vehicle capture keys, obtain unit position and old/new owners. Calls `0xA93410` at `0xC3EBBE` and `0xC3EBEF` for the two owner perspectives. |
| `0xA93410` | Local-player capture helper; pushes Space position before popup repeat filtering. |
| `0xBFEDE0` | Reads zone-owner-change tokens: zone ID, new team and previous owner; resolves zone name. Emits base objective message and additional applicable corridor messages; independent HUD sound requests. |
| `0xAA6660` vicinity | Flare publication; `0xAA6816` publishes minimap-visible flare data, `0xAA68A0` requests `fumigene` sound when notify flag permits, `0xAA68CE` calls the named-other-player beacon helper. Exact entry prologue starts just before this disassembly boundary. |
| `0xA94A00` | Named beacon popup, then Space position at `0xA94A95`. Caller excludes self and requires nonempty text. |
| `0xA94C10`, `0xA94EB0` | Half-time and quarter-time announcements; each requests HQ acknowledgement and popup. |
| `0x120B740`, especially `0x120B998..0x120B9CE` | Minimap compares previous/current label health damage and suppression, with previous max-health baseline >0. Initial observation is not automatically a damage event. |
| `0x120BA40..0x120BC54` | Per-unit warning time map, short animation bits and independent large alarm vector (`component+0x124`). Preserve baseline copies even when disabling native effects. |
| `DelayBeforeNewMinimapWarning`, global `0x1DA3F4C` | Minimap repeat interval copied from gameplay constants; stock value 10 s. |
| UI label module `+0x1C..+0x30`, aggregation `0xBFE080` | Published health/suppression data used by minimap; aggregated labels are not necessarily individual raw-hit streams. |
| components #2181 | Native position history: expiry 30 s, max 10, erase after successful visit, play visit FX enabled. New widget history need not inherit these limits. |
| `0x99E5B0`, `0x99E8C0`, `0x991AF0` | Native visit-latest, prune, and append-position operations. |
| components #2227 | Minimap textures include alert, command, death, FOB, supply, unit, alarm and flare. Texture availability alone does not establish event producers. |

## 6. Implementation consequences and unresolved work

1. Prefer real gameplay/visible-state producers over final popup/sound output:
   record before stock throttles and before temporary unit/name objects die.
   The popup dispatcher is a useful complete fallback for the 17 stock types,
   but alone misses damage, suppression, broader flare cases and locations.
2. Copy timestamp, event kind, stable unit/zone/flare identity, viewer relation,
   display name/token, position-valid flag and position, and relevant before/after
   values. Never carry live simulation pointers into the render thread. Unit IDs
   need a per-match lifetime discriminator if reusable.
3. For camera actions use saved valid coordinates. Off-map airport, timers,
   economy and team/match rows can have useful UI actions without map markers.
   A deleted unit is still a valid historical location.
4. Complete zone-to-map-position resolution, minimap marker insertion/drawing,
   click input ownership and camera-call ABI before claiming widget integration.
5. Finish minimap cause tracing for capture markers, death versus contact loss,
   appearance, and flare pulse versus persistent marker. Native `minimap=0`
   semantics cannot be implemented safely by globally hiding an alarm texture.
6. Define whether per-event sound settings include HQ speech. Current event
   cues and event-specific voice requests have separate paths.
7. Validate lifecycle, grouping and channel routing with host-side tests, then
   validate ABI, visibility, minimap effects, audio suppression, camera input,
   replay/observer behaviour and shutdown in the native game. No tests are
   needed merely for this research-only file.

## Match start, match end and the draw margin (2026-12-25)

- Game phase: 1 deployment, 2 battle (`TDeploiementGamePhaseDescriptor` / `TWargameGamePhaseDescriptor`
  `GamePhaseType`). The HUD's `TUIWargame2CheckerModuleGamePhase` (vtable `0x19FF30C`, update `0x11BC990`,
  UI thread) keeps the current phase at `+0x14` and drives the Launch Battle button. wgmod reports the
  1 -> 2 step there. The world's `OnGamePhaseChanged` is `0xBB3B50` (not hooked).
- Match end: `TWorld.apply_fin_de_partie`, `0xBAE920` (`thiscall`, no arguments), called by the script binding at
  `0xA5ADED` on every client. The script then hides the interface (`SetElementsVisibilityIFP(False)`).
- Result rule: `0xC15750` returns `TModernWarfareVictoryType` (0 total defeat .. 4 draw .. 8 total victory).
  `0xC17840` gives `winner / loser - 1` with each score at least 1; below the float at `0x2026358` it is a draw,
  below `0x2026354` minor, below `0x2026350` major, else total. `0xB91E40` fills them from
  `PalierVictoireMineure` 0.1, `PalierVictoireMajeure` 0.5, `PalierVictoireTotale` 1.0 (`gdconstanteoriginal`).
  Surrender end conditions (2, 3, 7) turn a draw into a minor result. End condition 5 (`rules+4`, strategic
  campaign) compares the winner's score with the target instead.
- `ModernWarfareEndGameVictoryCondition`: 1 destruction, 2 siege, 3 economy, 4 conquest, 5 strategic.
- `VictoryTypeDestructionLevelsTable` (limit 6000: 9000, 12000, 18000, 24000) plays no part in this rule; its use is
  not traced.
- Rechecked 2027-01-01: the margin is relative to the loser's score, never to the score limit, and destruction has no
  rule of its own. Time-out (`0xC17200`, slot 27 of the rules classes for destruction, conquest and economy) hands over
  the strictly higher score (`0xC17290`, none on a tie) with reason 0; `0xC15500` ends the match with reason 1 once an
  alliance's score (`+0x2C`) reaches its limit (`+0x34`). Both go to the script's `World.FinDePartie(condition, alliance)`
  (`eugen/game/world.xyz`), which passes them on unchanged to `ShowEndGameScreen`, graded by `0xC15750`.
- Score panel `0x11E2020`: score and limit come from the player records (`+0x34`, `+0x38`). With `panel+0xF4` set (game
  types 8 and 9 only, `0x1334C80`) it shows the limit minus the score instead.

## Reproduce the data inventory

From the repository root, use `tools/re/pe.py` for PE strings/xrefs/RTTI and
`objdump -d -Mintel` for the indicated executable ranges. Dump NDF sources with:

```sh
tools/wgtool/wgtool ndf-dump 'Wargame Red Dragon/Data/WarGame/PC/131544/NDF_Win.dat::pc/ndf/patchable/ui/components.ndfbin' /tmp/deum-components.txt
tools/wgtool/wgtool ndf-dump 'Wargame Red Dragon/Data/WarGame/PC/131544/NDF_Win.dat::pc/ndf/patchable/gfx/everything.ndfbin' /tmp/deum-gfx.txt
```

Run these serially because the package reader opens the package exclusively.
English popup text is in `48574/ZZ_Win.dat`, inner path
`pc/localisation/us/localisation/interface_ingame.dic`; the NDF resource tokens
identify those strings. NDF `TransTableReference` display names in wgtool have a
known indexing limitation; do not use their printed names as runtime evidence.
