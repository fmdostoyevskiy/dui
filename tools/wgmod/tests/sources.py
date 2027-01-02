"""The mod's sources by file name, wherever under src/ they are."""
from pathlib import Path

SRC = Path(__file__).resolve().parents[1] / 'src'

def path(name):
    found = list(SRC.rglob(name))
    assert len(found) == 1, f'{name}: {found}'
    return found[0]

def text(*names):
    return ''.join(path(name).read_text() for name in names)

def configs():
    """Every module's settings."""
    return ''.join(p.read_text() for p in sorted((SRC / 'modules').glob('*/config.h')))
