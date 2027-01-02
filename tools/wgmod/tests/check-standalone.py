"""Compiles every module on its own, as the only one in the mod: what it uses must be in the library, or in a module that it
includes itself. The mod is one translation unit, so a missing include would otherwise show only when the order changes."""
import os
import subprocess
import sys
import tempfile
from pathlib import Path
from sources import SRC

# Modules that still lean on what comes before them. Only ever shorter.
NOT_YET = {'artillery', 'events', 'labels', 'los', 'orders', 'panel', 'rail', 'selection', 'settings', 'airport', 'income', 'weapon_icons',
           'zone_names'}

CLANG = os.environ.get('LLVM', '/usr/lib/llvm/20/bin') + '/clang'
FLAGS = ['-target', 'i686-pc-windows-msvc', f'-I{SRC}', '-ffreestanding', '-fno-builtin', '-msse2', '-mfpmath=sse', '-fsyntax-only',
         '-Wall', '-Wextra', '-Wno-unused', '-Wno-unused-parameter', '-Wno-undefined-internal', '-Werror']


def errors(source):
    with tempfile.TemporaryDirectory() as folder:
        file = Path(folder) / 'one.c'
        file.write_text(source)
        return subprocess.run([CLANG, *FLAGS, str(file)], capture_output=True, text=True).stderr


modules = sorted(p.parent.name for p in (SRC / 'modules').glob('*/module.h'))
assert NOT_YET <= set(modules)
sources = {name: f'#include "modules/{name}/module.h"\nconst wg_module *one = &module_{name};\n' for name in modules}
sources['(library services)'] = '#include "lib/base.h"\n#include "lib/services.h"\n'
failed = 0
for name, source in sources.items():
    if name in NOT_YET: continue
    said = errors(source)
    if said:
        failed += 1
        print(f'{name} does not compile on its own:\n' + '\n'.join(said.splitlines()[:12]))
if failed: sys.exit('modules: include what the module uses, first lib/base.h and its own config.h')
print(f'modules: {len(modules) - len(NOT_YET)} of {len(modules)} compile on their own, as do the services')
