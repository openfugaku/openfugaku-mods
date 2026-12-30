"""Passive observations of lib/films' list and hidden set, and of the X-Processor pickers."""
import struct

FILMS = 256         # FM_FILMS_ID_LIMIT
# struct FM_FilmsList (lib/films/registry.h)
HIDDEN, STARTS_HIDDEN, COUNT, LIST, SUSPENDED = 0, 32, 64, 68, 132
ROW_BYTES = 16      # struct film_row (fm_film_groups.h): label, ids[4], id_count, keys[5], key_count, added


def _bytes(camera, offset, size):
    return bytes(camera.board.read_memory(camera.symbols['FM_Films_list'] + offset, size, 0))


def _ids(data):
    words = struct.unpack(f'<{FILMS // 32}I', data)
    return {film for film in range(FILMS) if words[film // 32] >> (film % 32) & 1}


def hidden_ids(camera):
    """The stable IDs HIDE FILMS hides, the ones that start hidden included."""
    return _ids(_bytes(camera, HIDDEN, FILMS // 8))


def starts_hidden_ids(camera):
    """The stable IDs hidden while no set is saved."""
    return _ids(_bytes(camera, STARTS_HIDDEN, FILMS // 8))


def installed_ids(camera):
    """The installed films in picker order."""
    count, = struct.unpack('<I', _bytes(camera, COUNT, 4))
    return list(_bytes(camera, LIST, count))


def offered_ids(camera):
    """The installed films the pickers list."""
    films = installed_ids(camera)
    if _bytes(camera, SUSPENDED, 1) != b'\0':
        return films
    hidden = hidden_ids(camera)
    return [film for film in films if film not in hidden] or films[:1]


def body_rows(camera):
    """(label, ids, keys) of each row of an X-Processor body's film lists; none on EXR II, whose
    lists have one row per film."""
    base = camera.symbols.get('film_rows_of_body')
    rows = []
    for index in range(camera.word(camera.symbols['film_rows_of_body_count']) if base else 0):
        data = bytes(camera.board.read_memory(base + ROW_BYTES * index, ROW_BYTES, 0))
        label, ids, id_count, keys, key_count, _ = struct.unpack('<I4sB5sBB', data)
        text = bytes(camera.board.read_memory(label, 32, 0)).split(b'\0')[0].decode() if label else None
        rows.append((text, tuple(ids[:id_count]), tuple(keys[:key_count])))
    return rows


def hide_rows(camera):
    """The films of each HIDE FILMS row, in the page's order."""
    installed, rows = installed_ids(camera), []
    groups = [set(ids) for _, ids, _ in body_rows(camera) if len(ids) > 1]
    for film in installed:
        group = next((group for group in groups if film in group), {film})
        if not any(film in row for row in rows):
            rows.append(tuple(other for other in installed if other in group))
    return rows


def hide_row(camera, film):
    """The record the build writes for the film's HIDE FILMS row, by its place."""
    place = next(place for place, films in enumerate(hide_rows(camera)) if film in films)
    return f'hide_films__rows__row{place}_item'


def picker_rows(camera):
    """Native row keys published for the I.Q., Fn, and Q film menus."""
    layout = camera.menu_graph.layout
    stride, key, end = (layout[name] for name in ('row_bytes', 'row_key_offset', 'end_key'))
    result = {}
    for surface in ('menu', 'fn', 'quick'):
        name = f'xpp_stock_film_{surface}_rows'
        base = camera.symbols[name]
        keys = []
        for offset in range(0, camera.inventory.symbol_sizes[name], stride):
            value = camera.word(base + offset + key)
            if value == end:
                break
            keys.append(value)
        else:
            raise AssertionError(f'No terminator in the native {surface} film rows')
        result[surface] = keys
    return result
