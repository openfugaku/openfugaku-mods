"""Generate the selected body's STRONG H/S gain tables.

STRONG (strong_tone.c) replaces the 22-control H/S brightness gain table of a DR400, H/S -2/-2 pass with the X100VI
1.31 STRONG table of the film's look. The X100VI's STRONG uses its ordinary DR400 code-0 record (curves 40/80/120/
160/245/250); its 40-entry tables and the body's 22-entry tables share one 12-bit brightness domain, and the body's
DR400 -2/-2 record equals the X100VI's DR400 code-4 record at every shared knot from b = 64 (checked here).
"""
from hashlib import sha256
from pathlib import Path
import struct

ROOT = Path(__file__).resolve().parents[6]
from decomp.mods.lib.films.gain_records import body_records  # noqa: E402
from decomp.mods.lib.resources.stock_choice_inputs import StockInputError, StockInputs, run_generator  # noqa: E402

HERE = Path(__file__).resolve().parent

BODY_WIDTHS = (64, 64, 128, 256, 512, 1024, 2048)                       # 22 controls, emulator/film_stage.py
X100VI_WIDTHS = (4, 4, 8, 16, 32, 64, 128, 256, 512, 512, 512, 1024, 1024)  # 40 entries over the same 12-bit b
CAP = 8191                                                                 # 13-bit register fields
REFERENCE_ID = 51            # family 1, H -2, S -2, DR400 slot 3
# X100VI ordinary looks (preset row 0x365c7c8) whose DR400 code-0 record is STRONG, in table order.
# Looks 1 and 2 (PROVIA and Velvia families) have the same STRONG record values; look 1 stands for both. The
# body's family-1 DR400 -2/-2 record equals look 2's code-4 record at every knot from b = 64.
LOOKS = (1, 3, 4, 17, 22)
LOOK_OF_SLUG = {'eterna': 3, 'bleach-bypass': 3, 'classic-neg': 4, 'acros': 4, 'acros-ye': 4, 'acros-r': 4,
                'acros-g': 4, 'nostalgic-neg': 17, 'reala-ace': 22}
TOE_STEP, TOE_LIMIT = 16, 1024   # T(x) samples for the film-curve shadow lift (strong_tone.c d_range_priority_tone)
FILM_VALUES = 24             # native films 0..13, built-in X100VI films 14..23; card films use look 1


def films():
    """lib/films' generator (film enums, stock slugs, stock film sources), loaded by path."""
    import importlib.util
    spec = importlib.util.spec_from_file_location('lib_films_generate', ROOT/'decomp/mods/lib/films/generate.py')
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def bezier(points, widths, x):
    from emulator.film_stage import bezier as engine
    return engine(points, widths, x)


def x100vi_records():
    """{look: (code-4 record, code-0 record)} at DR400 (slot 5)."""
    from tools.extract_x100vi_film_engine import x100vi_source
    image, _, _ = x100vi_source()
    count = image.u32(0x1c893a4)
    records = {}
    for i in range(count):
        raw = image.read(0x1c84130 + i*0x54, 0x54)
        records[struct.unpack_from('<I', raw)[0]] = list(struct.unpack_from('<40H', raw, 4))

    def record(look, band, pair):
        selector = image.cfg_value(image.u32(0x365c3e8 + (band + (look - 1)*4)*4 + pair*0x1f0))
        return records[image.cfg_value(image.u32(0x365b600 + ((selector - 1)*7 + 5)*4))]
    # Band 3 spans codes 4..0: its A record is code 4 (-2/-2), its B record code 0 (STRONG).
    return {look: (record(look, 3, 0), record(look, 3, 1)) for look in (1, 2) + LOOKS[1:]}


