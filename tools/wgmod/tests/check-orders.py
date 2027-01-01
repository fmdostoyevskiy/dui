"""Validate the order display's executable assumptions: fingerprints, class vtables and order token names."""
import re
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 're'))
from pe import PE, EXE

pe = PE(EXE)
src = Path(__file__).resolve().parents[1] / 'src'
source = (src / 'orders.h').read_text() + (src / 'incoming.h').read_text()

guards = re.findall(r'\{(0x[0-9A-F]+),(0x[0-9A-F]+),(0x[0-9A-F]+)u\}', source)
assert len(guards) >= 10
for address, length, expected in guards:
    at, n, expected = int(address, 16), int(length, 16), int(expected, 16)
    value = 2166136261
    for byte in pe.d[pe.va2off(at):pe.va2off(at) + n]:
        value = ((value ^ byte) * 16777619) & 0xffffffff
    assert value == expected, f'fingerprint differs at {at:#x}'

# Every class constant is the vtable of the class it is named for (RTTI complete object locator).
classes = {
    'OD_VT_STATE_ENGINE': 'TStateEngineModule', 'OD_VT_GROUPABLE': 'TGroupableUnitModule',
    'OD_VT_GROUP': 'TGroupModule', 'OD_VT_LAND_HANDLER': 'TMouvementHandlerLandVehicle',
    'OD_VT_LINK_TEAM': 'TLinkTeamModule', 'OD_VT_DESTINATION': 'TOrderWithDestinationParameters',
    'OD_VT_TARGET': 'TOrderWithTargetParameters', 'OD_VT_DEST_TARGET': 'TOrderWithDestinationOrTargetParameters',
    'OD_VT_MOVE': 'TMoveOrderParameters', 'OD_VT_ATTACK': 'TAttackOrderParameters',
    'IN_VT_GHOST': 'TGhostManager', 'IN_VT_PRODUCTION': 'TProductionRenfort',
    'OD_VT_SHOOT': 'TShootOrderParameters', 'OD_VT_LOAD': 'TOrderLoadParameters',
}
for name, cls in classes.items():
    value = int(re.search(rf'#define {name}\s+(0x[0-9A-F]+)u', source).group(1), 16)
    col = pe.u32(value - 4)
    td = pe.u32(col + 12)
    mangled = pe.cstr(td + 8)
    assert mangled.split('@')[0] == f'.?AV{cls}', f'{name} {value:#x} is {mangled}'

# The token singleton constructor (0xB66DA0) names each field: push name; lea ecx,[esi+offset]; call 0x4E81C0.
names = {}
start, end = pe.va2off(0xB66DF7), pe.va2off(0xB670A0)
code = pe.d[start:end]
for m in re.finditer(rb'\x68(....)\x8d\x4e(.)\xe8|\x68(....)\x8d\x8e(....)\xe8', code, re.S):
    if m.group(1):
        names[m.group(2)[0]] = pe.cstr(struct.unpack('<I', m.group(1))[0])
    else:
        names[struct.unpack('<I', m.group(4))[0]] = pe.cstr(struct.unpack('<I', m.group(3))[0])
names[0x10] = pe.cstr(0x1947C80)
# Each mapped token's name in orders.h is the one the constructor gives that field.
mapped = re.findall(r'\{(0x[0-9A-F]+),OD_[A-Z_]+,"(\w+)"\}', source)
assert len(mapped) >= 24
for offset, name in mapped:
    o = int(offset, 16)
    assert names.get(o) == name, f'token +{o:#x} is {names.get(o)}, not {name}'
assert re.search(r'#define OD_TOKEN_MOVE\s+0x18\n', source) and names[0x18] == 'Move'
assert re.search(r'#define OD_TOKEN_FOLLOW\s+0x2C\n', source) and names[0x2C] == 'FollowFormation'

