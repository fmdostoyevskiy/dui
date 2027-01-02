"""Compare every game address the mod patches, and what it points each at, with tests/patches.txt. The listing comes
from `test-startup patches` (the real installers on the shipped exe). Run with --update after a change that is meant to
patch something else, and read the diff."""
import difflib
import subprocess
import sys
from pathlib import Path

root = Path(__file__).resolve().parents[1]
binary = root / 'build/test-startup'
expected = root / 'tests/patches.txt'
symbols = {}
for line in subprocess.check_output(['nm', binary], text=True).splitlines():
    parts = line.split()
    if len(parts) == 3 and parts[1] in 'tT':
        symbols[int(parts[0], 16)] = parts[2]

def describe(at, raw):
    data = bytes.fromhex(raw)
    if len(data) >= 5 and data[0] == 0xE9:
        target = (at + 5 + int.from_bytes(data[1:5], 'little')) & 0xFFFFFFFF
        return f'hook {len(data)} -> {symbols[target]}'
    if len(data) == 4:
        value = int.from_bytes(data, 'little')
        if value in symbols:
            return f'slot -> {symbols[value]}'
        target = (at + 4 + value) & 0xFFFFFFFF
        if target in symbols:
            return f'call -> {symbols[target]}'
    return f'bytes {raw}'

runs = []
for line in subprocess.check_output([binary, 'patches'], text=True, cwd=root).splitlines():
    kind, _, rest = line.partition('|')
    if kind == 'run':
        runs.append((rest, []))
    elif kind == 'patch':
        name, at, raw = rest.split('|')
        runs[-1][1].append(f'{name}: {at} {describe(int(at, 16), raw)}')
    elif kind == 'link':
        name, at, to = rest.split('|')
        runs[-1][1].append(f'{name}: {at} also -> {symbols[int(to, 16)]}')
    elif kind == 'state':
        runs[-1][1].append(f'state: {rest}')
assert len(runs) > 1

out, base = [], runs[0][1]
for index, (name, lines) in enumerate(runs):
    out.append(f'== {name}')
    if index:   # only what differs from everything on
        lines = [d for d in difflib.ndiff(base, lines) if d[0] in '+-' and not d.startswith('- state')]
    out += lines
text = '\n'.join(out) + '\n'
if '--update' in sys.argv:
    expected.write_text(text)
elif text != expected.read_text():
    sys.stdout.writelines(difflib.unified_diff(expected.read_text().splitlines(True), text.splitlines(True),
                                               'tests/patches.txt', 'this build'))
    sys.exit('patches: the patched sites changed (tests/check-patches.py --update if that is meant)')
print(f'patches: {len(base) - 1} sites with everything on and {len(runs) - 1} variations match')
