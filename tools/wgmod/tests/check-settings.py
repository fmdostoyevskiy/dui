"""Check the options page against the local, unmodified game and against the modules' settings: fingerprints, the vtable
slots it replaces, the places of the rows, and that every step a row offers is a value the config loader keeps."""
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 're'))
from pe import PE, EXE

pe = PE(EXE)
src = Path(__file__).resolve().parents[1] / 'src'
source = (src / 'settings.h').read_text()
guards = re.findall(r'\{(0x[0-9A-F]+),(0x[0-9A-F]+),(0x[0-9A-F]+)u\}', source)
assert len(guards) > 20
for address, length, expected in guards:
    at, n, expected = int(address, 16), int(length, 16), int(expected, 16)
    offset = pe.va2off(at)
    value = 2166136261
    for byte in pe.d[offset:offset + n]:
        value = ((value ^ byte) * 16777619) & 0xffffffff
    assert value == expected, f'fingerprint differs at {at:#x}'

pages = [[int(v, 16) for v in m] for m in
         re.findall(r'\{(0x\w+),(0x\w+),(0x\w+),(0x\w+)\},\s+/\*', source)]
assert len(pages) == 5
for vt, container, draw, take in pages:
    assert pe.u32(vt + 8) == draw and pe.u32(vt + 12) == take, f'{vt:#x}'
assert pe.u32(0x1A05770) == 0x1238C80
# The listener's first five ids open the five pages: state pushed = id + 1 (push imm8 after two pushes' setup).
for button in range(5):
    at = pe.va2off(pe.u32(0x1238FFC + 4 * button))
    assert pe.d[at + 0x11:at + 0x14] == bytes([0x50, 0x6A, button + 1]), button

layout = '\n'.join(p.read_text() for p in sorted((src / 'modules').glob('*/config.h')))
config = layout + (src / 'config.h').read_text() + (src / 'events.h').read_text()
text = r'"[^"]*"'
rows, places = [], []
for kind, args in re.findall(r'^    ST_(SWITCH|STEPS|LIST|PICK|TINT)\((.*)\),$', layout, re.M):
    a = re.findall(rf'{text}|[^,]+', args)
    places.append((a[0], int(a[1]), a[2]))
    rows.append((kind, a[3].strip('"'), a[4].strip('"'), a[7:]))
assert len(rows) == layout.count('\n    ST_')
# No two rows share a place, and the rows under one heading follow each other: each heading shows once per sub-tab.
places.sort()
assert len({p[:2] for p in places}) == len(places)
runs = [(sub, group) for i, (sub, _, group) in enumerate(places) if not i or (places[i-1][0], places[i-1][2]) != (sub, group)]
assert len(set(runs)) == len(runs), runs
kept = {'text_size': lambda v: 50 <= v <= 300, 'text_scaling': lambda v: v <= 100, 'scale': lambda v: 75 <= v <= 200, 'menu_scale': lambda v: 100 <= v <= 200, 'always_opacity': lambda v: 10 <= v <= 100, 'opacity': lambda v: 1 <= v <= 100, 'budget_us': lambda v: 1000 <= v <= 10000,
        'grid_m': lambda v: v == 0 or 50 <= v <= 1000, 'cells': lambda v: 16 <= v <= 512 and v % 2 == 0,
        'merge_ms': lambda v: v <= 60000, 'sound_cooldown_ms': lambda v: v <= 60000,
        'threshold_window_ms': lambda v: 1 <= v <= 60000, 'damage_threshold': lambda v: v <= 1000000,
        'suppression_threshold': lambda v: v <= 1000000}
colors = {k: n for n, k in re.findall(r'X\((\w+),"(\w+)"', (src / 'colors.h').read_text())}
assert {k for kind, _, k, _ in rows if kind == 'TINT'} == set(colors)
for kind, section, key, rest in rows:
    if kind == 'PICK':
        assert (section, key) in {('panel', 'font'), ('objectives', 'names')}
        continue
    if kind == 'TINT':
        assert section == 'colors' and key in colors and rest[0] == 'CO_' + colors[key], key
        continue
    variable = rest[1]
    read = re.search(rf'{variable} = (?:\(int\))?GetPrivateProfileIntA\("{section}",\s*"{key}",\s*(\d+)', config)
    assert read, key
    if kind == 'SWITCH':
        assert key not in kept
        continue
    if kind == 'STEPS':
        lo, hi, step = map(int, rest[-3:])
        steps = list(range(lo, hi + 1, step))
    else:
        steps = [int(v) for v in rest[6:]]
        assert len(steps) == int(rest[5]) <= 8, key
    assert steps == sorted(set(steps)) and all(map(kept[key], steps)), key
    assert int(read[1]) in steps, f'{key}: the default is not one of the steps'
# Every setting is on the page or knowingly left to the file.
offered = {(section, key) for _, section, key, _ in rows}
assert len(offered) == len(rows)
offered = {o for o in offered if o[0] != 'colors'}
read = set(re.findall(r'GetPrivateProfile(?:Int|String)A\(\s*"(\w+)"\s*,\s*"(\w+)"', config))
assert read - offered == {('los', 'profile'), ('los', 'check'), ('los', 'sweep'), ('panel', 'font_face')}, read - offered
print(f'options page: {len(guards)} native fingerprints, {len(pages)} pages and {len(rows)} rows match')
