"""Passes read a photo's film from its own record, never from the MakerNote's film.

film_capture_selected is the film of the MakerNote last written. The X70 runs a photo's passes before its MakerNote,
so a pass that reads it gets the previous photo's film: COLOR CHROME developed PROVIA with REALA ACE's table.
"""
from pathlib import Path
import re

MODS = Path(__file__).resolve().parents[2]
# The MakerNote's own film tag, and the answer to a mod that asks for no shot: the last MakerNote's film.
MAKER_READERS = {'lib/film-engine/exr2/develop.c', 'lib/film-engine/exr2/still_record.c'}


def _code(path):
    return re.sub(r'/\*.*?\*/|//[^\n]*', ' ', path.read_text(encoding='utf-8'), flags=re.S)


def _functions_reading(code, name):
    """The name of the function around each use of `name` that is not a declaration."""
    found = []
    for match in re.finditer(rf'\b{name}\b', code):
        line = code[code.rfind('\n', 0, match.start()) + 1:code.find('\n', match.end())]
        if line.lstrip().startswith(('extern', 'X70_SHARED')):
            continue
        start = code.rfind('\n{', 0, match.start())
        found.append(re.findall(r'(\w+)\([^()]*\)\s*$', code[:start])[-1])
    return found


def test_only_makernote_code_reads_the_makernote_film():
    readers = {}
    for path in MODS.rglob('*.c'):
        relative = path.relative_to(MODS).as_posix()
        if '/out/' in f'/{relative}' or '/tests/' in f'/{relative}':
            continue
        functions = _functions_reading(_code(path), 'film_capture_selected')
        if functions:
            readers[relative] = set(functions)
    assert set(readers) == MAKER_READERS, readers
    assert readers['lib/film-engine/exr2/still_record.c'] == {'answer_film'}, readers
    code = _code(MODS / 'lib/film-engine/exr2/still_record.c')
    assert re.search(r'if \(!asked->shot\) \{\s*asked->film->film = film_capture_selected;', code)
