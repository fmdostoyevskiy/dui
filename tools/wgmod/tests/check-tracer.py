"""Run the game's own sight walk (0xAEDCB0) and smoke list (0xA7F590) beside src/modules/los/los_tracer.h over made-up maps and
compare what they say a ray passes through, bit for bit: zone triangles of every type in the game's lookup grid,
overlaps, smoke circles, canopies over uneven ground, long and short rays. Heights come from the cached world on
both sides, so the only thing not compared here is the terrain ray.
Needs the unicorn emulator; without it only says so."""
import ctypes
import math
import random
import struct
import subprocess
import sys
from pathlib import Path

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root.parent / 're'))
from pe import PE, EXE

try:
    from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE
    from unicorn.x86_const import UC_X86_REG_ECX, UC_X86_REG_EAX, UC_X86_REG_ESP, UC_X86_REG_EIP, UC_X86_REG_FPCW, UC_X86_REG_MXCSR
except ImportError:
    print("tracer: unicorn is not installed; the game's own sight walk was not run (pip install unicorn)")
    sys.exit()

library = root / 'build/test-tracer.so'
subprocess.run(['clang', '-O2', '-shared', '-fPIC', '-ffreestanding', '-fno-strict-aliasing', '-ffp-contract=off', '-Wall', '-Wextra',
                '-Wno-unused-function', str(root / 'tests/tracer-host.c'), '-o', str(library)], check=True)
ours = ctypes.CDLL(str(library))
ours.host_height.restype = ctypes.c_float
ours.host_height.argtypes = [ctypes.c_float, ctypes.c_float]
ours.host_canopy.argtypes = [ctypes.c_uint, ctypes.c_float]

pe = PE(EXE)
f32 = lambda *v: struct.pack(f'<{len(v)}f', *v)
u32 = lambda *v: struct.pack(f'<{len(v)}I', *v)
single = lambda v: struct.unpack('<f', struct.pack('<f', v))[0]
WORLD, HEAP, STACK, STOP = 0x30000000, 0x38000000, 0x40000000, 0x50000000

uc = Uc(UC_ARCH_X86, UC_MODE_32)
uc.mem_map(0x400000, 0x1E70000)
for name, va, vsize, offset, size in pe.secs:
    uc.mem_write(va, pe.d[offset:offset + min(size, 0x400000 + 0x1E70000 - va)])
for base, size in ((WORLD, 0x4000000), (HEAP, 0x2000000), (STACK, 0x100000), (STOP, 0x1000), (0, 0x1000)):
    uc.mem_map(base, size)
uc.reg_write(UC_X86_REG_FPCW, 0x27F); uc.reg_write(UC_X86_REG_MXCSR, 0x1F80)   # as Windows starts a thread

# floor() is an import: round down with the FPU.
uc.mem_write(0x1808A7E, bytes.fromhex('dd442404 83ec08 d93c24 8b0424 25fff30000 0d00040000 89442404 d96c2404 d9fc d92c24 83c408 c3'))
ZONES, FLOOR_ROOT, SCENE, FLOOR, TABLE, TYPES, SMOKE, DESCRIPTORS = (WORLD + 0x1000 * i for i in range(8))
BULK = WORLD + 0x10000
HEIGHTS = STOP + 0x100   # the floor's virtual +58, answered below
uc.mem_write(0x2026E74, u32(ZONES)); uc.mem_write(0x201D318, u32(FLOOR_ROOT)); uc.mem_write(0x2026174, u32(TYPES))
uc.mem_write(0x20266C0, u32(SMOKE))
uc.mem_write(FLOOR_ROOT + 0x1C, u32(SCENE)); uc.mem_write(SCENE + 0x2C, u32(FLOOR))
uc.mem_write(FLOOR, u32(TABLE)); uc.mem_write(TABLE + 0x58, u32(HEIGHTS))
MASK = 0xFFFFFFFF
uc.mem_write(TYPES + 0xCC, u32(MASK))

# The engine's allocators, from a bump heap: (address, bytes of arguments it drops, which argument is the size or None).
heap = [HEAP]
ALLOC = {0x52AF20: (8, 1), 0x528BC0: (0, 2), 0x528B40: (0, None), 0x52B230: (4, None), 0x52B2D0: (0, None)}

def leave(sp, drop):
    back = struct.unpack('<I', uc.mem_read(sp, 4))[0]
    uc.reg_write(UC_X86_REG_ESP, sp + 4 + drop); uc.reg_write(UC_X86_REG_EIP, back)

