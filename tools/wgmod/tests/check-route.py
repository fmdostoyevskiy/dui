"""Ask the game's own path finder (0xB48700) the question src/modules/orders/incoming.h asks, over a small made-up map, and watch every
store it makes: the route must come out as expected, and nothing but the stack, the heap and the answer may be written.
Needs the unicorn emulator; without it only says so."""
import struct
import sys
from pathlib import Path

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root.parent / 're'))
from pe import PE, EXE

try:
    from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE, UC_HOOK_MEM_WRITE
    from unicorn.x86_const import UC_X86_REG_ECX, UC_X86_REG_EAX, UC_X86_REG_ESP, UC_X86_REG_EIP, UC_X86_REG_FPCW, UC_X86_REG_MXCSR
except ImportError:
    print("route: unicorn is not installed; the game's own path finder was not run (pip install unicorn)")
    sys.exit()

pe = PE(EXE)
f32 = lambda *v: struct.pack(f'<{len(v)}f', *v)
u32 = lambda *v: struct.pack(f'<{len(v)}I', *v)
WORLD, HEAP, STACK, STOP, ANSWER = 0x30000000, 0x31000000, 0x40000000, 0x50000000, 0x32000000

uc = Uc(UC_ARCH_X86, UC_MODE_32)
uc.mem_map(0x400000, 0x1E70000)
for name, va, vsize, offset, size in pe.secs:
    uc.mem_write(va, pe.d[offset:offset + min(size, 0x400000 + 0x1E70000 - va)])
for base, size in ((WORLD, 0x10000), (HEAP, 0x400000), (STACK, 0x40000), (STOP, 0x1000), (ANSWER, 0x1000), (0, 0x1000)):
    uc.mem_map(base, size)

uc.reg_write(UC_X86_REG_FPCW, 0x27F); uc.reg_write(UC_X86_REG_MXCSR, 0x1F80)   # as Windows starts a thread

# The map, as the game's: overlapping circles of open ground, each linked to the ones it touches. They go from S up round
# D, far to the side, and down again to G; there is no ground between S and G but a road, which starts and ends at the
# foot of either slope. Nodes: XY, radius, the first of their links, and for open ground, which comes first, the first of
# the road points on it, for a road point the circle it is on; flags.
def chain(a, b, apart):
    n = int(((b[0] - a[0]) ** 2 + (b[1] - a[1]) ** 2) ** .5 / apart)
    return [(a[0] + (b[0] - a[0]) * k / n, a[1] + (b[1] - a[1]) * k / n) for k in range(n)]
D = (3000, 6000)
up = chain((0, 0), D, 450)
ground = up + chain(D, (6000, 0), 450) + [(6000, 0)]
street = chain((300, 0), (5700, 0), 450) + [(5700, 0)]
ground.append((-9e4, -9e4))   # nowhere: the last circle's lists would end where the first road point's data starts
COUNTRY, COUNT = len(ground), len(ground) + len(street)
LAST = COUNTRY - 2
first, second, nodes = [], [], b''
for k, (x, y) in enumerate(ground + street):
    onto = {0: [COUNTRY], LAST: [COUNT - 1]}.get(k, [])                           # a circle: the road points on it
    link = [m for m in (k - 1, k + 1) if (0 <= m <= LAST if k <= LAST else COUNTRY <= m < COUNT)] if k != COUNTRY - 1 else []
    under = {COUNTRY: 0, COUNT - 1: LAST}.get(k, 0xFFFF)                          # a road point: the circle it is on
    nodes += f32(x, y, 400) + u32(len(first)) + struct.pack('<HHI', len(second) if k < COUNTRY else under, 0, 0)
    first += link; second += onto
nodes += f32(0, 0, 0) + u32(len(first), 0, 0)
u16 = lambda v: struct.pack(f'<{len(v)}H', *v)
tree = struct.pack('<H', 2 * (COUNTRY - 1)) + u16(range(COUNTRY - 1))   # the search tree: a single leaf
body, at = b'', {}
for part, data in (('nodes', nodes), ('first', u16(first)), ('second', u16(second)), ('tree', tree)):
    body += b'\0' * (-len(body) % 16)
    at[part] = 0x40 + len(body)
    body += data
