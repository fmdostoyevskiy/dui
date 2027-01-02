# Selected-unit panel: data sources and the sim's real ammo

RE notes for the panel redesign (`panel_model.h`, `panel_layout.h`). They began as the header of the `[panel] dump=1`
data logger, since removed; the offsets below are what that logger confirmed in game (2026-11-12 log). All
addresses are for WarGame3.exe build 131544.

```
The sim hook (0xDAF8F0, panel_sim.h) copies the values below into wgmod's own table on the sim thread
(panel_sim.h); nothing is written to game memory, and the UI thread never reads a sim object.

UI side (from the panel's own Update 0x11E0040): the selected stack is the TObjectId list at P+0xE8, count
P+0xEC (Update hides the panel when the count is 0). Each unit proxy (UnitMapFind) has UI-side modules reached
with ProxyModule(proxy, key), the key read from the table at [0x2026170]. Every module has a revision counter
at +0x8 that the panel compares to skip unchanged data. Keys the panel reads (table offset: what Update does):
  0x138  +0x18 copied to every weapon widget's unit id (W+0x100)
  0x0F0  0x131B3B0(module, ...) == 2 switches the name/command widget mode
  0x0E4  read just before the 0x0F0 one, panel+0x184 path
  0x03C  damage snapshot: +0x20 = morale state 0..3 (unchanged; exact suppression is copied separately by panel_damage.h)
  0x164  +0x18 and +0x1C summed over the stack (floats)
  0x188  +0x1C and +0x20 summed over the stack (floats)
  0x1A0  panel+0x178 path
  0x060  +0x18 / +0x1C passed to 0xC9BE20 (object at [0x2026C0C])
  0x080  read for the transport button
  0x0F4  weapons: TUnitLogicWeaponManagerModuleData (vtable 0x1A12270). +0x20 turret array, +0x24 count;
         turret 0x28 bytes: +0x0 state, +0x4 weapon index, +0x8 aim and +0xC reload progress (UI multiplies
         by 25), +0x10 hit chance (UI caps at 100), +0x14 flags (bit 7 = engaged), +0x20 weapon array, +0x24
         count; weapon 0x34 bytes: +0x0, four refcounted strings at +0x4..+0x10, +0x14 / +0x18 ammo shown
         max / current (floats), +0x1C card group (< 0: hidden), +0x20 ammo-deduplication index, +0x24 icon,
         +0x28 enabled, +0x29, +0x2C, +0x30. The weapon widget (0x11DEA30, 0x11DE1C0, 0x11DDF10) prints the
         stack's sum of +0x14 / +0x18 as "cur/max".
Sim side: the displayed ammo is fake. 0xCD7B50 and 0xCE1780 (two sim weapon classes, same code) compute it as
  W+0x48 = W+0x4C = S[+0x18] / (S[+0x10] * NbTirParSalves) * AffichageMunitionParSalve
where W is the sim weapon object (0x70 bytes, array at turret+0x20), S = [W+0x6C] its ammo stock and
A = [[W+0x14]+0xC] the TAmmunition descriptor (NbTirParSalves A+0xDC, AffichageMunitionParSalve A+0xE0 (0 is
taken as 1), TempsEntreDeuxSalves A+0xD0 float, NbrProjectilesSimultanes A+0xD8). The field meanings below came from hooking both
to collect W and logging every W/S change.

Selected unit -> sim: the sim weapon manager M (TWeaponManagerModule) has its UI bridge at M+0xC, whose
+0x1C / +0x20 / +0x18 are weapon data buffers (sim, swap, UI copy); M publishes into +0x1C in 0xDAF8F0 (called
at unit init from 0xDB1B10 and on changes). Hooking that maps bridge -> M; the panel's data is one of the
bridge's buffers (first in-game run: not +0x1C / +0x20, so expected +0x18). M+0x20 turret pointer array, M+0x24 count;
turret +0x20 weapons (0x70 each), +0x24 count; stocks are an array of 0x50-byte records at [M+0xC4].
Sim clock: 0xBB04D0 returns ticks [[0x201D318]+0xD0] * 0.2 s; S+0x20 and W+0x30 are in that time base.

Confirmed in game (2026-11-12 log; one unit firing 3-round salvos with a 30 s salvo reload, an MG with
10 shots / 100 shown per salvo, and a 1-shot weapon):
  S+0x00 reserve (not yet loaded) in ammo units      S+0x08 units left in the current salvo
  S+0x10 units per shot (421 / 150 / 10 seen)          S+0x14 shots per salvo
  S+0x18 full capacity in units                        S+0x1C units in a full salvo (S+0x10 * S+0x14)
  S+0x20 sim time the next shot is allowed (= last shot + reload after the salvo's last shot)
  S+0x28 state: 5 full / idle, 2 firing a salvo, 1 salvo empty, waiting for reload
  S+0x2C 1 normally, 2 while a weapon on the stock is engaging
  rounds left = (S+0x00 + S+0x08) / S+0x10, of S+0x18 / S+0x10; rounds left in the salvo = S+0x08 / S+0x10.
  The next salvo is moved from S+0x00 to S+0x08 when the reloaded weapon fires again.
  W+0x10 rounds left in this weapon's salvo, W+0x30 sim time of its last shot, W+0x68 0x10000 while engaging,
  W+0x48 / W+0x4C shown max / current (floats), W+0x64 / W+0x60 the same as ints. Weapons sharing a stock share S.
  UI weapon entry: +0x14 shown max, +0x18 shown current (floats), +0x2C / +0x30 the same as ints (current / max),
  +0x00 = the mounted weapon descriptor (W+0x14), the same for every unit of a type. The UI has no real counts.
```

