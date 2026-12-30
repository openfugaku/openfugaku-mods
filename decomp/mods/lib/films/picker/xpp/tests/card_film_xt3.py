"""The card-film conversion of a channel31 body (../../include/film_cards_channel31.h; the X-T3, or the X-T4 family
with body='xt4') compiled on the host, for test_card_convert_xt3.py and test_card_convert_xt4.py."""
import ctypes
from dataclasses import dataclass
import json
from pathlib import Path
import struct

import numpy as np

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

HERE = Path(__file__).resolve().parent
MODS = HERE.parents[4]
FILMS = MODS / 'lib/films'
ENGINE = MODS / 'lib/film-engine'
LEICA_X = MODS / 'card-films/builtin/leica-x/FUJIMOD/FILMS/213LEICA.JSN'
KEEP_MATRIX, KEEP_CHROMA, KEEP_CURVE, KEEP_LUMA = 1, 2, 4, 8       # XT3_KEEP_* (film_xt3.h)
COMMON_KNOTS = *range(25), 26, 28, 30    # the body's knots at the 28 points of a file's nine segments
GROUPS = ('matrix', 'chroma', 'bounds', 'shift', 'gain', 'widths', 'points')     # card_film_xt3.c
# struct xt3_film_recipe ends with keep and slot, struct xt4_film_recipe with keep, base and slot (then a pad byte).
LAYOUT = struct.Struct('<4B4B9h4h5h5H31H31H31H2B')
LAYOUTS = {'xt3': LAYOUT, 'xt4': struct.Struct('<4B4B9h4h5h5H31H31H31H3Bx')}


@dataclass
class Recipe:
    data: bytes
    luma: int
    channels: int
    bounds: list
    matrix: list
    chroma: list
    corrections: list
    gains: list
    points: list
    points2: list
    points3: list
    keep: int
    slot: int
    base: int = 0


def build(body='xt3'):
    flags = ('-fPIC', '-O2', '-DFM_FILM_AUTHORED_METADATA', '-DFM_FILM_BASE_METADATA')
    choice, engine = {'xt3': (('xt3-choice/include',), 'single-latch'),
                      'xt4': (('three-film-choice/include', 'three-film-choice/include/xs10-311'), 'profile-latches')}[body]
    includes = (*(FILMS / path for path in choice), FILMS / f'{body}/include', FILMS / 'picker/include', FILMS / 'include',
                ENGINE / 'include', ENGINE / 'xp4/include', ENGINE / f'xp4/{engine}/include',
                FILMS / 'live-policy/include', MODS / 'lib/event/include')
    sources = (HERE / 'card_film_xt3.c', FILMS / f'picker/xpp/film_sources_{body}.generated.c',
               FILMS / f'{body}/films.generated.c')
    objects = tuple(HostObject(source, flags, includes) for source in sources)
    library = ctypes.CDLL(str(HostBuilder(MODS.parents[1], cc='cc').build_library(HostLink(f'card_film_{body}', objects))))
    library.layout = LAYOUTS[body]
    assert library.card_film_recipe_size() == library.layout.size
    return library


def convert(library, film):
    """The body's recipe of a card file's document."""
    given = {key: film[key] for key in ('matrix', 'chroma') if key in film}
    given.update(film.get('luma', {}))
    given.update(film.get('tone_curve', {}).get('combined', {}))
    assert library.card_film_begin(film['base'].encode()) == 0, film['base']
    for group, values in given.items():
        for index, value in enumerate(values):
            library.card_film_give(GROUPS.index(group), index, value)
    out = ctypes.create_string_buffer(library.layout.size)
    library.card_film_convert(out)
    v = library.layout.unpack(out.raw)
    cuts = [4, 8, 17, 21, 26, 31, 62, 93, 124]
    lists = [list(v[a:b]) for a, b in zip(cuts, cuts[1:])]
    keep, *base, slot = v[124:]
    return Recipe(out.raw, v[2], v[3], *lists, keep, slot, *base)


def film_as_file(film, body_base, x70_base, base):
    """An added film of the body (films.generated.json) as a card file on the stock film `base`, for a film of one curve:
    what a person would write to get that film. The matrix and chroma are the film's, undone through the body's stock
    base film and taken to the X70's (stock film data only, not the conversion's own factors); the luma bands are the
    film's. The file's nine curve segments are the body's with the last two joined, so 28 of the 31 knots are in it."""
    def square(chroma):                     # CrCr, CbCb, CrCb, CbCr as the 2 x 2 of the file's order
        d0, d1, o0, o1 = chroma
        return np.array([[d0, o0], [o1, d1]], float)
    matrix = (np.array(film['matrix'], float).reshape(3, 3) @ np.linalg.inv(np.array(body_base['matrix'], float).reshape(3, 3))
              @ np.array(x70_base[0], float).reshape(3, 3))
    chroma = square(film['chroma']) @ np.linalg.inv(square(body_base['chroma'])) @ np.array(x70_base[1], float).reshape(2, 2)
    assert 'points2' not in film, film['slug']
    points = [film['points'][n] for n in COMMON_KNOTS]
    return {'name': f"{film['name']} file", 'base': base,
            'matrix': [round(v) for v in matrix.flat], 'chroma': [round(v) for v in chroma.flat],
            'luma': {'bounds': film['bounds'], 'shift': film['corrections'], 'gain': film['gains']},
            'tone_curve': {'combined': {'widths': [2, 2, 3, 4, 5, 5, 5, 6, 6], 'points': points}}}


def document(path):
    return json.loads(path.read_text())
