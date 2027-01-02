"""Run the game's own loading of terrain pages (0x690560, 0x68FB10, 0x68F510) on a real map as src/modules/los/los_world_load.h calls
it, and compare the triangles with those ../re/terrain_mesh.py reads from the map's file. Only inflating is done here.
Needs the unicorn emulator and the game's maps; without them only says so."""
import struct
import sys
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 're'))
from pe import PE, EXE
import terrain_mesh as mesh

try:
    from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE
    from unicorn.x86_const import UC_X86_REG_ECX, UC_X86_REG_EAX, UC_X86_REG_ESP, UC_X86_REG_EIP, UC_X86_REG_FPCW, UC_X86_REG_MXCSR
except ImportError:
    print("pages: unicorn is not installed; the game's own page loading was not run (pip install unicorn)")
    sys.exit()
MAP = Path(EXE).parent / 'Maps/WarGame/PC/_2x3_Gangjin_v11.dat'
if not MAP.exists():
    print('pages: no map package to read')
    sys.exit()

u32 = lambda *v: struct.pack(f'<{len(v)}I', *v)
TREE, BLOB, HEAP, STACK, STOP = 0x30000000, 0x31000000, 0x38000000, 0x40000000, 0x50000000
pe = PE(EXE)

def emulator():
    uc = Uc(UC_ARCH_X86, UC_MODE_32)
    uc.mem_map(0x400000, 0x1E70000)
    for name, va, vsize, offset, size in pe.secs:
        uc.mem_write(va, pe.d[offset:offset + min(size, 0x400000 + 0x1E70000 - va)])
    for base, size in ((TREE, 0x10000), (BLOB, 0x1000000), (HEAP, 0x6000000), (STACK, 0x200000), (STOP, 0x1000), (0, 0x10000)):
        uc.mem_map(base, size)
    uc.reg_write(UC_X86_REG_FPCW, 0x27F); uc.reg_write(UC_X86_REG_MXCSR, 0x1F80)
    read = lambda at, n=1: struct.unpack(f'<{n}I', uc.mem_read(at, 4 * n))
    heap = [HEAP]
    def room(n):
        at = heap[0]; heap[0] += (n + 31) & ~15
        return at
    def inflate(a):
        source, n, to, size = a
        out = zlib.decompressobj().decompress(bytes(uc.mem_read(source, n)))
        assert len(out) == size
        uc.mem_write(to, out)
        return size
    def copy(a): uc.mem_write(a[0], bytes(uc.mem_read(a[1], a[2]))); return a[0]
    def fill(a): uc.mem_write(a[0], bytes([a[1] & 255]) * a[2]); return a[0]
    # Allocators, locks, the inflater and memcpy: number of arguments, bytes the callee drops, what it does.
    stubs = {0x528A20: (1, 0, lambda a: room(a[0])), 0x528BC0: (2, 0, lambda a: room(a[1])), 0x52AF20: (2, 8, lambda a: room(a[0])),
             0x524DB0: (0, 0, lambda a: room(0x40)), 0x523340: (1, 4, None), 0x528B40: (0, 0, None), 0x52B230: (1, 4, None),
             0x52B2D0: (0, 0, None), 0x52A780: (1, 4, None), 0x52A820: (0, 0, None), 0x505C20: (4, 16, inflate),
             0x4F7910: (0, 0, lambda a: uc.reg_read(UC_X86_REG_ECX)),
             0x1808988: (3, 0, copy), 0x180898E: (3, 0, copy), 0x1808994: (3, 0, fill)}
    def stub(uc, address, size, _):
        n, drop, action = stubs[address]
        sp = uc.reg_read(UC_X86_REG_ESP)
        back, *arguments = read(sp, n + 1)
        if action: uc.reg_write(UC_X86_REG_EAX, action(arguments))
        uc.reg_write(UC_X86_REG_EIP, back); uc.reg_write(UC_X86_REG_ESP, sp + 4 + drop)
    for at in stubs: uc.hook_add(UC_HOOK_CODE, stub, begin=at, end=at)
    def call(at, arguments, ecx, drops):
        sp = STACK + 0x1F0000
        uc.mem_write(sp, u32(STOP, *arguments)); uc.reg_write(UC_X86_REG_ESP, sp); uc.reg_write(UC_X86_REG_ECX, ecx)
        uc.emu_start(at, STOP, count=200000000)
        assert uc.reg_read(UC_X86_REG_EIP) == STOP and uc.reg_read(UC_X86_REG_ESP) == sp + 4 + drops, f'{at:#x} takes other arguments'
    return uc, read, room, call

checked = 0
with open(MAP, 'rb') as package:
    for name, offset, length in mesh.walk(str(MAP)):
        if not name.endswith(('occlusioninfo_terrainonly.kdt', 'occlusioninfo_objectsonly.kdt')): continue
        package.seek(offset); data = package.read(length)
        properties = mesh.props(data)
        at, size = properties[-1][1]
        blob = data[at:at + size]
        numbers = [v for _, v in properties if isinstance(v, int)]
        # In the file's order: main node, index lists, index buffer, nodes; then the tables of nodes, vertices, indices, lists.
        main, lists, indices, nodes, node_table, vertex_table, index_table, list_table = numbers[1:9]
        pages = numbers[-1]
        # What the loader counts pages by, from the same fields.
        assert (indices - vertex_table) // 4 == (lists - index_table) // 4 == pages
        uc, read, room, call = emulator()
        cache, handle = TREE + 0x158, STACK + 0x100
        uc.mem_write(BLOB, blob); uc.mem_write(TREE + 0x18, u32(BLOB)); uc.mem_write(TREE + 0xD8, u32(lists))
        uc.mem_write(TREE + 0xE4, u32(indices, nodes, node_table, vertex_table, index_table, list_table)); uc.mem_write(TREE + 0x145, b'\1')
        uc.mem_write(cache, u32(TREE)); uc.mem_write(cache + 0x24, u32(room(4 * pages), pages))
        for page in range(0, pages, 9):
            uc.mem_write(handle, bytes(0x24)); uc.mem_write(handle + 8, u32(0xFFFFFFFF))
            call(0x690560, (page, handle, 0), cache, 12)
            call(0x68FB10, (handle,), cache, 4)
            _, _, _, page_object, vertices, index, narrow, _, _ = read(handle, 9)
            count, byte_count = read(read(page_object + 4)[0])[0], read(read(page_object + 8)[0])[0]
            here = indices + struct.unpack_from('<I', blob, index_table + 4 * page)[0]
            n = struct.unpack_from('<I', blob, here)[0]
            assert byte_count == n * (2 if narrow else 4)
            got = struct.unpack(f'<{n}{"H" if narrow else "I"}', uc.mem_read(index, byte_count))
            raw = struct.unpack(f'<{5 * count}H', uc.mem_read(vertices, 10 * count))
            assert list(got) == mesh.indices(blob, here)
            assert [raw[5 * i + 2:5 * i + 5] for i in range(count)] == [tuple(v) for v in mesh.vertices(blob, struct.unpack_from('<I', blob, vertex_table + 4 * page)[0])]
            assert read(page_object + 0x28)[0] == 1
            call(0x68F510, (), handle + 4, 0)
            assert read(page_object + 0x28)[0] == 0
            checked += n // 3
assert checked > 10000
print(f"pages: the game's own loading gives the same {checked} terrain triangles as the map's file")
