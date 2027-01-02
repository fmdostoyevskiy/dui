"""Validate the artillery marker's executable assumptions: fingerprints, class vtables, ammunition field offsets
and the globals it reads."""
import re
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 're'))
from pe import PE, EXE
from sources import text

pe = PE(EXE)
source = text('artillery.h')

guards = re.findall(r'\{(0x[0-9A-F]+),(0x[0-9A-F]+),(0x[0-9A-F]+)u\}', source)
assert len(guards) >= 8
for address, length, expected in guards:
    at, n, expected = int(address, 16), int(length, 16), int(expected, 16)
    value = 2166136261
    for byte in pe.d[pe.va2off(at):pe.va2off(at) + n]:
        value = ((value ^ byte) * 16777619) & 0xffffffff
    assert value == expected, f'fingerprint differs at {at:#x}'

classes = {'AR_VT_COMPANY_UNIT': 'TCompanyUnitModule', 'AR_VT_WEAPON_MANAGER': 'TWeaponManagerModule'}
for name, cls in classes.items():
    value = int(re.search(rf'#define {name}\s+(0x[0-9A-F]+)u', source).group(1), 16)
    mangled = pe.cstr(pe.u32(pe.u32(value - 4) + 12) + 8)
    assert mangled.split('@')[0] == f'.?AV{cls}', f'{name} {value:#x} is {mangled}'

# Module keys: each module's collection is looked up through its key in the descriptor [201E6A0].
for name, at in (('AR_KEY_COMPANY_UNIT', 0xC5B1A9), ('AR_KEY_WEAPON_MANAGER', 0xDA0225)):
    key = int(re.search(rf'#define {name}\s+(0x[0-9A-F]+)', source).group(1), 16)
    code = pe.d[pe.va2off(at):pe.va2off(at) + 0x20]
    assert code.startswith(b'\xa1\xa0\xe6\x01\x02') and b'\x8b\x80' + struct.pack('<I', key) in code, name

# TAmmunition registration (push offset; push 0; push name; call registrar) names the fields read.
start, end = pe.va2off(0xC2F780), pe.va2off(0xC30060)
fields = {}
for m in re.finditer(rb'(?:\x68(....)|\x6a(.))\x6a\x00\x68(....)\xe8', pe.d[start:end], re.S):
    offset = struct.unpack('<I', m.group(1))[0] if m.group(1) else m.group(2)[0]
    fields[pe.cstr(struct.unpack('<I', m.group(3))[0])] = offset
expected = {
    'TirIndirect': 0xF1, 'PhysicalDamages': 0xAC, 'SmokeDescriptor': 0x10C, 'TempsDeVisee': 0x58,
    'NbrProjectilesSimultanes': 0xD8, 'DispersionAtMinRange': 0x9C, 'DispersionAtMaxRange': 0xA0,
    'CorrectedShotDispersionMultiplier': 0xA4, 'PorteeMaximale': 0x6C, 'PorteeMinimale': 0x70,
    'Arme': 0xE8,
}
for name, offset in expected.items():
    assert fields.get(name) == offset, f'{name} at {fields.get(name)}, not {offset:#x}'
    assert re.search(rf'ammo(\+|\[)0x{offset:X}\b', source), f'{name} +{offset:#x} not read in artillery.h'

# The weapon card's AP from Arme, as ar_card_ap has it: Arme-0x22 when that is 0..0x1E, else Arme-5+1.0 up to 0x3B.
assert pe.d[pe.va2off(0x11EF4BD):pe.va2off(0x11EF4C8)] == bytes.fromhex('8d42fb 83c2de 83fa1e 762b'.replace(' ', ''))
assert pe.d[pe.va2off(0x11EF4D5):pe.va2off(0x11EF4D8)] == bytes.fromhex('83f83b')
assert pe.d[pe.va2off(0x11EF4E9):pe.va2off(0x11EF4F1)] == bytes.fromhex('f30f5815e8269301')
assert struct.unpack('<f', pe.d[pe.va2off(0x19326E8):pe.va2off(0x19326E8) + 4])[0] == 1.0
assert pe.cstr(0x1A01BC0) == 'APPOWER'

# Globals: the projectile manager is the object 0xCF7FE0 appends to; G is copied at 0xCBA435.
for call in (0xCDE829, 0xCDF2E3):
    code = pe.d[pe.va2off(call) - 0x20:pe.va2off(call)]
    assert b'\x8b\x0d\x28\xc3\x03\x02' in code, f'{call:#x}: projectile manager not loaded before the append'
    assert struct.unpack('<i', pe.d[pe.va2off(call) + 1:pe.va2off(call) + 5])[0] + call + 5 == 0xCF7FE0
assert pe.d[pe.va2off(0xCBA435):pe.va2off(0xCBA43D)] == bytes.fromhex('f3 0f 11 05 08 dd 03 02')
# The relation table: 0xA635E0 reads row a ([+0x24] + a*20, its entries at +0xC); 0xA64F30 copies [+0x28] rows of
# 20 bytes, each with [+0x10] entries, so those are the bounds ar_relation keeps to (a ground target's owner is team 0x17).
assert pe.d[pe.va2off(0xA635E0):pe.va2off(0xA635FE)] == bytes.fromhex(
    '8b442404 8d0c80 a1945f0202 8b4024 8b4c880c 8b442408 833c8102 0f94c0'.replace(' ', ''))
assert pe.d[pe.va2off(0xA64F44):pe.va2off(0xA64F47)] == bytes.fromhex('8b4628')
assert pe.d[pe.va2off(0xA64F67):pe.va2off(0xA64F73)] == bytes.fromhex('8d04ad00000000 03c5 c1e002'.replace(' ', ''))
assert pe.d[pe.va2off(0xA64F8A):pe.va2off(0xA64F8D)] == bytes.fromhex('8b4624')
assert pe.d[pe.va2off(0xA64F9B):pe.va2off(0xA64F9E)] == bytes.fromhex('8d5810')
assert pe.d[pe.va2off(0xA64FA8):pe.va2off(0xA64FAA)] == bytes.fromhex('8b33')
assert 'relations+0x28' in source and 'entry+0x10' in source and 'entry+0xC' in source
for name, value in (('AR_PROJECTILES', 0x0203C328), ('AR_SIM_CLOCK', 0x0201D318), ('AR_ALLIANCE', 0x02025F94),
                    ('AR_SCATTER_G', 0x0203DD08)):
    assert re.search(rf'#define {name}\s+\(\([^)]*\)0x{value:08X}u\)', source), name
print(f'artillery: {len(guards)} fingerprints, {len(classes)} class vtables, 2 module keys, '
      f'{len(expected)} ammunition fields and 4 globals match')
