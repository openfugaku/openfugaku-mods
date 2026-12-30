"""The X-T3's film rows (../rows.c) name exactly the FILM SIMULATION keys of the I.Q. picker and
the Q list plus the five added films, and each stable film id once."""
from pathlib import Path
import re

HERE = Path(__file__).resolve().parent
MODS = HERE.parents[3]
ROWS = (HERE.parent / 'rows.c').read_text()
BINDING = MODS / 'lib/menu-stock-choices/film-xt3/film.generated.c'
BODY = (HERE.parent / 'include/film_body_xt3.h').read_text()
FIRST = int(re.search(r'#define FILM_BODY_FIRST (0x[0-9a-f]+)u', BODY).group(1), 16)


def rows():
    """(label, ids, keys) of each row."""
    result = []
    for label, ids, keys in re.findall(r'\{ "([^"]+)", \{([^}]*)\}, \d+, \{([^}]*)\}', ROWS):
        added = re.fullmatch(r'ADDED\((\d+)\)', keys)
        result.append((label, [int(value) for value in ids.split(',')],
                       [FIRST + int(added.group(1))] if added else [int(key, 16) for key in keys.split(',')]))
    return result


def stock_keys(array):
    """The stock keys the binding restates for one list: the line after its definition."""
    lines = BINDING.read_text().splitlines()
    at, = [i for i, line in enumerate(lines) if line.startswith(f'struct xpp_stock_row {array}[')]
    return [int(key, 16) for key in re.findall(r'\{ (0x[0-9a-f]+),', lines[at + 1])]


def test_rows_cover_the_lists_and_the_added_films():
    listed = [key for _, _, keys in rows() for key in keys]
    assert len(rows()) == 15 and len(listed) == len(set(listed))
    assert set(listed) == (set(stock_keys('xpp_stock_film_menu_rows')) | set(stock_keys('xpp_stock_film_quick_rows'))
                           | set(range(FIRST, FIRST + 5)))


def test_each_film_stands_in_one_row():
    ids = {label: films for label, films, _ in rows()}
    assert sorted(film for films in ids.values() for film in films) == [
        0, 1, 3, 5, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23]
    assert ids['ACROS'] == [20, 21, 22, 23] and ids['MONOCHROME'] == [7, 9, 8, 10]