GRAPH, GRAPHS, ROADS, IA, FINDER = (WORLD + 0x1000 * i for i in range(1, 6))
header = bytearray(0x40)
struct.pack_into('<HH4I', header, 0xC, COUNT, COUNTRY, at['nodes'], at['first'], at['second'], at['tree'])
uc.mem_write(GRAPH, bytes(header) + body)
uc.mem_write(GRAPHS, u32(0) + f32(-1e5, -1e5, 1e5, 1e5) + u32(ROADS) + u32(*[GRAPH] * 5))   # [IA+28]: bounds, roads, five graphs
uc.mem_write(FINDER, u32(0x19A006C))
# The road network, which gives a stretch its number: per point how many stretches and where their list starts, the lists,
# and each stretch's two ends. Its data comes from a virtual +24 of the resource at +14.
STREET = len(street)
table = lists = b''
for k in range(STREET):
    of = [e for e in (k - 1, k) if 0 <= e < STREET - 1]
    table += u32(len(of) | len(lists) // 2 << 8, 0, 0); lists += u16(of)
ends = b''.join(u16((k, k + 1, 0)) for k in range(STREET - 1))
DATA, RESOURCE, CODE = ROADS + 0x100, ROADS + 0x40, ROADS + 0x80
uc.mem_write(ROADS, u32(1, 0, len(table), len(table) + len(ends), 0, RESOURCE))
uc.mem_write(RESOURCE, u32(RESOURCE + 0x10 - 0x24)); uc.mem_write(RESOURCE + 0x10, u32(CODE))
uc.mem_write(CODE, b'\xb8' + u32(DATA) + b'\xc3'); uc.mem_write(DATA, table + ends + lists)
uc.mem_write(IA + 0x28, u32(GRAPHS, FINDER))
uc.mem_write(0x201D31C, u32(IA))

# The engine's allocators, from a bump heap: (address, bytes of arguments it drops, which argument is the size or None).
heap = [HEAP]
ALLOC = {0x52AF20: (8, 1), 0x528BC0: (0, 2), 0x528B40: (0, None), 0x52B230: (4, None), 0x52B2D0: (0, None)}
stray = set()

def on_code(uc, address, size, _):
    if address not in ALLOC: return
    drop, which = ALLOC[address]
    sp = uc.reg_read(UC_X86_REG_ESP)
    back = struct.unpack('<I', uc.mem_read(sp, 4))[0]
    if which:
        n = struct.unpack('<I', uc.mem_read(sp + 4 * which, 4))[0]
        assert n < 0x100000, hex(n)
        uc.reg_write(UC_X86_REG_EAX, heap[0]); heap[0] += (n + 31) & ~15
    uc.reg_write(UC_X86_REG_ESP, sp + 4 + drop); uc.reg_write(UC_X86_REG_EIP, back)

def on_write(uc, access, address, size, value, _):
    ours = STACK <= address < STACK + 0x40000 or HEAP <= address < HEAP + 0x400000 or \
        ANSWER <= address < ANSWER + 0x98 or address < 4      # fs:[0], the thread's exception chain
    if not ours: stray.add((uc.reg_read(UC_X86_REG_EIP), address))

# memmove and memcpy are imports: jmp [import] thunks.
COPY = (0x1808988, 0x180898E)

def on_copy(uc, address, size, _):
    if address not in COPY: return
    sp = uc.reg_read(UC_X86_REG_ESP)
    back, to, source, n = struct.unpack('<4I', uc.mem_read(sp, 16))
    assert n < 0x100000 and (HEAP <= to < HEAP + 0x400000 or STACK <= to < STACK + 0x40000 or ANSWER <= to < ANSWER + 0x98), hex(to)
    uc.mem_write(to, bytes(uc.mem_read(source, n)))
    uc.reg_write(UC_X86_REG_EAX, to); uc.reg_write(UC_X86_REG_ESP, sp + 4); uc.reg_write(UC_X86_REG_EIP, back)

uc.hook_add(UC_HOOK_CODE, on_code, begin=0x528000, end=0x52C000)
uc.hook_add(UC_HOOK_CODE, on_copy, begin=0x1808900, end=0x1808C00)
uc.hook_add(UC_HOOK_MEM_WRITE, on_write)

def call(at, args=b'', ecx=0):
    sp = STACK + 0x38000
    uc.mem_write(sp, u32(STOP) + args)
    uc.reg_write(UC_X86_REG_ESP, sp); uc.reg_write(UC_X86_REG_ECX, ecx)
    uc.emu_start(at, STOP, count=3000000)
    assert uc.reg_read(UC_X86_REG_EIP) == STOP, f'{at:#x} did not return'
    assert uc.reg_read(UC_X86_REG_ESP) == sp + 4 + len(args), f'{at:#x} takes other arguments'
    return uc.reg_read(UC_X86_REG_EAX) & 0xFF

def route(start, goal, by_road, weight=3.0):
    """incoming.h's in_question, in_open, in_find and in_close."""
    place = lambda p: f32(*p) + bytes((0xFF, 3)) + u16([0xFFFF])
    question = place(start) + place(goal) + u32(0, 0, 0) + f32(weight, 90) + u32(2 if by_road else 1, 0, 0, 0, 0)
    assert len(question) == 0x40
    uc.mem_write(STACK + 0x100, question); uc.mem_write(ANSWER, b'\xAA' * 0x98)
    call(0xB42950, ecx=ANSWER)
    found = call(0xB48700, u32(STACK + 0x100, ANSWER), FINDER)
    data, count = struct.unpack('<2I', uc.mem_read(ANSWER + 0x90, 8))
    corners = [struct.unpack('<2f', uc.mem_read(data, 8))] if count else []
    corners += [struct.unpack('<2f', uc.mem_read(data + 0x20 * i + 0xC, 8)) for i in range(count)]
    call(0xB42C90, ecx=ANSWER)
    return found, corners

graph_before = bytes(uc.mem_read(WORLD, 0x10000))
S, G = (10, 20), (5990, -20)
found, country = route(S, G, False)
assert found and country[0] == S and country[-1] == G, country
assert max(y for _, y in country) > 5000, ('across country the way leads round by D', country)
found, fast = route(S, G, True)
assert found and fast[0] == S and fast[-1] == G, fast
assert max(y for _, y in fast) < 1000 and any(abs(x - 3000) < 600 for x, _ in fast), ('the road is the short cut', fast)
assert route(S, G, False) == (found, country), 'the same question has the same answer, whatever was asked in between'
assert bytes(uc.mem_read(WORLD, 0x10000)) == graph_before
assert not stray, 'writes outside the stack, the heap and the answer: ' + ', '.join(f'{p:#x} -> {a:#x}' for p, a in sorted(stray)[:8])
print(f'route: the game\'s path finder answers as asked ({len(country)} corners across country, {len(fast)} by road) and writes to nothing but its caller')
