"""Validate LOS helpers, cursor input dispatch and feedback calling convention."""
import re
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 're'))
from pe import PE, EXE
from sources import text

pe = PE(EXE)
source = text('los.h', 'battlefield.h', 'hud_root.h', 'camera_follow.h', 'keys.h')
guards = re.findall(r'\{(0x[0-9A-F]+),(0x[0-9A-F]+),(0x[0-9A-F]+)u\}', source)
assert len(guards) > 50
for address, length, expected in guards:
    at, n, expected = int(address, 16), int(length, 16), int(expected, 16)
    offset = pe.va2off(at)
    value = 2166136261
    for byte in pe.d[offset:offset + n]:
        value = ((value ^ byte) * 16777619) & 0xffffffff
    assert value == expected, f'fingerprint differs at {at:#x}'

# Shared input receives five arguments (thiscall ret20), copies world XYZ to
# cursor+0C, and dispatches an empty selection through +38, bypassing +34.
off = pe.va2off(0xBDFF42)
assert pe.d[off:off+6] == bytes.fromhex('8b 4d 08 8d 5f 0c')
off = pe.va2off(0xBE00B9)
assert pe.d[off:off+32] == bytes.fromhex(
    '83 7f 4c 00 8b cf 8b 07 74 0a ff 75 18 ff 50 34 '
    '8b d8 eb 0c 6a 09 6a 00 ff 50 38 bb 09 00 00 00')
off = pe.va2off(0xBE012D)
assert pe.d[off:off+3] == bytes.fromhex('c2 14 00')

# Native shared input replaces cursor+78's under-mouse IA list before dispatching
# feedback. The list uses the same data+2C/count+30 layout as the selection.
off = pe.va2off(0xBE0010)
assert pe.d[off:off+12] == bytes.fromhex('8b 4f 78 8b 55 ec 8b 41 2c 8b 49 30')
off = pe.va2off(0xBE006A)
assert pe.d[off:off+9] == bytes.fromhex('8b 4f 78 56 e8 fd ca 91 ff')

# Selected feedback caller pushes flag, address of world XYZ, order, event (ret16).
off = pe.va2off(0xBE0787)
assert pe.d[off:off+7] == bytes.fromhex('50 8d 45 d8 8b cf 50')
call = pe.va2off(0xBE079B)
assert pe.d[call] == 0xe8
assert 0xBE079B + 5 + struct.unpack_from('<i', pe.d, call + 1)[0] == 0xBDE0D0
print(f'los: {len(guards)} native fingerprints, cursor dispatch, under-mouse list and feedback caller match')
