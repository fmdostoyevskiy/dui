"""Check panel readers/input fingerprints against the local unmodified executable."""
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 're'))
from pe import PE, EXE
from sources import text

pe = PE(EXE)
root = Path(__file__).resolve().parents[1]
checks = 0
for name in ('panel.h', 'panel_model.h', 'panel_damage.h', 'panel_buttons.h', 'panel_textures.h', 'game_text.h'):
    source = text(name)
    for address, size, expected in re.findall(r'\{(0x[0-9A-F]+),(0x[0-9A-F]+),(0x[0-9A-F]+)u\}', source):
        offset = pe.va2off(int(address, 16))
        value = 2166136261
        for byte in pe.d[offset:offset + int(size, 16)]:
            value = ((value ^ byte) * 16777619) & 0xffffffff
        assert value == int(expected, 16), f'{name}: fingerprint differs at {address}'
        checks += 1
    arrays = {}
    for match in re.finditer(r'static const u8 (\w+)\[\d+\] = \{(.*?)\};', source, re.S):
        body = re.sub(r'/\*.*?\*/', '', match[2], flags=re.S)
        arrays[match[1]] = bytes(int(x, 16) for x in re.findall(r'0x([0-9A-Fa-f]{2})\b', body))
    for address, array, size in re.findall(r'bytes_match\((0x[0-9A-Fa-f]+), (\w+), (\d+)\)', source):
        if array not in arrays:
            continue
        expected = arrays[array]
        assert len(expected) == int(size), array
        offset = pe.va2off(int(address, 16))
        assert pe.d[offset:offset + len(expected)] == expected, f'{name}: {array} at {address}'
        checks += 1
assert pe.u32(0x1A01210 + 12) == 0x10C5290
for vt in (0x1A01998, 0x1A00EE8, 0x1A0107C):
    assert pe.u32(vt + 12) == 0x1169D00
assert pe.u32(0x1A01998 + 0x40) == 0x1169360
print(f'panel: {checks} data/input fingerprints and button vtable slots match')
