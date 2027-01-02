"""Lint for raw reads through pointers that came out of simulation memory.

The game's simulation frees and recycles its objects on another thread, so a pointer loaded from one sim object
may be garbage by the time it is followed. Every hop must be proved mapped (mapped_ptr / readable / probe_copy)
before the pointer is dereferenced, and the probe must cover the bytes read.

What it does, per function body (a text-order pass, not a flow analysis):
  * A local pointer variable becomes TAINTED when it is assigned something read out of memory: a deref cast to a
    pointer type or cast to a pointer afterwards (`(const u8 *)*(const u32 *)(m+0x20)`, `*(u8 *const *)(p+4)`,
    `((const u32 *)vt)[i]`), or the result of a call in SIM_CALLS (proxy / unit map lookups).
  * mapped_ptr(v,n), readable(v,n), probe_readable(v,n) and probe_copy(buf,v,n) make v CHECKED for n bytes;
    probe_copy(buf,...) also makes `buf` a private copy, whose reads are always fine.
  * Dereferencing a tainted v (`*(T *)(v+off)`, `*(T *)v`, `v[i]`, `v->f`) is reported as UNCHECKED; reading
    past the probed size is reported as PAST.
  * heap_ptr(v) is an address-range test only, so it does not clear taint.

Parameters are trusted (their callers are linted where they read), as are globals the game's own code keeps
valid. A deliberate exception takes a trailing `/* lint: ok <reason> */` comment on the line of the read.
A comment on the line that loads a pointer clears it, for pointers into memory we own or that the game hands a hook
on its own thread. UI_OWNED files are out of scope for that reason.

usage: lint-sim-reads.py [--selftest] [--list]   (no argument: fail on any finding)
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / 'src'

# Functions whose result is a pointer into sim-owned objects, and how many bytes they proved mapped before
# returning it (0: none, the caller must probe).
SIM_CALLS = {'ProxyModule': 0, 'UnitMapFind': 0, 'sim_module': 12, 'module_of': 0, 'module_slot': 0,
             'owned_module': 12, 'module_view': 'arg 2', 'ui_module': 'arg 3',   # the argument (from 0) with the size
             'uo_object': 0x24, 'uo_owner': 0x24}
CHECKS = {'mapped_ptr': (0, 1), 'readable': (0, 1), 'probe_readable': (0, 1)}   # name: (pointer arg, size arg)
# Files whose objects are the game's own UI or label objects: each is handed to our hook by the game on the thread
# that owns it, for the length of that call, so there is no other thread to free it. (The sim chains they do read
# sit behind readable()/mapped_ptr and are covered by the guards.) The sim-facing readers stay in scope.
UI_OWNED = {'draw.h', 'labels.h', 'rail.h', 'panel.h', 'airport.h', 'income.h', 'weapon_icons.h', 'selection.h', 'settings.h'}
SKIP_FILES = UI_OWNED | {'panel_font.h', 'pointers.h', 'fault_guard.h', 'crash_log.h', 'runtime.h', 'game_api.h', 'patch.h',
              'version_proxy.h', 'kernel32.def', 'version.def',
              'dui.rc', 'loader.rc', 'loader.c'}

TYPE_SIZE = {'u8': 1, 'char': 1, 'bool': 1, 'u16': 2, 'short': 2, 'int': 4, 'u32': 4, 'float': 4, 'void': 4,
             'double': 8, 'f32': 4, 'f64': 8, 'i32': 4, 'i16': 2, 'i8': 1}


def strip(text):
    """Blank comments and string literals but keep offsets and newlines; remember `lint: ok` lines."""
    ok = set()
    out = []
    i, line = 0, 1
    n = len(text)
    while i < n:
        c = text[i]
        if text.startswith('/*', i):
            j = text.find('*/', i + 2)
            j = n if j < 0 else j + 2
            body = text[i:j]
            if 'lint: ok' in body:
                for k in range(body.count('\n') + 1):
                    ok.add(line + k)
            out.append(re.sub(r'[^\n]', ' ', body)); line += body.count('\n'); i = j
        elif text.startswith('//', i):
            j = text.find('\n', i)
            j = n if j < 0 else j
            if 'lint: ok' in text[i:j]:
                ok.add(line)
            out.append(' ' * (j - i)); i = j
        elif c in '"\'':
            j = i + 1
            while j < n and text[j] != c:
                j += 2 if text[j] == '\\' else 1
            j = min(j + 1, n)
            body = text[i:j]
            out.append(c + ' ' * (len(body) - 2) + c if len(body) >= 2 else body); line += body.count('\n'); i = j
        else:
            out.append(c)
            if c == '\n':
                line += 1
            i += 1
    return ''.join(out), ok


def functions(code):
    """Yield (name, header_start, body_start, body_end) for top-level function definitions."""
    depth = 0
    i, n = 0, len(code)
    start = 0
    while i < n:
        c = code[i]
        if c == '{':
            if depth == 0:
                head = code[start:i]
                m = re.search(r'([A-Za-z_]\w*)\s*\(([^()]*(?:\([^()]*\)[^()]*)*)\)\s*$', head, re.S)
                is_def = m and not re.search(r'\b(struct|union|enum)\b\s*\w*\s*$', head) and '=' not in head.split('(')[0]
                j, d = i, 0
                while j < n:
                    if code[j] == '{': d += 1
                    elif code[j] == '}':
                        d -= 1
                        if d == 0: break
                    j += 1
                if is_def:
                    yield m.group(1), m.group(2), i, j
                i = j
                start = j + 1
        elif c == ';' and depth == 0:
            start = i + 1
        i += 1


def balanced(code, i):
    """Index just past the balanced parenthesis group opening at code[i]."""
    d = 0
    while i < len(code):
        if code[i] == '(': d += 1
        elif code[i] == ')':
            d -= 1
            if d == 0: return i + 1
        i += 1
    return i


def split_args(s):
    args, d, cur = [], 0, ''
    for ch in s:
        if ch in '([': d += 1
        elif ch in ')]': d -= 1
        if ch == ',' and d == 0:
            args.append(cur); cur = ''
        else:
            cur += ch
    args.append(cur)
    return [a.strip() for a in args]


def const(s):
    s = s.strip()
    try:
        return int(s, 0)
    except ValueError:
        m = re.fullmatch(r'\(?\s*(0x[0-9A-Fa-f]+|\d+)u?\s*\)?', s)
        return int(m.group(1), 0) if m else None


def base_var(expr):
    """The variable an address expression is based on: `v`, `v+off`, `(v)+off`, `(const u8 *)v`."""
    e = expr.strip()
    while True:
        m = re.match(r'^\(\s*(?:const\s+)?(?:volatile\s+)?\w+(?:\s+const)?\s*\*+\s*(?:const\s*)?\)\s*(.*)$', e, re.S)
        if m: e = m.group(1).strip(); continue
        if e.startswith('(') and balanced(e, 0) == len(e): e = e[1:-1].strip(); continue
        break
    m = re.match(r'^([A-Za-z_]\w*)\s*(?:([+-])\s*(.*))?$', e, re.S)
    if not m: return None, None
    off = 0
    if m.group(2):
        off = const(m.group(3))
        if off is not None and m.group(2) == '-': off = None
    return m.group(1), off


def analyse(path):
    raw = path.read_text()
    code, ok_lines = strip(raw)
    line_of = lambda pos: raw.count('\n', 0, pos) + 1
    findings = []
    for name, params, b0, b1 in functions(code):
        body = code[b0:b1]
        base = b0
        tainted, checked, copies = {}, {}, set()
        ptr_decl = {}
        for pm in re.finditer(r'(\w[\w\s]*?)\s*\*+\s*(?:const\s*)?(\w+)\s*(?:,|$)', params):
            ptr_decl[pm.group(2)] = True
        events = []   # (pos, kind, data)

        # declarations / assignments of a local pointer
        for m in re.finditer(r'(?:(?<![\w.>])(?:const\s+|volatile\s+)*[A-Za-z_]\w*(?:\s+const)?\s*\*+\s*(?:const\s*)?|(?<![\w.>*]))'
                             r'([A-Za-z_]\w*)\s*=(?!=)\s*([^;]*);', body):
            var, rhs = m.group(1), m.group(2)
            decl = m.group(0)[:m.start(1) - m.start(0)]
            is_ptr = '*' in decl or var in ptr_decl
            if not is_ptr: continue
            ptr_decl[var] = True
            src = taint_source(rhs)
            events.append((m.start(1), 'assign', (var, src, rhs)))
            if src in SIM_CALLS:
                size = SIM_CALLS[src]
                if isinstance(size, str): size = const(split_args(rhs[rhs.index('(') + 1:rhs.rindex(')')])[int(size[4:])])
                events.append((m.end(), 'check', (var, size, 0, m.end())))
        for m in re.finditer(r'\b(mapped_ptr|readable|probe_readable)\s*\(', body):
            end = balanced(body, m.end() - 1)
            args = split_args(body[m.end():end - 1])
            if len(args) < 2: continue
            v, off = base_var(args[0])
            if v: events.append((m.start(), 'check', (v, const(args[1]), off or 0, end)))
        for m in re.finditer(r'\bprobe_copy\s*\(', body):
            end = balanced(body, m.end() - 1)
            args = split_args(body[m.end():end - 1])
            if len(args) < 3: continue
            d, _ = base_var(args[0])
            v, off = base_var(args[1])
            if d: events.append((m.start(), 'copy', (d,)))
            if v: events.append((m.start(), 'check', (v, const(args[2]), off or 0, end)))
        for m in re.finditer(r'\*\s*\(\s*((?:const\s+|volatile\s+)*[A-Za-z_]\w*(?:\s+const)?\s*(?:\*\s*(?:const\s*)?)*)\)\s*', body):
            typ = m.group(1)
            if typ.strip() in ('const', 'volatile'): continue
            if m.start() > 0 and re.search(r'[\w)\]]\s*$', body[:m.start()]) and not re.search(r'(return|[=(,?:&|!+\-<>*/;{}])\s*$', body[:m.start()]):
                continue   # multiplication, not a deref
            if m.start() > 0 and re.search(r'[\w)\]]\s*$', body[:m.start()]):
                prev = body[:m.start()].rstrip()
                if not re.search(r'\breturn$', prev) and not re.search(r'[=(,?:&|!+\-<>/;{}]$|[^*]\*$', prev) and not prev.endswith('*'):
                    continue
            rest = body[m.end():]
            if rest.startswith('('):
                e = balanced(body, m.end())
                addr = body[m.end() + 1:e - 1]
                span_end = e
            else:
                mm = re.match(r'[A-Za-z_]\w*', rest)
                if not mm: continue
                addr, span_end = mm.group(0), m.end() + mm.end()
            size = 4 if '*' in typ else TYPE_SIZE.get(re.sub(r'\b(const|volatile)\b', '', typ).strip(), None)
            v, off = base_var(addr)
            if v: events.append((m.start(), 'read', (v, off, size, typ)))
        for m in re.finditer(r'(?<![\w.])([A-Za-z_]\w*)\s*\[', body):
            events.append((m.start(), 'index', (m.group(1),)))
        for m in re.finditer(r'(?<![\w.])([A-Za-z_]\w*)\s*->', body):
            events.append((m.start(), 'arrow', (m.group(1),)))
        events.sort(key=lambda e: e[0])
        # reads inside the argument list of the check itself happen before it completes; order by start is right
        for pos, kind, data in events:
            ln = line_of(base + pos)
            if kind == 'assign':
                var, src, rhs = data
                copies.discard(var)
                checked.pop(var, None)
                if ln in ok_lines:
                    tainted.pop(var, None)
                elif src:
                    tainted[var] = (ln, src)
                else:
                    # derived from another variable: v2 = v + off keeps v's state
                    b, _ = base_var(rhs)
                    if b in tainted and b not in checked: tainted[var] = tainted[b]
                    elif var in tainted and not b: del tainted[var]
                    elif var in tainted: del tainted[var]
            elif kind == 'copy':
                copies.add(data[0]); tainted.pop(data[0], None)
            elif kind == 'check':
                v, size, off, end = data
                if size == 0 or v not in ptr_decl: continue
                span = 0x7FFFFFFF if size is None else max(size - off, 0)   # unknown size: assume it covers the use
                checked[v] = max(checked.get(v, 0), span)
            elif kind in ('read', 'index', 'arrow'):
                v = data[0]
                if v in copies or v not in tainted: continue
                if ln in ok_lines: continue
                if v not in checked:
                    findings.append((path.name, name, ln, 'UNCHECKED', v, tainted[v][1]))
                elif kind == 'read':
                    _, off, size, typ = data
                    if off is not None and size is not None and off + size > checked[v]:
                        findings.append((path.name, name, ln, 'PAST', v, f'reads {off:#x}+{size}, probed {checked[v]:#x}'))
    seen, out = set(), []
    for f in findings:
        if (f[2], f[4], f[3]) not in seen:
            seen.add((f[2], f[4], f[3])); out.append(f)
    return out


def taint_source(rhs):
    """Why this right-hand side yields a pointer that came out of sim memory, or None."""
    r = rhs.strip()
    for call in SIM_CALLS:
        if re.match(r'^(?:\([^)]*\)\s*)?' + call + r'\s*\(', r):
            return call
    if re.search(r'^\(\s*[^()]*\*\s*\)\s*\*\s*\(', r) or re.search(r'^\(\s*[^()]*\*\s*\)\s*\*\s*[A-Za-z_]', r):
        return 'cast of a read'
    m = re.match(r'^\*\s*\(\s*([^()]*\*[^()]*)\)', r)
    if m: return 'pointer read'
    if re.match(r'^\(\s*[^()]*\*\s*\)\s*\(\s*\(', r) and '[' in r: return 'table entry'
    if re.match(r'^\(\s*\(\s*[^()]*\*\s*\)[^;]*\)\s*\[', r) or re.match(r'^\(\s*[^()]*\*\s*\)\s*\(\s*\(\s*[^()]*\*\s*\)[^;]*\)\s*\[', r):
        return 'table entry'
    return None


SELFTEST = [
    # (expect findings, source)
    (1, 'static int f(const u8 *m){ const u8 *b = *(const u8 *const *)(m+0xC); return *(const u32 *)(b+4); }'),
    (1, 'static int f(const u8 *m){ const u8 *b = (const u8 *)*(const u32 *)(m+0xC); return *(const u32 *)b; }'),
    (1, 'static int f(const u8 *m){ const u8 *b = (const u8 *)*(const u32 *)(m+0xC); return heap_ptr(b) ? b[3] : 0; }'),
    (1, 'static int f(const u8 *m){ const u8 *b = ProxyModule(m,1); return *(const u32 *)(b+0x20); }'),
    (1, 'static int f(const u8 *m){ const u8 *b = (const u8 *)*(const u32 *)(m+0xC); if (!mapped_ptr(b,8)) return 0; return *(const u32 *)(b+8); }'),
    (1, 'static int f(u32 id){ const u8 *g = sim_module(0,0x88,id,1); return g ? *(const u32 *)(g+0x88) : 0; }'),
    (1, 'static int f(const u8 *m){ const u8 *b = (const u8 *)*(const u32 *)(m+0xC); const u8 *c = (const u8 *)*(const u32 *)(b+4); return c[0]; }'),
    (0, 'static int f(const u8 *m){ const u8 *b = (const u8 *)*(const u32 *)(m+0xC); return mapped_ptr(b,8) ? *(const u32 *)(b+4) : 0; }'),
    (0, 'static int f(const u8 *m){ const u8 *b = (const u8 *)*(const u32 *)(m+0xC); if (!readable(b,0x10)) return 0; return *(const u32 *)(b+0xC) + b[1]; }'),
    (0, 'static int f(const u8 *m){ u8 c[8]; const u8 *b = (const u8 *)*(const u32 *)(m+0xC); if (!probe_copy(c,b,8)) return 0; return *(const u32 *)(c+4); }'),
    (1, 'static int f(u32 id){ const u8 *v = module_view(0xB4,id,0x40); return v ? *(const u32 *)(v+0x40) : 0; }'),
    (0, 'static int f(u32 id){ const u8 *v = module_view(0xB4,id,0x40); return v ? *(const u32 *)(v+0x3C) : 0; }'),
    (1, 'static int f(void *u, const u8 *k){ const u8 *v = ui_module(u,k,UNIT_KEY_FUEL,0x2C); return v ? *(const u32 *)(v+0x2C) : 0; }'),
    (0, 'static int f(void *u, const u8 *k){ const u8 *v = ui_module(u,k,UNIT_KEY_FUEL,0x2C); return v ? *(const u32 *)(v+0x28) : 0; }'),
    (0, 'static int f(u32 id){ const u8 *u = uo_object(id); return u ? *(const u32 *)(u+0x20) : 0; }'),
    (0, 'static int f(const u8 *m){ const u8 *b = (const u8 *)*(const u32 *)(m+0xC); return *(const u32 *)(b+4); /* lint: ok b is the game\'s own */ }'),
    (0, 'static int f(const u8 *m){ int x = *(const int *)(m+4) * *(const int *)(m+8); return x; }'),
]


def selftest():
    import tempfile
    bad = 0
    for i, (want, src) in enumerate(SELFTEST):
        with tempfile.TemporaryDirectory() as d:
            p = Path(d) / 'sample.h'
            p.write_text(src + '\n')
            got = len(analyse(p))
            if (got > 0) != (want > 0):
                print(f'selftest {i}: expected {"a finding" if want else "none"}, got {got}: {src}'); bad += 1
    print('lint selftest:', 'FAIL' if bad else 'pass')
    return 1 if bad else 0


def main(argv):
    if '--selftest' in argv:
        return selftest()
    found = []
    files = [p for p in sorted(SRC.rglob('*.h')) + [SRC / 'core/wgmod.c'] if p.name not in SKIP_FILES]
    assert len(files) > 60 and {'orders.h', 'artillery.h', 'los_world_load.h'} <= {p.name for p in files}
    for path in files:
        found += analyse(path)
    if '--list' in argv:
        for (f, fn, ln, kind, v, why) in found:
            print(f'{f}:{ln}: {kind} {v} in {fn}: {why}')
        print(len(found), 'findings')
        return 0
    for (f, fn, ln, kind, v, why) in found:
        print(f'{f}:{ln}: {kind} {v} in {fn}: {why}')
    if found:
        print(f'lint sim reads: {len(found)} unchecked read(s): probe the pointer first (mapped_ptr/readable/probe_copy), '
              'or mark the line `/* lint: ok reason */` if the memory is not the sim\'s')
        return 1
    print('lint sim reads: no unchecked reads through sim pointers: pass')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
