"""Validate the purchase-counter call sites and owning text ABI against build 131544."""
import re
import sys
from pathlib import Path
from sources import text

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 're'))
from pe import PE, EXE, call_refs

pe = PE(EXE)
source = text('income.h')
guards = re.findall(r'\{(0x[0-9A-F]+),(0x[0-9A-F]+),(0x[0-9A-F]+)u\}', source)
assert len(guards) >= 17
for address, length, expected in guards:
    at, n, expected = int(address, 16), int(length, 16), int(expected, 16)
    off = pe.va2off(at)
    value = 2166136261
    for byte in pe.d[off:off + n]:
        value = ((value ^ byte) * 16777619) & 0xffffffff
    assert value == expected, f'fingerprint differs at {at:#x}'

calls = re.search(r'g_income_calls\[\] = \{([^}]+)\}', source).group(1)
calls = [int(at, 16) for at in re.findall(r'0x[0-9A-F]+', calls)]
native_calls = [at for at, kind in call_refs(pe, [0x1184CB0])[0x1184CB0]
                if kind == 'call' and 0x11DFC50 <= at < 0x11E003D]
assert calls == native_calls == [0x11DFE58, 0x11DFF7F, 0x11DFFD4]
assert pe.u32(0x19FC974) == 0x1187910  # destructor: releases both inputs, frees 0x44
assert pe.u32(0x19FC978) == 0x1174410  # formatter: +8 format, +1C first argument
assert pe.u32(0x197EB2C + 12) == 0x928F00  # retained lstring format
assert pe.u32(0x19FC95C + 12) == 0xBC9BC0  # retained narrow string parameter

# Exact shared income: the redirected calls still target the native division and module lookup.
def call_target(at):
    rel = int.from_bytes(pe.d[pe.va2off(at) + 1:pe.va2off(at) + 5], 'little', signed=True)
    assert pe.d[pe.va2off(at)] == 0xE8
    return (at + 5 + rel) & 0xffffffff
assert call_target(0xBC5E8C) == 0xC1D9F0   # M+0x48 / team players
assert call_target(0xBC59B5) == 0xC19C50   # M+0x48 = 0 each update
assert call_target(0xBC9772) == 0xC14790   # M+0x48 += held zone income
assert call_target(0x11DFEC5) == 0x131B2E0 # ProdMenu income module lookup
assert [at for at, kind in call_refs(pe, [0xC1D9F0])[0xC1D9F0]] == [0xBC5E8C]
assert re.search(r'INCOME_SPLIT_CALL +0x00BC5E8Cu', source) and re.search(r'INCOME_MODULE_CALL 0x011DFEC5u', source)
team_vt = 0x19AF23C   # TWargameTacticalBattleTeamDescriptionModule: slot 21 publishes into M+0xC
assert pe.u32(team_vt + 21 * 4) == 0xC1DCC0
bridge_vt = 0x1A136A0 # TWargameTacticalBattleTeamDescriptionIATo3D (the bridge at M+0xC)
assert pe.u32(bridge_vt + 6 * 4) == 0x1352360   # +0xA8 -> +0xA4
assert pe.u32(bridge_vt + 10 * 4) == 0x1353050  # +0xA4 -> buffer (+0x18) +0x5C

print(f'income: {len(guards)} fingerprints, three formatting calls and owning text ABI match')