def fit(points):
    """22 body controls for a 40-entry X100VI table: the knots from b = 64 take its values, inner points (and b = 0)
    are a bounded least-squares fit of g(b) * b, the table's output signal, capped at 13 bits."""
    import numpy as np
    from scipy.optimize import lsq_linear
    y = bezier(points, X100VI_WIDTHS, np.arange(4097)).astype(float)
    p, start = [0.0]*22, 0
    for k, n in enumerate(BODY_WIDTHS):
        x = np.arange(start, start + n + 1)
        t = (x - start)/n
        end = min(y[start + n], CAP)
        w = np.maximum(x, 1.0)
        if k:
            basis = [3*(1 - t)**2*t, 3*(1 - t)*t*t]
            rest = (1 - t)**3*p[3*k] + t**3*end
        else:
            basis = [(1 - t)**3, 3*(1 - t)**2*t, 3*(1 - t)*t*t]
            rest = t**3*end
        solved = lsq_linear(np.stack(basis, 1)*w[:, None], (y[x] - rest)*w, bounds=(0, CAP)).x
        p[3*k + (0 if k == 0 else 1):3*k + 3] = list(solved)
        p[3*k + 3] = end
        start += n
    return [int(round(v)) for v in p]


def toe(table, points):
    """T(x) at x = 0, 16, .. 1024: the X100VI-gain output g(b)·b of the brightness b whose body-table output is x."""
    import numpy as np
    b = np.arange(4096)
    body = bezier(table, BODY_WIDTHS, b) * b / 512.0
    x100vi = bezier(points, X100VI_WIDTHS, b) * b / 512.0
    toe_range = body <= TOE_LIMIT
    if np.any(np.diff(body[toe_range]) < 0):
        raise ValueError('STRONG body table output is not monotone below the toe limit; T is undefined')
    body = np.maximum.accumulate(body)
    x = np.arange(0, TOE_LIMIT + TOE_STEP, TOE_STEP)
    t = np.interp(np.interp(x, body, b), b, x100vi)
    if abs(t[-1] - TOE_LIMIT) > 1:
        raise ValueError(f'T({TOE_LIMIT}) = {t[-1]:.1f}: the lift does not end at the limit')
    t[-1] = TOE_LIMIT
    return [int(round(v)) for v in t]


def x100vi_bands():
    """{native film: (OFF bands, STRONG bands)} of the stock films whose luma bands STRONG changes on the X100VI
    (Velvia and ASTIA). Bounds are luma bytes, gains x256."""
    from tools.extract_x100vi_film_engine import FILM_MAP, luma_band_inputs, x100vi_source
    lib = films()
    image, _, _ = x100vi_source()
    filters = {'mono-ye': 1, 'mono-r': 2, 'mono-g': 3}
    out = {}
    for value, slug in lib.STOCK_SLUGS.items():
        off, strong = (dict(bounds=branch['boundaries']['raw'], corrections=branch['values']['corrections'],
                            gains=branch['values']['gains_x256'])
                       for branch in luma_band_inputs(image, FILM_MAP.get(value, 0), filters.get(slug, 0))[:2])
        if off != strong:
            out[value] = off, strong
    return out


def bands(firmware_id):
    """The films' STRONG luma bands on the body: X100VI STRONG bounds; the body's own corrections moved and gains
    scaled by the X100VI OFF -> STRONG change."""
    from tools.film_sim_recipes import recipe
    firmware, cfg = films().stock_film_sources(firmware_id)
    out = {}
    for value, (off, strong) in x100vi_bands().items():
        stock = recipe(firmware, cfg, value, 0)['luma_band_preset']
        corrections = [(v & 0x7ff) - 0x800 if v & 0x400 else v & 0x7ff for v in stock['u16'][:5]]
        gains = stock['u16'][5:]
        out[value] = dict(
            bounds=strong['bounds'],
            corrections=[c + s - o for c, s, o in zip(corrections, strong['corrections'], off['corrections'])],
            gains=[round(g*s/o) for g, s, o in zip(gains, strong['gains'], off['gains'])])
    return out


def look_of_films():
    lib = films()
    looks = [LOOKS.index(1)]*FILM_VALUES
    for index, slug in enumerate(lib.X100VI_SLUGS):
        looks[lib.enum(index)] = LOOKS.index(LOOK_OF_SLUG[slug])
    return looks


