"""What a library version promises: the names listed in ADDONS.md, as src/lib declares them. tests/library.txt has them as of the
version in its first line. A declaration that is gone or reads differently takes a new major version, a new one a new minor.

usage: check-library.py [--update]"""
import re
import sys
from sources import SRC

ROOT = SRC.parent
RECORD = ROOT / 'tests/library.txt'
SERVICES = set(re.findall(r'X\((\w+),', (SRC / 'modules/list.h').read_text()))


def strip(text):
    return re.sub(r'\s+', ' ', re.sub(r'/\*.*?\*/', ' ', text, flags=re.S)).strip()


def listed():
    """The names in the tables under 'What the library offers', and the files they are said to be in."""
    guide = (ROOT / 'ADDONS.md').read_text()
    part = re.search(r'^## What the library offers\n(.*?)^## ', guide, re.M | re.S)[1]
    words = [w for line in part.splitlines() if line.startswith('|') for w in re.findall(r'`([^`]+)`', line)]
    files = {w for w in words if w.endswith('.h')}
    return [w for w in words if w not in files and w not in SERVICES], files


def declarations(name, text):
    """Every line a user of the name depends on: a signature, a macro's arguments, each member of a struct."""
    macro = re.search(rf'^#define {name}\b(\([^)]*\))?', text, re.M)
    if macro: return [f'{name}{macro[1] or ""}']
    struct = re.search(rf'^typedef struct(?: \w+)? \{{((?:[^{{}}]|\{{[^{{}}]*\}})*)\}} {name};', text, re.M) \
        or re.search(rf'^struct {name} \{{(.*?)^\}};', text, re.M | re.S)
    if struct: return [f'{name}: {strip(m)}' for m in strip(struct[1]).split(';') if m.strip()]
    plain = re.search(rf'^typedef [^;{{}}]*\b{name}\b[^;{{}}]*;', text, re.M)
    if plain: return [strip(plain[0])]
    function = re.search(rf'^static (?:inline )?([^;={{}}()]*(?:__attribute__\(\(\w+\)\) )?[^;={{}}()]*\b{name}\([^{{;]*\))\s*\{{', text, re.M)
    if function: return [strip(function[1]).replace('inline ', '')]
    if re.search(rf'^static const wg_fingerprint {name}\[\]', text, re.M): return [f'{name}[]']
    if re.search(rf'^enum \{{[^}}]*\b{name}\b', text, re.M): return [name]
    return []


def main(argv):
    text = '\n'.join(re.sub(r'/\*.*?\*/', ' ', p.read_text(), flags=re.S) for p in sorted((SRC / 'lib').glob('*.h')))
    names, files = listed()
    gone = [f for f in sorted(files) if not (SRC / 'lib' / f).exists()]
    if gone: sys.exit(f'library: ADDONS.md names files that are not in src/lib: {", ".join(gone)}')
    now = set()
    for name in dict.fromkeys(names):
        found = declarations(name, text)
        if not found: sys.exit(f'library: ADDONS.md lists {name}, which src/lib does not define')
        now |= set(found)
    version = tuple(int(re.search(rf'WG_LIBRARY_{part} (\d+)', text)[1]) for part in ('MAJOR', 'MINOR'))
    if f'| {version[0]}.{version[1]} |' not in (ROOT / 'ADDONS.md').read_text():
        sys.exit(f'library: ADDONS.md has no line for version {version[0]}.{version[1]}')
    if RECORD.exists():
        first, *lines = RECORD.read_text().splitlines()
        old, before = tuple(map(int, first.split('.'))), set(lines)
        removed, added = sorted(before - now), sorted(now - before)
        wanted = (old[0] + 1, 0) if removed else (old[0], old[1] + 1) if added else old
        if version < wanted:
            for line in removed: print(f'gone or changed: {line}')
            for line in added: print(f'new: {line}')
            sys.exit(f'library: that takes version {wanted[0]}.{wanted[1]} (src/lib/version.h, and a line in ADDONS.md)')
        if '--update' not in argv and (version != old or removed or added):
            sys.exit('library: run check-library.py --update to record the new version')
    elif '--update' not in argv: sys.exit('library: tests/library.txt is missing')
    if '--update' in argv: RECORD.write_text('\n'.join([f'{version[0]}.{version[1]}', *sorted(now)]) + '\n')
    print(f'library: version {version[0]}.{version[1]} offers the {len(dict.fromkeys(names))} names of ADDONS.md')


main(sys.argv[1:])
