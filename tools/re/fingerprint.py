"""Fingerprints of stretches of the unmodified game, as a module's table of guards takes them (wg_fingerprint in patch.h).

usage: fingerprint.py ADDRESS:BYTES ...     e.g. fingerprint.py 0x1A02AF8:0x38 0x120DF10:0x1D14"""
import sys
from pe import PE, EXE

def fingerprint(pe, at, n):
    offset, value = pe.va2off(at), 2166136261
    for byte in pe.d[offset:offset + n]:
        value = ((value ^ byte) * 16777619) & 0xffffffff
    return value

if __name__ == '__main__':
    if len(sys.argv) < 2: sys.exit(__doc__)
    pe = PE(EXE)
    for part in sys.argv[1:]:
        at, n = (int(v, 0) for v in part.split(':'))
        print(f'    {{0x{at:X},0x{n:X},0x{fingerprint(pe, at, n):08X}u}},')
