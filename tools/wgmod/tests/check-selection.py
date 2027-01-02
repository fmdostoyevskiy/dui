"""Check the selection panel's native ABI/fingerprints against the local, unmodified game."""
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 're'))
from pe import PE, EXE
from sources import text

pe = PE(EXE)
source = text('selection.h')
guards = re.findall(r'\{(0x[0-9A-F]+),(0x[0-9A-F]+),(0x[0-9A-F]+)u\}', source)
assert len(guards) > 25
for address, length, expected in guards:
    at, n, expected = int(address, 16), int(length, 16), int(expected, 16)
    offset = pe.va2off(at)
    value = 2166136261
    for byte in pe.d[offset:offset + n]:
        value = ((value ^ byte) * 16777619) & 0xffffffff
    assert value == expected, f'fingerprint differs at {at:#x}'


def code(at, n):
    offset = pe.va2off(at)
    return pe.d[offset:offset + n]


# Slots replaced: the left block's draw (ret 4) and input (ret 8).
assert pe.u32(0x19FFE84 + 8) == 0x11D0A30 and pe.u32(0x19FFE84 + 12) == 0x11D0D00
# The Tab handler's first seven bytes are whole instructions without a relative operand.
assert code(0x9AB920, 7) == bytes.fromhex('538b5c24085657')
# The bound key is [[[handler+160]+48]+68]+C; pressed is the event's byte +8.
assert code(0x9AB92B, 15) == bytes.fromhex('8b87600100008b40488b40688b700c')
assert code(0x9AB947, 4) == bytes.fromhex('807b0800')
# The selectable test is the handler's slot 16, taking a unit proxy.
assert code(0x99E4D4, 3) == bytes.fromhex('8b5140')
# A digit key's control group is the digit: key - '0', ids at group * 16 + 2C.
assert code(0xAC9D1E, 3) == bytes.fromhex('8d6ad0')
# The holder of the game's multi-selection strip, and the cell a list wraps its items in.
assert pe.u32(0x1A0185C + 8) == 0x11F9E90 and pe.u32(0x1A0185C + 12) == 0x10C5290
assert code(0x10C70D3, 6) == bytes.fromhex('c70654a89e01') and code(0x11F8F66, 6) == bytes.fromhex('8bb3b8000000')
# The column's items in order: view header, 3D view (+CC), airport (+C8), title, button bar, all through AddItem.
for at in (0x11C9C4D, 0x11C9D08, 0x11C9DC3, 0x11C674D, 0x11C704B):
    assert code(at, 1) == b'\xe8' and (at + 5 + int.from_bytes(code(at + 1, 4), 'little')) & 0xffffffff == 0x10CB2E0, hex(at)
print(f'selection: {len(guards)} native fingerprints and all patched sites match')