# Order id -> token (0xD2DB70, byte table 0xD2DD9C, jump table 0xD2DD38): UnloadFromTransport (0xE) takes the default
# case, whose getter 0xB6F5B0 returns the None token (+0x10); Move (4) has a case of its own.
assert pe.cstr(pe.u32(0x1D85538)) == 'UnloadFromTransport' and pe.u32(0x1D8553C) == 0xE
case = lambda i: pe.u32(0xD2DD38 + 4 * pe.d[pe.va2off(0xD2DD9C + i)])
assert case(0xE) == 0xD2DD24 and case(4) != 0xD2DD24, 'order id to token switch'
off = pe.va2off(0xB6F5B0)
assert pe.d[off:off + 8] == bytes.fromhex('a1 20 af 03 02 8b 48 10'), 'None token getter'
assert re.search(r'#define OD_ORDER_ID_UNLOAD\s+0x0E\n', source)
off = pe.va2off(0xAC1B38)     # the group's init stores property 0x48 at +0x8C
assert pe.d[off:off + 6] == bytes.fromhex('89 85 8c 00 00 00'), 'group order id'

# Fast move: the click feedback 0xD01130 takes its Move case (Python order 4) to 0xD011E8, which checks the options'
# byte +1 (cmp byte [eax+1],0; jne) and, when it is 0, uses descriptor field +0x28, registered as FXFeedbackFastMove
# (+0x24 FXFeedbackMove otherwise).
assert pe.u32(0xD01334 + 4 * pe.d[pe.va2off(0xD01364 + 4 - 1)]) == 0xD011E8
off = pe.va2off(0xD011EF)
assert pe.d[off:off + 6] == bytes.fromhex('80 78 01 00 75 1a'), 'fast move feedback test'
off = pe.va2off(0xD011FA)
assert pe.d[off:off + 3] == bytes.fromhex('ff 70 28')
for at, field, name in ((0xCFF849, 0x24, 'FXFeedbackMove'), (0xCFF862, 0x28, 'FXFeedbackFastMove')):
    o = pe.va2off(at)
    assert pe.d[o] == 0x6A and pe.d[o + 1] == field and pe.d[o + 4] == 0x68, f'{name} registration'
    assert pe.cstr(pe.u32(at + 5)) == name, f'{name} registration'
assert re.search(r'#define OD_GROUP_OPTIONS\s+0xD0\n', source)

# The map's box (od_map_read): 0xBB0B50 keeps a point between [world+30]'s +10/+14 and +18/+1C; the order executor calls it.
off = pe.va2off(0xBB0B50)
assert pe.d[off:off + 5] == bytes.fromhex('a1 1c d3 01 02'), 'map box: world'
code = pe.d[off:off + 0x66]
for part in ('8b 40 30', 'f3 0f 10 50 18', 'f3 0f 10 48 1c', 'f3 0f 10 58 10', 'f3 0f 10 60 14'):
    assert bytes.fromhex(part) in code, f'map box: {part}'
off = pe.va2off(0xB31902)
assert pe.d[off] == 0xE8 and 0xB31907 + struct.unpack_from('<i', pe.d, off + 1)[0] == 0xBB0B50, 'map box: caller'

# The road policy enum named in orders.h: MayUseRoad 2, CannotUseRoad 1, MustUseRoad 0.
for at, name, value in ((0x1D85038, 'MayUseRoad', 2), (0x1D85040, 'CannotUseRoad', 1), (0x1D85048, 'MustUseRoad', 0)):
    assert pe.cstr(pe.u32(at)) == name and pe.u32(at + 4) == value, f'road policy {name}'

# The singleton global and the getter pattern (mov eax,[203AF20]; mov ecx,[eax+...]) the tokens are read through.
off = pe.va2off(0xB66DE9)
assert pe.d[off:off + 6] == bytes.fromhex('89 35 20 af 03 02')
print(f'orders: {len(guards)} fingerprints, {len(classes)} class vtables and {len(mapped)} order token names match')
