"""Check notification hook sites, ABI prefixes, suppression jumps and configuration coverage."""
import configparser
import re
import struct
import sys
from pathlib import Path
root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root.parent / 're'))
from pe import PE, EXE
from sources import text
pe = PE(EXE)
source = text('events.h')
guards = re.findall(r'\{(0x[0-9A-F]+),(0x[0-9A-F]+),(0x[0-9A-F]+)u\}', source)
assert len(guards) >= 30
for address, length, expected in guards:
    at, n, expected = int(address,16), int(length,16), int(expected,16)
    o = pe.va2off(at)
    value = 2166136261
    for b in pe.d[o:o+n]: value = ((value ^ b)*16777619)&0xffffffff
    assert value == expected, f'fingerprint differs at {at:#x}'

def raw(at, n):
    off = pe.va2off(at)
    return pe.d[off:off+n]
def call(at, target):
    data = raw(at,5)
    assert data[0] == 0xe8 and at+5+struct.unpack_from('<i',data,1)[0] == target, hex(at)
for at, target in [(0xAA68A0,0xBB3EE0),(0xA9530D,0xA954B0),
                   (0xA94C6A,0xA954B0),(0xA94F0A,0xA954B0),
                   (0xC3EBBE,0xA93410),(0xC3EBEF,0xA93410)]: call(at,target)
# Capture call bridge's extra unit comes from the producer's preserved frame slot.
assert raw(0xC3E71F,3) == bytes.fromhex('897d10')
# Space descriptor -> controller -> scene -> camera, shared with the UI-only view snapshot.
assert raw(0x9AABE8,3) == bytes.fromhex('8b712c')
assert raw(0x9AABFA,3) == bytes.fromhex('8b7660')
assert raw(0x9AAC47,3) == bytes.fromhex('8b4670')
# The trampoline helper copies these prefixes without relocation. Full instruction boundaries,
# no rel32 instructions, no conditional branch into the displaced span.
for address, data in [(0xBFC930,'83ec085657'),(0xA95120,'558bec6aff'),(0xA951A0,'558bec6aff'),
                      (0xBFEDE0,'558bec6aff'),(0xC95040,'558d6c249c'),
                      (0xAA6650,'538bdc83ec08'),(0xA953F0,'83ec0c5556'),(0xBAE530,'568b714485f6'),
                      (0x99E5B0,'83ec38a11817dd01'),(0xAD4C30,'558bec6aff'),
                      (0xBAE920,'568b3580bd0302')]:
    assert raw(address,len(data)//2) == bytes.fromhex(data), hex(address)
# Camera descriptor is the concrete modern-warfare descriptor, native return optional<float>.
assert pe.u32(0x19873E8+0x28) == 0x9AABD0
assert raw(0x9AAD1E,3) == bytes.fromhex('c20800')
# Camera frustum construction uses these normalized bounds for all three axes.
assert struct.unpack('<4f',raw(0x193D820,16)) == (-1.,-1.,-1.,1.)
assert struct.unpack('<4f',raw(0x193D4E0,16)) == (1.,1.,1.,1.)
call(0xAD6673,0x6C15B0)
call(0xAD6684,0x6D3390)
# The result screen's script binding parses a winner number and a reason and calls the hooked function; the hook takes
# both off the stack. The grade function's three rule arguments are as read in events_result.
call(0xA58E5D,0xBB6980)
assert pe.cstr(0x1993134) == 'BiE'
assert raw(0xBB6AA5,3) == bytes.fromhex('c20800')
assert raw(0xBF8086,5)[0] == 0xe8 and raw(0xBF8090,3) == bytes.fromhex('83c414')
# Departure banners: the script binding calls the hooked hint function, which takes four stack arguments.
call(0xA262A1,0xAD4C30)
assert raw(0xAD4D37,3) == bytes.fromhex('c21000')
# The tokens are the strings packed six bits a character by 0x502770 (digits from 1, A from 11, _ 37, a from 38).
def token(name):
    value = 0
    for ch in name:
        value = value<<6 | (37 if ch == '_' else ord(ch)-(0x2F if ch.isdigit() else 0x36 if ch.isupper() else 0x3B))
    return value
for name, symbol in (('LEFT_GAME','LEFT'),('SURRENDER','SURRENDER')):
    written = re.search(rf'EVENTS_TOKEN_{symbol} (0x[0-9A-F]+)ull',source).group(1)
    assert int(written,16) == token(name), name
# Match start: the phase checker's vtable slot. The score margin: the global the result rule compares against.
assert pe.u32(0x19FF310) == 0x11BC990
assert raw(0xC157FC,8) == bytes.fromhex('f30f100558630202')
assert raw(0xB91E71,8) == bytes.fromhex('f30f110558630202')
call(0xA5ADED,0xBAE920)
# The contest check replaces the only call of the capture evaluation.
call(0xBDB36C,0xBC5690)
# All documented types must have an explicit sound setting.
queue = text('event_queue.h')
keys = re.search(r'eq_keys\[EQ_KINDS\] = \{(.*?)\};',queue,re.S).group(1)
keys = re.findall(r'"([a-z_]+)"',keys)
ini = configparser.ConfigParser()
ini.read(root / 'dui.ini')
assert len(keys) == 36 and set(keys) == set(ini['event_sounds'])
# String-valued cues and their parser are exercised by events-native.c.
assert ini.getint('events','enabled') == 1
assert ini.getint('events','match_start') == 0 and ini.getint('events','match_end') == 0
assert ini.getint('events','score_margin') == 1
for key, expected in {'merge_ms':15000, 'damage_threshold':2, 'suppression_threshold':200,
                      'threshold_window_ms':6000, 'offscreen_only':1}.items():
    assert ini.getint('events',key) == expected
print(f'events: {len(guards)} executable fingerprints, hook/camera/audio ABI sites and all 36 sound keys match')
