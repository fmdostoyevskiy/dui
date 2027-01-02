"""Check the rail's native ABI/fingerprints against the local, unmodified game."""
import re
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 're'))
from pe import PE, EXE
from sources import text

pe = PE(EXE)
source = text('rail.h')
guards = re.findall(r'\{(0x[0-9A-F]+),(0x[0-9A-F]+),(0x[0-9A-F]+)u\}', source)
assert len(guards) > 30
for address, length, expected in guards:
    at, n, expected = int(address, 16), int(length, 16), int(expected, 16)
    offset = pe.va2off(at)
    value = 2166136261
    for byte in pe.d[offset:offset + n]:
        value = ((value ^ byte) * 16777619) & 0xffffffff
    assert value == expected, f'fingerprint differs at {at:#x}'

for call in (0x11E48F1, 0x11E38F4, 0x120FD4B):
    off = pe.va2off(call)
    assert pe.d[off] == 0xe8
    assert call + 5 + struct.unpack_from('<i', pe.d, off + 1)[0] == 0x10C4B90

# The match rules factory call that rail.h redirects to capture the game clock's rules object.
off = pe.va2off(0xAAA26A)
assert pe.d[off] == 0xe8
assert 0xAAA26A + 5 + struct.unpack_from('<i', pe.d, off + 1)[0] == 0xC15FC0
# Rules classes: base tick 0xC1D240 in slot 5, timer-mode getter 0x70AC20 (mov eax,[ecx+0x64]) in slot 1.
assert pe.d[pe.va2off(0x70AC20):pe.va2off(0x70AC20) + 4] == bytes.fromhex('8b4164c3')
for vt in (0x19AEF88, 0x19AEFFC, 0x19AF070, 0x19AF0E4, 0x19AF158):
    assert pe.u32(vt + 4) == 0x70AC20 and pe.u32(vt + 20) == 0xC1D240

# Slots replaced by rail.h, including deleting destructor / thiscall ret4 and input ret8.
for vt, draw, event, dtor in (
    (0x1A024D8, 0x11FA310, 0x10D4F00, 0x11EBA30),
    (0x1A00D70, 0x11E4820, 0x10C5290, 0x11D70F0),
    (0x1A00514, 0x11E3860, 0x11D0D00, 0x11D6880),
    (0x1A02BC0, 0x120FD20, 0x10D4F00, 0x1203950),
):
    assert pe.u32(vt) == dtor
    assert pe.u32(vt + 8) == draw
    assert pe.u32(vt + 12) == event
print(f'rail: {len(guards)} native fingerprints and all patched call/vtable sites match')
