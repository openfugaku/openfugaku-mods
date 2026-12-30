"""The X-T20's film tables, computed from the X100VI 1.31 update file and the port's own recipes.

Unlike the EXR II bodies, the X-T20 develops a ported film with its own hardware recipe (film-sims/xpp's
films.generated.json) at the still's COLOR, in sRGB. A table takes that stage's output to the X100VI's: the X100VI's
matrix, channel curves, chroma 2 x 2 at COLOR's level and luma bands, then its color bank, 17^3 table and REALA ACE's
selective-color law, then its conversion to sRGB. Every table lies over the RGB cube of the stage's output.

NOSTALGIC Neg. holds one table per COLOR level: at each node the stage is undone and the X100VI's chain run on the
color found. ETERNA BLEACH BYPASS and REALA ACE hold the two stages (a profile pair) and one table of what follows
COLOR; the camera undoes one stage and runs the other at the still's level (lib/film-derive).
"""
from functools import partial
import json
from pathlib import Path
from typing import NamedTuple

import numpy as np

from decomp.mods.lib.film_tables.still.firmware_tables import (
    CURVE_SAMPLES, FILMS, bank, color_bank, node_words, rgb_table, to_rgb, to_ycc, ycc_table)

BODY = 'xt20-211'
MODS = Path(__file__).resolve().parents[3]
RECIPES = MODS / 'lib/films/xt20/films.generated.json'
DATA = (RECIPES, MODS / 'lib/color-chrome/law.json')                # what the tables are computed from besides the update
SEGMENTS = (2, 2, 3, 4, 5, 5, 5, 6, 6)                              # the X-T20's tone-curve segment exponents
COLOR_LEVELS = (102, 109, 115, 122, 128, 134, 141, 147, 154)        # COLOR -4 ... +4, 128 neutral
INVERSE_SAMPLES = 1025
CURVE_INPUTS = np.linspace(0, 1, 16385)
REALA_ACE = 18


class Film(NamedTuple):
    recipe: str         # its films.generated.json slug
    x100vi: int         # its X100VI film number
    per_level: bool     # one table per COLOR level instead of a profile pair


# By lib/films/names.c ID.
PORTED = {16: Film('bleach-bypass', 20, False), 17: Film('nostalgic-neg', 21, True), 18: Film('reala-ace', 22, False)}


def evaluate(exponents, points, x):
    """A piecewise cubic Bezier curve over inputs 0..1, u14 output."""
    widths = np.array([2.0 ** e for e in exponents])
    edges = np.concatenate([[0.0], np.cumsum(widths)]) / widths.sum()
    x = np.clip(np.asarray(x, float), 0.0, 1.0)
    segment = np.clip(np.searchsorted(edges, x, side='right') - 1, 0, len(widths) - 1)
    t = (x - edges[segment]) / (edges[segment + 1] - edges[segment])
    p = np.asarray(points, float)
    p0, p1, p2, p3 = (p[3 * segment + k] for k in range(4))
    u = 1 - t
    return u ** 3 * p0 + 3 * u * u * t * p1 + 3 * u * t * t * p2 + t ** 3 * p3


def profile(matrix, chroma, bounds, corrections, gains, curves):
    """A film stage: Q10 matrix, Q10 chroma 2 x 2 (Cr from Cr, Cr from Cb, Cb from Cr, Cb from Cb), five luma bands
    and one (exponents, points) curve per channel."""
    return dict(matrix=np.asarray(matrix, float).reshape(3, 3) / 1024, chroma=np.asarray(chroma, float) / 1024,
                bounds=np.asarray(bounds), corrections=np.asarray(corrections, float), gains=np.asarray(gains, float),
                curves=[partial(evaluate, *curve) for curve in curves])


def body_profile(recipe):
    """The X-T20's stage of a recipe, whose 2 x 2 is stored as its two diagonals, then its cross terms."""
    curves = [(SEGMENTS, recipe.get(key, recipe['points'])) for key in ('points', 'points2', 'points3')]
    return profile(recipe['matrix'], np.asarray(recipe['chroma'])[[0, 2, 3, 1]], recipe['bounds'],
                   recipe['corrections'], recipe['gains'], curves)


def x100vi_profile(engine, number):
    film = engine['films'][number]
    bands = film['luma_bands'][0]
    curves = [engine['curves'][i] for i in film['tone'][0]['curve_ids_by_remap_slot'][0]]
    return profile(film['colour_matrix']['coefficients']['q10'],
                   film['chroma_matrix']['coefficients']['q10_builder_order'], bands['boundaries']['raw'],
                   bands['values']['corrections'], bands['values']['gains_x256'] if bands['enabled'] else [256] * 5,
                   [(c['segment_exponents'], c['points_u14']) for c in curves])


def at_color(p, level):
    return dict(p, chroma=p['chroma'] * level / 128)


def band_factor(p, y):
    band = np.searchsorted(p['bounds'], np.clip(np.round(y), 0, 255), side='right')
    return (p['gains'][band] + p['corrections'][band] * y / 256) / 256


def render(p, x):
    """A stage's YCbCr output (n, 3), 8-bit scale, of its linear inputs in 0..1."""
    m = np.clip(x @ p['matrix'].T, 0, 1)
    r, g, b = (np.stack([p['curves'][k](m[:, k]) for k in range(3)], -1) / 16383 * 255).T
    y = (306 * r + 601 * g + 117 * b) / 1024
    dr, db = r - y, b - y
    c0, c1, c2, c3 = p['chroma']
    cr = np.clip((c0 * dr + c1 * db) * 730 / 1024, -128, 127.75)
    cb = np.clip((c3 * db + c2 * dr) * 578 / 1024, -128, 127.75)
    factor = band_factor(p, y)
    return np.stack([y, 128 + np.clip(cb * factor, -128, 127), 128 + np.clip(cr * factor, -128, 127)], -1)


