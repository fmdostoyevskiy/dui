"""Check the compass ABI and orientation sources against the unmodified game."""
import re
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 're'))
from pe import PE, EXE
from sources import text

pe = PE(EXE)
source = text('minimap.h')
guards = re.findall(r'\{(0x[0-9A-F]+),(0x[0-9A-F]+),(0x[0-9A-F]+)u\}', source)
assert len(guards) >= 10
for address, length, expected in guards:
    at, n, expected = int(address, 16), int(length, 16), int(expected, 16)
    offset = pe.va2off(at)
    value = 2166136261
    for byte in pe.d[offset:offset + n]:
        value = ((value ^ byte) * 16777619) & 0xffffffff
    assert value == expected, f'fingerprint differs at {at:#x}'

assert pe.u32(0x1A02AF8 + 8) == 0x120DF10
assert pe.u32(0x1A02AF8 + 36) == 0x1210100
# Rotation enabled at resource+58, applied angle at widget+D0; the north texture
# additionally receives world+1C degrees, using the same degree multiplier as us.
for at, code in (
    (0x120E372, '8a4058'),
    (0x120E381, 'f30f108ed0000000'),
    (0x120FA7C, 'f30f10401cf30f5905b46e9501'),
    (0x120FB41, '8b86900000008b4018'),  # native NorthTexture resource+18
):
    code = bytes.fromhex(code)
    off = pe.va2off(at)
    assert pe.d[off:off + len(code)] == code, f'orientation ABI differs at {at:#x}'
assert struct.unpack_from('<f', pe.d, pe.va2off(0x1956EB4))[0] == struct.unpack('<f', struct.pack('<f', 0.017453292519943295))[0]
print(f'minimap: {len(guards)} fingerprints, draw slot and native north transforms match')
