"""A key missing from dui.ini (or no dui.ini at all) must mean the shipped setting: compare the code's fallbacks with
the shipped file, both ways."""
import configparser
import re
from pathlib import Path
from sources import SRC, configs, text
root = Path(__file__).resolve().parents[1]
ini = configparser.ConfigParser()
ini.read(root / 'dui.ini')
source = (SRC / 'core/config.h').read_text() + text('events.h') + configs()
read = {(s, k): d for s, k, d in re.findall(
    r'GetPrivateProfileIntA\(\s*"(\w+)"\s*,\s*"(\w+)"\s*,\s*(\d+)\s*,', source)}
read |= {(s, k): d for s, k, d in re.findall(
    r'GetPrivateProfileStringA\(\s*"(\w+)"\s*,\s*"(\w+)"\s*,\s*"([^"\\]*)"\s*,', source)}
queue = text('event_queue.h')
def table(name):
    return re.findall(r'"([^"]*)"', re.search(name + r'\[EQ_KINDS\] = \{(.*?)\};', queue, re.S).group(1))
keys, sounds = table('eq_keys'), table('eq_default_sounds')
assert len(keys) == len(sounds)
read |= {('event_sounds', k): s for k, s in zip(keys, sounds)}
palette = dict(re.findall(r'#define (GP_\w+)\s+0x(\w{6})\w\wu', text('game_palette.h')))
colors = re.findall(r'X\(\w+,"(\w+)",(\w+)\)', text('colors.h'))
read |= {('colors', k): palette[v] if v in palette else v[2:8] for k, v in colors}
shipped = {(s, k): v for s in ini.sections() for k, v in ini[s].items()}
assert set(read) == set(shipped), set(read) ^ set(shipped)
for key, value in shipped.items():
    assert read[key] == value, f'{key}: dui.ini ships {value}, the code falls back to {read[key]}'
print(f'config: all {len(shipped)} shipped settings are also the defaults')