def undo(p, rgb):
    """The linear inputs in 0..1 a stage renders as `rgb`; a color it cannot reach takes the nearest end of its
    curves and range."""
    y = rgb @ np.array([0.299, 0.587, 0.114])
    factor = band_factor(p, y)
    factor = np.where(factor > 0, factor, 1)
    cr = 0.713 * (rgb[:, 0] - y) / factor / (730 / 1024)
    cb = 0.564 * (rgb[:, 2] - y) / factor / (578 / 1024)
    c0, c1, c2, c3 = p['chroma']
    determinant = c0 * c3 - c1 * c2
    dr, db = (c3 * cr - c1 * cb) / determinant, (c0 * cb - c2 * cr) / determinant
    curved = np.stack([y + dr, y - (306 * dr + 117 * db) / 601, y + db], -1)
    m = np.stack([np.interp(curved[:, k], np.maximum.accumulate(p['curves'][k](CURVE_INPUTS) / 16383 * 255),
                            CURVE_INPUTS) for k in range(3)], -1)
    return np.clip(m @ np.linalg.inv(p['matrix']).T, 0, 1)


def to_srgb(engine):
    """The X100VI's conversion of working codes (Adobe RGB) to sRGB on YCbCr (n, 3)."""
    from decomp.mods.lib.color_space.generate import WORKING_DECODE, WORKING_ENCODE, WORKING_TO_SRGB_Q10
    from decomp.mods.lib.films import generate as films
    decode, encode = (np.array([films.evaluate(engine['curves'][i], float(v)) for v in CURVE_INPUTS]) / 16383
                      for i in (WORKING_DECODE, WORKING_ENCODE))
    matrix = WORKING_TO_SRGB_Q10 / 1024

    def apply(ycc):
        linear = np.interp(np.clip(to_rgb(ycc) / 255, 0, 1), CURVE_INPUTS, decode) @ matrix.T
        return to_ycc(np.interp(np.clip(linear, 0, 1), CURVE_INPUTS, encode) * 255)
    return apply


def selective_color(ycc):
    """REALA ACE's built-in selective color on working codes, with COLOR CHROME EFFECT and FX BLUE off: the change of
    luma lib/color-chrome's law gives each color's nearest byte code."""
    from decomp.mods.lib.color_chrome import law
    tables = law.tables(law.config(law.load(), 0, 0, reala=True, film='REALA ACE', working=True))
    q = np.clip(np.rint(ycc), 0, 255).astype(np.uint8)
    out = np.array(ycc, float)
    out[:, 0] -= q[:, 0].astype(float) - law.apply(q[None][:, :, [0, 0, 1, 2]], *tables)[0, :, 0]
    return out


def after_color(image, engine, film):
    """What the X100VI runs on YCbCr after COLOR and the luma bands, ending in sRGB."""
    row = FILMS[film]
    steps = [*([] if row.bank is None else [bank(color_bank(image, row.bank))]),
             *([] if row.table is None else [ycc_table(rgb_table(image, row.table))]),
             *([selective_color] if film == REALA_ACE else []), to_srgb(engine)]

    def apply(ycc):
        for step in steps:
            ycc = step(ycc)
        return ycc
    return apply


def level_words(source, target, after):
    """The table that takes `source`'s output to `target`'s through `after`. A color the source cannot render keeps
    the change of the nearest it can."""
    def apply(ycc):
        x = undo(source, to_rgb(ycc))
        return ycc + after(render(target, x)) - render(source, x)
    return node_words([apply])


def profile_pair(source, target):
    """(the two stages and the source's inverse, the source's curves, its inverse curves, the target's curves), as
    generate.tables returns them: forward curves at 0, 1/256 ... 1, inverse ones at 0, 1/1024 ... 1, u14."""
    x, y = np.arange(CURVE_SAMPLES) / (CURVE_SAMPLES - 1), np.arange(INVERSE_SAMPLES) / (INVERSE_SAMPLES - 1)
    sampled = lambda rows: np.rint(rows).astype('<u2')
    inverse = [np.interp(y, np.maximum.accumulate(np.maximum.accumulate(curve(CURVE_INPUTS)) / 16383), CURVE_INPUTS)
               for curve in source['curves']]
    values = dict(inverse_matrix=np.linalg.inv(source['matrix']).ravel().tolist(),
                  inverse_chroma=np.linalg.inv(source['chroma'].reshape(2, 2)).ravel().tolist())
    for role, p in (('source', source), ('target', target)):
        values[role] = {key: p[key].ravel().tolist() for key in ('matrix', 'chroma', 'corrections', 'gains', 'bounds')}
    return (values, sampled([curve(x) for curve in source['curves']]), sampled(np.asarray(inverse) * 16383),
            sampled([curve(x) for curve in target['curves']]))


def table(image, film):
    """(node words, order, COLOR levels, curves) of a film of PORTED, as generate.tables returns them."""
    from tools.extract_x100vi_film_engine import recover
    engine = recover(image)
    port = PORTED[film]
    recipe = next(r for r in json.loads(RECIPES.read_text())['films'] if r['slug'] == port.recipe)
    source, target, after = body_profile(recipe), x100vi_profile(engine, port.x100vi), after_color(image, engine, film)
    if port.per_level:
        words = [level_words(at_color(source, level), at_color(target, level), after) for level in COLOR_LEVELS]
        return np.concatenate(words), 'per-color-level', COLOR_LEVELS, None
    values, curves, inverse, donor = profile_pair(source, target)
    return node_words([after]), 'curves-then-table', (), (donor, None, (values, curves, inverse))