def on_alloc(uc, address, size, _):
    if address not in ALLOC: return
    drop, which = ALLOC[address]
    sp = uc.reg_read(UC_X86_REG_ESP)
    if which:
        n = struct.unpack('<I', uc.mem_read(sp + 4 * which, 4))[0]
        assert n < 0x200000, hex(n)
        uc.reg_write(UC_X86_REG_EAX, heap[0]); heap[0] += (n + 31) & ~15
    leave(sp, drop)

def on_copy(uc, address, size, _):
    if address not in (0x1808988, 0x180898E): return
    sp = uc.reg_read(UC_X86_REG_ESP)
    to, source, n = struct.unpack('<3I', uc.mem_read(sp + 4, 12))
    uc.mem_write(to, bytes(uc.mem_read(source, n)))
    uc.reg_write(UC_X86_REG_EAX, to); leave(sp, 0)

def on_type(uc, address, size, _):   # AB06F0: a type's descriptor
    if address != 0xAB06F0: return
    sp = uc.reg_read(UC_X86_REG_ESP)
    kind = struct.unpack('<I', uc.mem_read(sp + 4, 4))[0]
    uc.reg_write(UC_X86_REG_EAX, DESCRIPTORS + kind.bit_length() * 0x60); leave(sp, 4)

asked = [0]
def on_heights(uc, address, size, _):   # the batch: points at +4, their number at +C; XY in, Z out
    if address != HEIGHTS: return
    sp = uc.reg_read(UC_X86_REG_ESP)
    batch = struct.unpack('<I', uc.mem_read(sp + 4, 4))[0]
    data, _, count = struct.unpack('<3I', uc.mem_read(batch + 4, 12))
    for i in range(count):
        x, y = struct.unpack('<2f', uc.mem_read(data + 12 * i, 8))
        uc.mem_write(data + 12 * i + 8, f32(ours.host_height(x, y)))
    asked[0] += count
    leave(sp, 8)

uc.hook_add(UC_HOOK_CODE, on_alloc, begin=0x528000, end=0x52C000)
uc.hook_add(UC_HOOK_CODE, on_copy, begin=0x1808988, end=0x180898E)
uc.hook_add(UC_HOOK_CODE, on_type, begin=0xAB06F0, end=0xAB06F0)
uc.hook_add(UC_HOOK_CODE, on_heights, begin=HEIGHTS, end=HEIGHTS)

def call(at, args=b'', ecx=0, drops=0):
    sp = STACK + 0xF0000
    uc.mem_write(sp, u32(STOP) + args)
    uc.reg_write(UC_X86_REG_ESP, sp); uc.reg_write(UC_X86_REG_ECX, ecx)
    uc.emu_start(at, STOP, count=50000000)
    assert uc.reg_read(UC_X86_REG_EIP) == STOP, f'{at:#x} did not return'
    assert uc.reg_read(UC_X86_REG_ESP) == sp + 4 + drops, f'{at:#x} takes other arguments'
    return uc.reg_read(UC_X86_REG_EAX)

# Constants the game sets up when it starts: the empty mark and hash seed of the walk's table of zones met.
for start in (0x4C3DB0, 0x4C3DC0): call(start)
assert uc.mem_read(0x2048480, 16) == b'\xff' * 16

# Every type's rank, among them the ones no map may use.
for bit in range(32):
    assert call(0xF6CA10, u32(1 << bit)) & 0xFF == ours.host_rank(1 << bit), f'rank of type {1 << bit:#x}'

random.seed(131544)
# The sort by start, with many equal ones: 16-byte entries of start, end, a number and type.
for n in list(range(2, 60)) + [random.randrange(60, 900) for _ in range(60)]:
    starts = [single(random.choice([random.uniform(0, 1e5), random.randrange(1, 9), float(n - i)])) for i in range(n)]
    uc.mem_write(BULK, b''.join(f32(v, 0) + u32(0, i) for i, v in enumerate(starts)))
    call(0xF66CD0, u32(BULK, BULK + 16 * n, 0))
    theirs = [e[3] for e in struct.iter_unpack('<2f2I', uc.mem_read(BULK, 16 * n))]
    mine = ctypes.create_string_buffer(b''.join(f32(v, 0) + u32(i) for i, v in enumerate(starts)), 12 * n)
    ours.host_sort(mine, n)
    assert theirs == [e[2] for e in struct.iter_unpack('<2fI', mine.raw)], f'{n} intervals sort in another order'

