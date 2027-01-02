#!/bin/sh
# Build one current Windows package with the shipped INI settings.
set -eu
cd "$(dirname "$0")"
sh build.sh
python3 - <<'PY'
from pathlib import Path
from zipfile import ZipFile, ZipInfo, ZIP_DEFLATED

build = Path('build')
files = {'version.dll': build / 'version.dll', 'dui.dll': build / 'dui.dll', 'dui.ini': Path('dui.ini'),
         'INSTALL.txt': Path('INSTALL.txt'), 'LICENSE.txt': Path('../../LICENSE'),
         'NotoSans-OFL.txt': Path('NotoSans-OFL.txt')}
def content(name, path):   # text with Windows line ends: an old Notepad shows the others as one long line
    data = path.read_bytes()
    return data if name.endswith('.dll') else data.replace(b'\r\n', b'\n').replace(b'\n', b'\r\n')
with ZipFile(build / 'dui.zip', 'w', ZIP_DEFLATED, compresslevel=9) as package:
    for name, path in files.items():
        package.writestr(ZipInfo.from_file(path, name), content(name, path), ZIP_DEFLATED, 9)
with ZipFile(build / 'dui.zip') as package:
    assert package.testzip() is None
    assert sorted(package.namelist()) == sorted(files)
    for name, path in files.items():
        assert package.read(name) == content(name, path)
print(f'packaged {build.resolve() / "dui.zip"}')
PY
