"""struct x70_settings_runtime's ARM32 layout, read from x70_settings.h.

Every field offset comes from the struct as the header declares it, so a
change to the struct moves the offsets here with it; a field whose size this
reader does not know fails at import instead of shifting the fields after it."""
import re
from pathlib import Path

HEADER = Path(__file__).resolve().parent / 'include/x70_settings.h'
# ARM32 sizes of the field types the struct uses; all are word aligned.
WORD_TYPES = ('int', 'unsigned int', 'volatile int')


def _layout(text):
    defines = {name: int(value) for name, value in re.findall(r'^#define (\w+) (\d+)$', text, re.M)}
    body = re.search(r'^struct x70_settings_runtime \{\n(.*?)^\};', text, re.M | re.S)[1]
    body = re.sub(r'/\*.*?\*/', '', body, flags=re.S)
    offsets, offset = {}, 0
    for declaration in filter(None, (' '.join(part.split()) for part in body.split(';'))):
        pointer = re.fullmatch(r'struct \w+ \*(\w+)\[(\w+)\]', declaration)
        if pointer:
            name, count = pointer[1], pointer[2]
            offsets[name] = offset
            offset += 4 * (defines[count] if count in defines else int(count))
            continue
        kind = next((kind for kind in sorted(WORD_TYPES, key=len, reverse=True)
                     if declaration.startswith(kind + ' ')), None)
        names = [name.strip() for name in declaration[len(kind):].split(',')] if kind else []
        if not names or not all(re.fullmatch(r'\w+', name) for name in names):
            raise ValueError(f'struct x70_settings_runtime field of unknown ARM32 size: {declaration!r}')
        for name in names:
            offsets[name] = offset
            offset += 4
    return defines['X70_SETTINGS_MAX_FILES'], offsets, offset


MAX_FILES, OFFSET, SIZE = _layout(HEADER.read_text())
COUNT_OFFSET = OFFSET['count']
SALVAGED_OFFSET = OFFSET['salvaged']
