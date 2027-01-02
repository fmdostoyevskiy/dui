"""Which module uses which other module's code, by the names a file defines at its top level. A module may use the
library, and another module only as tests/modules.txt lists it. The library must not use a module at all.

usage: check-modules.py [--list [user [used]]] [--update]"""
import re
import sys
from collections import defaultdict
from sources import SRC

SHARED = {'list.h'}   # src/modules files the library may read: the ids of the modules
ALLOWED = SRC.parent / 'tests/modules.txt'

def strip(text):
    text = re.sub(r'/\*.*?\*/', lambda m: re.sub(r'[^\n]', ' ', m[0]), text, flags=re.S)
    return re.sub(r'"(?:[^"\\\n]|\\.)*"', '""', text)

def definitions(text):
    """Names defined outside any braces: functions, variables, types, enumerators and macros."""
    names = set(re.findall(r'^[ \t]*#define[ \t]+(\w+)', text, re.M))
    flat, depth = [], 0
    for line in re.sub(r'^[ \t]*#.*?(?<!\\)$', '', text, flags=re.M | re.S).split('\n'):
        for c in line + '\n':
            if c == '{':
                if not depth: flat.append('{')
                depth += 1
            elif c == '}':
                depth -= 1
                if not depth: flat.append('}')
            elif not depth: flat.append(c)
    flat = ''.join(flat)
    for body in re.findall(r'\benum\b[^{};]*\{([^{}]*)\}', text):
        names |= set(re.findall(r'(?:^|,)\s*(\w+)', body))
    for statement in re.split(r'[;]|(?<=\})\s*\n', flat):
        statement = re.sub(r'__attribute__\s*\(\((?:[^()]|\([^()]*\))*\)\)|__declspec\(\w+\)', ' ', statement)
        if 'typedef' in statement:
            m = re.search(r'\(\s*(?:\w+\s+)*\*?\s*(\w+)\s*\)\s*\(', statement) or re.search(r'(\w+)\s*(?:\[[^]]*\])*\s*$', statement)
            if m: names.add(m[1])
            continue
        function = re.match(r'\s*(?:\w+[\s*]+)+(\w+)\s*\(', statement)
        if function and '=' not in statement[:function.end()]:
            if re.search(r'\{', statement): names.add(function[1])      # not a mere declaration
            continue
        statement = re.sub(r'\[[^]]*\]', ' ', statement)
        if re.match(r'\s*(static|const|volatile)\b', statement):
            for part in re.sub(r'=\s*(\([^()]*\)|\{[^{}]*\}|[^,])*', ' ', statement).split(','):
                m = re.search(r'(\w+)\s*(?:\{\})?\s*$', part)
                if m: names.add(m[1])
    return names - {'static', 'const', 'int', 'u32', 'u8', 'float', 'struct', 'void', ''}

def owner(path):
    parts = path.relative_to(SRC).parts
    if parts[0] == 'modules' and len(parts) == 2 and parts[1] in SHARED: return 'lib'
    return parts[1] if parts[0] == 'modules' and len(parts) > 2 else parts[0]

def scan():
    texts = {p: strip(p.read_text()) for p in sorted(SRC.rglob('*.[hc]')) if owner(p) != 'loader'}
    where = defaultdict(set)
    for p, text in texts.items():
        for name in definitions(text): where[name].add(owner(p))
    uses = defaultdict(lambda: defaultdict(set))
    for p, text in texts.items():
        me = owner(p)
        for name in set(re.findall(r'\b[A-Za-z_]\w*\b', text)):
            if name in where and me not in where[name] and len(where[name]) == 1:
                uses[me][next(iter(where[name]))].add(name)
    return uses

def main(argv):
    uses = scan()
    names = [a for a in argv if not a.startswith('-')]
    if '--list' in argv:
        for user in sorted(uses):
            if names and user != names[0]: continue
            for used in sorted(uses[user]):
                if used == 'lib' or user in ('core', 'modules') or (len(names) > 1 and used != names[1]): continue
                print(f'{user} -> {used} ({len(uses[user][used])}):', ' '.join(sorted(uses[user][used])))
        return
    lines = [f'{user} -> {used}: {name}' for user in sorted(uses) if user not in ('core', 'modules')
             for used in sorted(uses[user]) if used != 'lib' for name in sorted(uses[user][used])]
    text = '\n'.join(lines) + '\n'
    if '--update' in argv: ALLOWED.write_text(text)
    wrong = [line for line in lines if line.startswith('lib -> ') and not line.startswith('lib -> core')]
    for line in wrong: print(f'the library uses a module: {line}')
    if wrong: sys.exit('modules: move that code into src/lib, or let the module register for it (lib/handlers.h)')
    now, listed = set(lines), set(ALLOWED.read_text().splitlines())
    for line in sorted(now - listed): print(f'not declared: {line}')
    for line in sorted(listed - now): print(f'no longer used: {line}')
    if now != listed: sys.exit('modules: update tests/modules.txt (--update) if this is meant; the library is the better place for shared code')
    print(f'modules: {len(lines)} uses between modules, all declared')

main(sys.argv[1:])
