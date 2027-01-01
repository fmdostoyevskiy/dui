# Splash damage: how HE and suppression fall off with distance

Static analysis of `WarGame3.exe` build 131544, 2026-12-16. Addresses are preferred executable virtual addresses.
The constants come from `pc\ndf\patchable\gfx\gdconstanteoriginal.ndfbin` in `131544/NDF_Win.dat`. The ammunition
field offsets are in `shell-flight-notes.md` ("TAmmunition field offsets"). No native playtest was performed.

## Summary

- HE and suppression use the same falloff curve with different constants. A unit takes the full value close in, then
  the value drops in a straight line to a small leftover at the radius, and drops to zero past it.
- HE: full out to 50 % of `RadiusSplashPhysicalDamages`, 10 % at the edge.
- Suppression: full out to 25 % of `RadiusSplashSuppressDamages`, 5 % at the edge.
- Distance is 3D, from the impact point to the nearest point of the unit's box, not to its centre.

## Falloff function

`0xC4FD10(d, kind, R)` returns the multiplier on the x87 stack. With `r = d / R`:

```
r > 1      →  0
r ≤ A      →  1
otherwise  →  B + (1 − B) · (1 − r) / (1 − A)
```

`A = SplashRatioDistance[kind]` comes from the float vector at `[0x2026688]`. `B = SplashRatioDamage[kind]` comes from
`[0x20264D8]`. The constants copy at `0xB914C0` fills both: descriptor `+0xE4` goes to the vector at `0x2026680` and
`+0xF4` goes to `0x20264D0`. `1.0` is at `0x19326E8`.

The curve is continuous at `r = A`, where it equals 1. It is not continuous at `r = 1`: a unit just inside the radius
gets `B`, and a unit just outside gets 0.

## Damage kinds

`0xC2C940(kind)` on the ammunition returns the radius:

| kind | Radius field | A | B |
|---|---|---|---|
| 0 | `RayonPinned` (+0xB8) | 0.25 | 0.35 |
| 1 | `RadiusSplashSuppressDamages` (+0xB0) | 0.25 | 0.05 |
| 2 | `RadiusSplashPhysicalDamages` (+0xA8) | 0.5 | 0.1 |

The impact path below uses only kinds 1 and 2. Kind 0 also has callers (`0xC9FF6E`, `0xCDF176`, `0xCED32A`,
`0xD8BA66`), which were not traced.

`0xC2C650(kind)` returns the base value. It was not followed for each kind, but it presumably returns `SuppressDamages`
(+0xB4) for kind 1 and `PhysicalDamages` (+0xAC) for kind 2.

Sample multipliers:

| r | 0.25 | 0.5 | 0.75 | 0.9 | 1.0 | > 1.0 |
|---|---|---|---|---|---|---|
| HE (kind 2) | 1.00 | 1.00 | 0.55 | 0.28 | 0.10 | 0 |
| Suppression (kind 1) | 1.00 | 0.68 | 0.37 | 0.17 | 0.05 | 0 |

Radii are in native units, and one displayed metre is about 74.29 native (see `shell-flight-notes.md`). For example,
4004 native is about 54 displayed metres.

## Impact path

The impact handler at around `0xCF8500..0xCF95DD` processes one scheduled shell record from the projectile manager:

1. `0xCF86C2` and `0xCF86D5` read the HE and suppression radii. If the record has a target unit, the code adds a margin
   worked out from that unit's box (`0xCF86F5..0xCF8785`). `0xC82D40` collects the units within `max(R_HE, R_supp) + extent` of the impact.
2. For each unit, `0xCFCEA0` returns the distance `d` (see below). If the unit is the record's target (`[edi+4]`) and
   `0xC83900` returned true, `d` is set to 0 (`0xCF8BCF`).
3. `0xCF95E0` is called with kind 2 (`0xCF8C6A`), then with kind 1 (`0xCF8C9A`). It returns early when that kind's
   radius is ≤ 0.
4. `0xCFA120` builds the damage record. Its value `+0xC` is the product of:
   - `impact[+0x48]`;
   - the base value `0xC2C650(kind)`;
   - the damage-table value `0xA9E380(ammo family, armour level)`;
   - a multiplier, 1.0 by default, or the global at `0x203DD10` for some armour families;
   - `0xC52D90(unit, …)`;
   - the falloff `0xC4FD10(d, kind, R)`.

   The other factors were not decoded.
5. If the value is above 0, `0xCF7F40` applies the record for both kinds (`0xCF96DD..0xCF96FC`). After that:
   - kind 2 goes on to `0xC58A70` and `0xCF6460`, which were not traced;
   - kind 1 calls `0xCF83E0`, either when `d` is 0 or when `0xC2CE70` passes (`0xCF97E0..0xCF9818`).

## Distance to the unit

`0xCFCEA0` moves the impact point into the unit's local frame (`0xB50610`, `0xB50530`). It clamps the point to the
unit's box (`0xB50460`, min at `+0`, max at `+0xC`) and returns the 3D length from the clamped point to the impact
point. An impact inside the box therefore gives 0. If the box is empty on any axis (`max ≤ min`), it returns the
distance to the unit's origin instead.

So a large vehicle takes more splash than a small one at the same centre distance.

## To confirm in game

- Check that HE damage is flat inside half the radius and falls to 10 % at the edge. For example, use a single shell
  against parked trucks at known distances.
- Check that suppression has the 5 % edge and the hard cut at the radius.
- Decode the remaining factors in `0xCFA120`: `impact[+0x48]`, `0xC52D90`, and the `0x203DD10` multiplier.