CANOPY = {1 << b: single(random.choice([0, 130, 260, 400, 650, 900])) for b in range(32)}
for kind, height in CANOPY.items():
    uc.mem_write(DESCRIPTORS + kind.bit_length() * 0x60 + 0x48, f32(height)); ours.host_canopy(kind, height)

array = lambda kind, v: (kind * max(1, len(v)))(*v)

def make_map(size, triangles, types, smoke, hills):
    """triangles: corner triples; the grid is 64x64 cells, each listing the triangles whose box touches it."""
    side, low = 64, -size / 2
    grid = [single(low), single(low), single(size / side), single(size / side)]
    grid += [single(1 / grid[2]), single(1 / grid[3])]
    cells = [[] for _ in range(side * side)]
    corners = []
    for i, t in enumerate(triangles):
        t = [(single(x), single(y)) for x, y in t]; corners.append(t)
        span = lambda k: [min(side - 1, max(0, math.floor((f(p[k] for p in t) - low) * side / size))) for f in (min, max)]
        (x0, x1), (y0, y1) = span(0), span(1)
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1): cells[y * side + x].append(i)
    at = BULK
    def put(data):
        nonlocal at
        here = at; uc.mem_write(at, data); at += (len(data) + 31) & ~15
        assert at < WORLD + 0x4000000
        return here
    count = len(corners)
    flat = [v for t in corners for p in t for v in p]
    vertices, index, kinds = put(f32(*flat)), put(u32(*range(3 * count))), put(u32(*types))
    cell_at = [put(u32(0) * 6 + u32(put(u32(*c)), len(c))) if c else 0 for c in cells]
    table = put(u32(*cell_at))
    engine = bytearray(0x68)
    struct.pack_into('<4f', engine, 0, low, low, -low, -low)
    struct.pack_into('<2I', engine, 0x18, index, count); struct.pack_into('<I', engine, 0x28, kinds)
    struct.pack_into('<I', engine, 0x38, vertices)
    struct.pack_into('<2I4f', engine, 0x40, side, side, *grid[2:]); struct.pack_into('<I', engine, 0x60, table)
    uc.mem_write(ZONES, u32(0x19DEC00) + bytes(0x18) + u32(put(u32(MASK) + bytes(engine)), 1))
    start, listed = [0], []
    for c in cells: listed += c; start.append(len(listed))
    ours.host_zones(array(ctypes.c_float, grid), side, side, count, array(ctypes.c_float, flat), array(ctypes.c_uint, types),
                    array(ctypes.c_uint, start), array(ctypes.c_uint, listed))
    # The ground, a lattice of triangles past the map's far edges; the engine's box for clamping is the same.
    step = 2048
    across = int(size // step) + 2
    z = [abs(hills * (2 + math.sin(x * 1.37) + math.cos(y * .93) + random.random() * .3)) for y in range(across) for x in range(across)]
    lo, hi = array(ctypes.c_float, [low, low]), array(ctypes.c_float, [-low, -low])
    ours.host_ground(lo, hi, across, across, ctypes.c_float(step), array(ctypes.c_float, z))
    uc.mem_write(FLOOR + 0x20, f32(low, low, -1e6, 0, -low, -low, 1e6, 0))
    circles = [[single(v) for v in c[:3]] for c in smoke]
    # Every other entry of the game's list is unused.
    entries = b''.join(u32(1) + f32(*c) + u32(0) + f32(*c) for c in circles)
    smoke_types = [t for c in smoke for t in (c[3], 2)]
    uc.mem_write(SMOKE + 8, bytes(0x14)); uc.mem_write(SMOKE + 0x14, u32(put(entries), 2 * len(circles)))
    uc.mem_write(SMOKE + 0x128, u32(put(u32(*smoke_types))))
    ours.host_obstacles(len(circles), array(ctypes.c_float, [v for c in circles for v in c]), array(ctypes.c_uint, [c[3] for c in smoke]))

SCRATCH, CELLS, RUNS, FROM, TO = (STACK + 0x1000 * i for i in range(1, 6))
def vector(at, capacity): uc.mem_write(at + capacity, u32(0, 0, at, 0))

def game_walk(eye, to, relief):
    heap[0] = HEAP
    for at in (SCRATCH, CELLS, RUNS): uc.mem_write(at, bytes(0x400))
    uc.mem_write(CELLS + 0x8C, u32(CELLS + 4))
    for at, capacity in ((SCRATCH, 0x80), (SCRATCH + 0x90, 0x40), (SCRATCH + 0xE0, 0x80), (SCRATCH + 0x170, 0x180), (RUNS, 0x80)):
        vector(at, capacity)
    uc.mem_write(FROM, f32(*eye) + bytes(4)); uc.mem_write(TO, f32(*to) + bytes(4))
    call(0xA7F590, u32(CELLS, FROM, TO), SMOKE, 12)
    call(0xAEDCB0, u32(SCRATCH, FROM, TO, RUNS, relief, 1, 0, 2, 0, CELLS))
    data, count = struct.unpack('<2I', uc.mem_read(RUNS + 0x88, 8))
    return bytes(uc.mem_read(data, 8 * count))

out = ctypes.create_string_buffer(0x8000)
met = ctypes.c_uint()
def our_walk(eye, to, relief):
    n = ours.host_walk(array(ctypes.c_float, eye), array(ctypes.c_float, to), relief, out, ctypes.byref(met))
    assert n >= 0
    return out.raw[:8 * n]

def compare(eye, to, relief):
    eye, to = [single(v) for v in eye], [single(v) for v in to]
    if eye == to or (eye[:2] == to[:2] and not relief): return 0, 0   # one point: los_ground_trace answers before the walk
    theirs, mine = game_walk(eye, to, relief), our_walk(eye, to, relief)
    if theirs != mine:
        show = lambda b: ' '.join(f'{l:.3f}:{t:#x}' for l, t in struct.iter_unpack('<fI', b))
        raise SystemExit(f'the walk differs from the game\'s, relief={relief}\n eye {eye}\n to  {to}\n game   {show(theirs)}\n tracer {show(mine)}')
    return len(theirs) // 8, met.value

SIZE = 400000.0
def anywhere(margin=1.0): return [random.uniform(-SIZE / 2, SIZE / 2) * margin for _ in range(2)]
def blob(x, y, r, n):   # a fan around a centre: a wood or a town, wound as the game's triangles are
    ring = [(x + r * random.uniform(.6, 1.2) * math.cos(2 * math.pi * k / n), y - r * random.uniform(.6, 1.2) * math.sin(2 * math.pi * k / n)) for k in range(n)]
    return [((x, y), ring[k], ring[(k + 1) % n]) for k in range(n)]

rays = stretches = zones = most = 0
for round_ in range(6):
    triangles, types = [], []
    for _ in range((20, 150, 400, 400, 900, 0)[round_]):
        x, y = anywhere()
        part = blob(x, y, random.choice([300, 1500, 6000, 25000]), random.choice([3, 5, 9]))
        if random.random() < .1: part = [t[::-1] for t in part]   # wound the other way
        # Few types at first, so that neighbours merge; all of them later. Blobs share centres and edges.
        kind = 1 << (random.randrange(32) if round_ > 2 else random.choice([1, 2, 9]))
        for k in range(random.choice([1, 1, 2])):
            triangles += part; types += [kind if k == 0 else 1 << random.randrange(1, 31)] * len(part)
    smoke = [(*anywhere(), random.choice([800, 3000, 12000]), 1 << random.choice([5, 12, 20])) for _ in range((0, 5, 30, 60, 60, 20)[round_])]
    make_map(SIZE, triangles, types, smoke, (0, 200, 900, 900, 2500, 300)[round_])
    centres = [t[0] for t in triangles] + [c[:2] for c in smoke] or [(0, 0)]
    for i in range(160):
        a = list(random.choice(centres)) if i % 4 == 1 else anywhere(1.05)
        reach = random.choice([900, 20000, 51000, 53000, 260000])
        angle = random.uniform(0, 2 * math.pi)
        b = [a[0] + reach * math.cos(angle), a[1] + reach * math.sin(angle)]
        if i % 8 == 2: b[0] = a[0]                 # along the grid's lines
        if i % 8 == 3: b[1] = a[1]
        if i % 8 == 5: b = list(random.choice(centres))
        if i % 40 == 7: b = list(a)                # straight down
        eye = a + [ours.host_height(*a) + random.choice([520, 520, 3000])]
        to = b + [ours.host_height(*b) + 520 + (i % 40 == 7)]
        n, m = compare(eye, to, int(i % 5 != 0))
        rays += 1; stretches += n; zones += m; most = max(most, m)
assert asked[0] > 1000 and most > 40 and stretches > 3 * rays
print(f"tracer: {rays} rays pass through the same {stretches} stretches as in the game's own walk, bit for bit (up to {most} zones on one)")
