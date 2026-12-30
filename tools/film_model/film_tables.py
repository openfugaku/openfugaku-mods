"""The ported films' tables as the scorers and walkthroughs read them: which films lib/film-tables gives a table, its
node words at a COLOR level (words), and the exact recipe a table acts on, each ported film's firmware-exact recipe from
lib/films generate.py's film-provenance.json with the hash a table file's sidecar records of it (recipe_sha256)."""
import functools
import hashlib
import json
from pathlib import Path
import tempfile

from decomp.mods.lib.film_tables.still import firmware_tables
from decomp.mods.lib.film_tables.still import generate as still

# The ported films a table can carry, by the settings name exact_recipes reports: lib/films/names.c ID (identity.c)
# and the film's name. Native films latch the stock filter kind instead (film-tables README), so they have no entry.
IDENTITY = {'ETERNA': (14, 'ETERNA'), 'CLASSIC_NEG': (15, 'CLASSIC Neg.'),
            'ETERNA_BLEACH_BYPASS': (16, 'ETERNA BLEACH BYPASS'), 'NOSTALGIC_NEG': (17, 'NOSTALGIC Neg.'),
            'REALA_ACE': (18, 'REALA ACE'), 'ACROS': (20, 'ACROS'), 'ACROS_YE': (21, 'ACROS Ye'),
            'ACROS_R': (22, 'ACROS R'), 'ACROS_G': (23, 'ACROS G')}
# The X100VI's film enum -> settings name.
X100VI_FILMS = {0: 'PROVIA', 1: 'ASTIA', 3: 'VELVIA', 5: 'SEPIA', 7: 'MONOCHROME', 8: 'MONOCHROME_R', 9: 'MONOCHROME_YE',
                10: 'MONOCHROME_G', 11: 'PRO_NEG_STD', 12: 'PRO_NEG_HI', 13: 'CLASSIC_CHROME', 14: 'ACROS', 15: 'ACROS_R',
                16: 'ACROS_YE', 17: 'ACROS_G', 18: 'ETERNA', 19: 'CLASSIC_NEG', 20: 'ETERNA_BLEACH_BYPASS',
                21: 'NOSTALGIC_NEG', 22: 'REALA_ACE'}
COLOR_LEVELS = (102, 109, 115, 122, 128, 134, 141, 147, 154)    # lib/films' film_still_color_levels, COLOR -4 ... +4

RECIPE_KEYS = ('matrix', 'chroma', 'bounds', 'corrections', 'gains', 'segments', 'points', 'base_gain_q10')


def recipe_sha256(recipe):
    """The hash a shipped table records of the hardware recipe it was derived from."""
    return hashlib.sha256(json.dumps(recipe, sort_keys=True).encode()).hexdigest()


def exact_recipes(provenance, spaces, working=False):
    """(body, space, settings name) -> the generator's exact recipe for each ported
    film it carries, by the X100VI enum it was taken from. working: the still stage's
    working-code recipe (lib/films' still_working) in place of the sRGB one."""
    body = provenance['calibration']['firmware']
    form = lambda p: {**p, **p['still_working']} if working else p
    return {(body, space, X100VI_FILMS[p['source_enum']]): dict(choice='exact', exact=True,
                                                            recipe={k: form(p)[k] for k in RECIPE_KEYS if k in p})
            for p in provenance['profiles'] if 'source_enum' in p for space in spaces}


def slug(film):
    return film.lower().replace(' ', '-').replace('.', '')


def firmware(film):
    """What the X100VI firmware adds to a film's stage (firmware_tables.FILMS), nothing for a film without a table."""
    return firmware_tables.FILMS.get(IDENTITY.get(film, (None,))[0], firmware_tables.Film())


def holds_color(film):
    """The film's table applies COLOR, so its stage develops at COLOR 0: a film with X100VI channel curves, whose table
    lib/film-tables' join computes at the still's level."""
    return firmware(film).curves is not None


@functools.lru_cache(maxsize=None)
def _tables(body):
    return still.tables(['film-sims'], body)


@functools.lru_cache(maxsize=None)
def working_recipes(body):
    """film -> the working-code recipe its still develops on `body`, from a run of lib/films' generator."""
    from decomp.mods.lib.films import generate as films
    with tempfile.TemporaryDirectory() as out:
        films.generate(Path(out), body)
        provenance = json.loads((Path(out) / 'film-provenance.json').read_text())
    return {film: row['recipe'] for (_, _, film), row in exact_recipes(provenance, ['srgb'], working=True).items()}


def words(body, film, level=128, recipe=None):
    """The delta words of a film's table on `body` at a COLOR chroma level: the table join computes for a film with
    channel curves (lib/film-derive) on its stage's `recipe` (None: working_recipes'), else its one table. None for a
    film without a table."""
    if IDENTITY[film][0] not in _tables(body):
        return None
    nodes, order, levels, grid, curves = _tables(body)[IDENTITY[film][0]]
    if order == 'curves-then-table':
        from tools.film_model import camera_table as ct
        samples, bank = curves          # a native-COLOR profile pair has no table of its own to read here
        return ct.derived_words(samples, nodes if nodes.size else None, recipe or working_recipes(body)[film], level,
                                grid, bank)
    return nodes.reshape(len(levels), -1)[levels.index(level)] if levels else nodes