def strong_tables(firmware_id):
    """The generated STRONG data of a body, or None when it has no 22-control H/S record bank."""
    import numpy as np
    stock = StockInputs(firmware_id)
    bank, records = body_records(stock)
    if bank is None:
        return None, stock
    reference = records[REFERENCE_ID]
    x100vi = x100vi_records()
    knots = np.array([64, 128, 256, 512, 1024, 2048, 4095])
    body = bezier(reference, BODY_WIDTHS, knots)
    drp = bezier(x100vi[2][0], X100VI_WIDTHS, knots)
    if np.abs(body - drp).max() > 2:
        raise StockInputError(f'{firmware_id}: record {REFERENCE_ID} {list(body)} is not the X100VI DR400 -2/-2 '
                              f'table {list(drp)}; the STRONG tables do not apply')
    if x100vi[1][1] != x100vi[2][1]:
        raise ValueError('X100VI PROVIA and Velvia STRONG records differ; LOOKS needs both')
    tables = [fit(x100vi[look][1]) for look in LOOKS]
    toes = [toe(table, x100vi[look][1]) for table, look in zip(tables, LOOKS)]
    ratios = [[min(65535, round(4096*s/max(r, 1))) for s, r in zip(table, reference)] for table in tables]
    from tools import firmware_registry
    dat = firmware_registry.source_path(firmware_registry.load('x100vi-131'))
    stock.inputs[str(dat.relative_to(ROOT))] = sha256(dat.read_bytes()).hexdigest()
    return dict(bank=bank, reference=reference, tables=tables, ratios=ratios, toes=toes, looks=look_of_films(),
                bands=bands(firmware_id), x100vi={look: x100vi[look][1] for look in LOOKS}), stock


def array(values):
    return '{' + ','.join(str(v) for v in values) + '}'


def generate(out, firmware_id):
    stock = StockInputs(firmware_id)
    out.mkdir(parents=True, exist_ok=True)
    strong, strong_stock = strong_tables(firmware_id)
    if strong is None:
        raise StockInputError(f'{firmware_id}: STRONG needs a 22-control H/S record bank; none located')
    band_values = sorted(strong['bands'])
    (out/'d_range_priority_strong.h').write_text(
        f'/* Generated by development/exr2/strong-tone/generate.py: H/S records at {strong["bank"]:#x}. */\n'
        '#ifndef D_RANGE_PRIORITY_STRONG_H\n#define D_RANGE_PRIORITY_STRONG_H\n'
        f'#define DRP_STRONG_LOOKS {len(LOOKS)}\n#define DRP_STRONG_FILMS {FILM_VALUES}\n'
        f'#define DRP_STRONG_BAND_FILMS {len(band_values)}\n'
        f'#define DRP_STRONG_TOE_LIMIT {TOE_LIMIT}u\n#define DRP_STRONG_TOE_COUNT {TOE_LIMIT // TOE_STEP + 1}\n'
        'static const unsigned short drp_strong_toe[DRP_STRONG_LOOKS][DRP_STRONG_TOE_COUNT] = {'
        + ','.join(array(t) for t in strong['toes']) + '};\n'
        f'static const unsigned short drp_strong_reference[22] = {array(strong["reference"])};\n'
        'static const unsigned short drp_strong_tables[DRP_STRONG_LOOKS][22] = {'
        + ','.join(array(t) for t in strong['tables']) + '};\n'
        'static const unsigned short drp_strong_ratios[DRP_STRONG_LOOKS][22] = {'
        + ','.join(array(r) for r in strong['ratios']) + '};\n'
        f'static const unsigned char drp_strong_look[DRP_STRONG_FILMS] = {array(strong["looks"])};\n'
        f'static const unsigned char drp_strong_band_film[DRP_STRONG_BAND_FILMS] = {array(band_values)};\n'
        'static const struct drp_strong_bands drp_strong_bands[DRP_STRONG_BAND_FILMS] = {'
        + ','.join('{' + ','.join(array(strong['bands'][v][k]) for k in ('bounds', 'corrections', 'gains')) + '}'
                   for v in band_values) + '};\n'
        '#endif\n')
    stock.inputs.update(strong_stock.inputs)
    return stock.inputs


if __name__ == '__main__':
    run_generator(generate)
