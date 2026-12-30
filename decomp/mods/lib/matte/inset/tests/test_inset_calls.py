"""Every caller of FM_Matte_inset passes the arguments its declaration has.

lib/matte/inset gained a filter argument (24d4669d3e9). One call in lib/picture-shape/xp5/window.c kept the old seven, so
the X-E5's mod build stopped at that file. The camera builds compile a caller only for the bodies that select it, and a
test here may not build mods, so this reads the sources: each call's top-level arguments against the header's
parameters.
"""
from pathlib import Path
import re

MODS = Path(__file__).resolve().parents[4]
HEADER = MODS / 'lib/matte/inset/include/fm_matte_inset.h'
CALL = re.compile(r'\bFM_Matte_inset\s*\(')


def arguments(text, start):
    """The top-level arguments of the call whose opening parenthesis ends at `start`, and where the call ends."""
    depth, items, item = 1, [], ''
    for index in range(start, len(text)):
        char = text[index]
        if char in '([{':
            depth += 1
        elif char in ')]}':
            depth -= 1
            if depth == 0:
                return items + [item.strip()], index + 1
        elif char == ',' and depth == 1:
            items.append(item.strip())
            item = ''
            continue
        item += char
    raise ValueError('unterminated call')


def declared_count():
    text = HEADER.read_text()
    match = CALL.search(text, text.index('bool FM_Matte_inset('))
    return len(arguments(text, match.end())[0])


def calls():
    for path in sorted(MODS.rglob('*.c')):
        text = path.read_text(errors='replace')
        for match in CALL.finditer(text):
            if re.search(r'\bbool\s*$', text[:match.start()]):
                continue
            yield path.relative_to(MODS), text.count('\n', 0, match.start()) + 1, len(arguments(text, match.end())[0])


def test_each_call_passes_the_declared_arguments():
    expected = declared_count()
    assert expected == 8
    wrong = [(str(path), line, count) for path, line, count in calls() if count != expected]
    assert wrong == []