Weapon cards are grouped by the signed UI weapon `+0x1C` (the mounted descriptor's
`SalvoStockIndex_ForInterface`). Native Update `0x11E1110..0x11E1192` collects `(turret, weapon)`
pairs by this key, skips negative keys, and `0x11E1201..0x11E125B` assigns nonempty groups in
ascending key order to the available widgets. Keys are not column positions: both Tomcat variants
use **0, 2, 3**, so the redraw must compact them to columns **0, 1, 2**. The old `+0x20 < 3`
column check silently dropped the last group (the reported AIM-9). `+0x20` is the mounted
descriptor's `SalvoStockIndex`, used as an ammo-deduplication bit index:
native `0x11DEC97..0x11DECDE` uses it to avoid counting the same stock twice inside a card.
The redraw's UI weapon reader is in `panel_weapons.h`; `tests/panel-weapons.c` exercises the
actual reader with 32-bit native records, including sparse and reordered groups, shared-stock
firing modes, distinct groups sharing a deduplication index, negative groups, stacks, empty ammo,
missing snapshots and click-column mappings. Real ammo and countdowns still use the group's
simulation stock, independently of `+0x20`.

Weapon icons use the UI weapon's borrowed texture pointer at `+0x24`, selected alongside the name
in `panel_weapons.h`. Native `0x11DF0DD..0x11DF0E6` passes that pointer to `0x117E1F0`, which stores
it in the toggle button at `B+0xEC`. Native Draw reads it at `0x11F97D0`, queries its float width/height
with thiscall `0x7CD280(texture, size_out)`, and submits it at `0x11F98B6` through thiscall
`0x10E11D0(texture_drawer, ctx, rect, texture, bgra, layer)`. Both drawers come from
`resources = [[style+4]+0xC]`: the rectangle drawer is `[resources+0x10]`, but the texture drawer is
`[resources+0x28]`. Native `0x11F931A..0x11F9330` loads both separately; `0x11F982F` reloads the latter
for the icon submission. The redraw keeps both pointers in its per-draw context and uses the texture drawer
for icons, including the flush before a tooltip. These native accesses and the submit call are fingerprinted.
The redraw uses those same size/draw helpers,
with fingerprint checks in `panel_textures.h`, fitting each icon into 24×16 layout pixels and tinting
it with the name colour. The three-icon queue is consumed on the UI thread after the rectangle batch
and before any tooltip. No texture references survive the Draw or are retained/released by the mod.
Host regressions cover placement at multiple scales, aspect ratio, off-state tint, missing textures,
selection changes and submission; native Windows appearance remains to be checked.

### Deployment-end crash, 2026-11-18

The supplied `wargame3_131544_crash_2026_11_18T11_14_31C0.mdmp` matches the local DLL's PE timestamp
`0x6AFD87A0`. Its exception is `0xC0000005` at `0x01B0A8B4`, with return address `0x007BC666`:
the native mesh renderer at `0x7BC663` calls `[vtable+0x2C]` on a `TMeshMaterial` (vtable
`0x0194A538`). That slot is the next class's RTTI locator, not executable code. The rectangle drawer's
`+0xC` is already a material; the texture helper treats its drawer's `+0xC` as a base technique and
wraps it in another material (`0x10E0594..0x10E05A1`, `0x10E31FE`). Passing the rectangle drawer
therefore queues a material whose technique is itself a material, explaining the later invalid virtual
call. No mod code needs to remain on the stack when it fails. The log's last entry binds the first
weapon control, consistent with the first weapon-icon submission at the deployment transition.

The host texture regression now supplies distinct rectangle and texture drawers and fails with the old
submission path. It also checks that a missing texture drawer drops queued icons. Native Windows
retesting of deployment-to-match and weapon selection is still required.
