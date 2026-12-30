"""Generate the X-E4 2.01 added-film recipes (lib/films/xe4/films.generated.c), their menu labels
(lib/films/xe4-choice/include/film_labels.generated.c) and the receipt (film-sims/xe4/films.generated.json).

    .venv/bin/python decomp/mods/lib/films/picker/xpro3-200-xp4/generate_xe4.py [--check] [--body xe4-201]

On main only the X-Pro3 2.00 set is committed (the default, --body xpro3-200: films.generated.c here,
../include/xpro3-200-xp4/film_labels_xpro3.generated.h, lib/films/picker/xpro3-200-xp4/films.generated.json); the X-E4 set and its paths are
from the X-E4 build, where this generator lives in lib/films/xe4. The X-Pro3 set is the same eight films on
the same keys 0x20..0x27 (the X-Pro3's stock rows equal the X-E4's for every film used here, so the recipes are the
X-E4's byte for byte; the mapping's stored 20 row comes from the X-E4 firmware, the X-Pro3 has no such film), plus
ETERNA BLEACH BYPASS on key 0x28: the X-E4's own stock film (stored 20 / slot 11: matrix and chroma rows, the curve
record and luma bands in ebb_xe4.json) as a recipe on ETERNA's slot, whose curve segment header it shares.

The films are the ones our X100F cards add that the X-E4 does not ship (it has CLASSIC Neg., ETERNA and
ETERNA BLEACH BYPASS natively), in the X100F picker order and with the X100F names:

  NOSTALGIC NEGATIVE, REALA ACE         X100VI 1.31 data mapped onto the X-E4: x100vi + mean(xe4 - x100vi) over
                                        the nine films both ship (lib/films/picker/xpp/generate.py's method, which the
                                        X-T3 port uses); curves refit onto the X-E4 segments.
  LEICA X                               the X100F film (lib/films/xt20/calibrated_films.json values) mapped with
                                        x100f + mean(xe4 - x100f) over the six shared stock films; it keeps the
                                        X-E4's own CLASSIC CHROME slot, tone curves and luma bands, with Highlight
                                        one step lower baked in (KEEP_SLOT | KEEP_CURVE | KEEP_LUMA |
                                        HIGHLIGHT_LOWER); COLOR CHROME / FX BLUE STRONG are its defaults (looks.c).
  SUPERIA 400, PORTRA 400,              the X100F built-in card films: the X70 documents through the X100F card
  CINESTILL 800T NIGHT, KODAK GOLD 200  conversion (x100f_model.py), SUPERIA 400 through its X100F built-in
                                        recipe (three channel curves), then the same x100f -> xe4 mapping. Each
                                        runs on the stock slot of the base film its document names (classic-neg,
                                        pro-neg-std, eterna, classic-chrome), which the X-E4 ships.
                                        PORTRA 400, CINESTILL 800T NIGHT and KODAK GOLD 200 carry their baked WB
                                        shift in the matrix (bake_shift, FILM-LOOKS.md).
  CINESTILL 800T DAY                    NIGHT's data without the shift (key 0x27).

The X-Pro3 set then adds KO's film sims on keys 0x29..0x30 (decomp/mods/ko-film-sims/looks.json: eight
looks first made as SD cards). Those cards let stock build a PROVIA still and then remapped the record's tone
knots 1..30 through the look's transfer curves and multiplied its matrix by the look's (owner_looks.c). Here each
look is a recipe on PROVIA's slot: PROVIA's stock knots (provia_xpro3.json, read in the emulator) through the same
transfer with knot 0 left as it is, the look's matrix times PROVIA's in the same Q10 arithmetic, PROVIA's chroma, and
stock's luma bands. The emulator's still record then equals the one those cards built, and live view shows the look.

Inputs: the registered X-E4 2.01 and X100VI 1.31 firmware (LFS), x100f_films.json (the X100F sources, vendored
for the card films), and for the X-Pro3 ko-film-sims/looks.json and provia_xpro3.json. X-E4 stock rows are read the way the stock builders read them (REA, lib/films/xe4
README.md): matrix selector ids 0x24edeb0 -> row byte -> nine ids at 0x24eda54 + 0x24 * (row - 1); chroma ids
0x24eb720 per slot -> row byte -> four ids at 0x24eb770 + 0x10 * (row - 1); the configuration store is the
partition image 0xa0000 after the loader's DAT offset (as the X-T3's)."""
import argparse
import hashlib
import json
from pathlib import Path
import struct

HERE = Path(__file__).resolve().parent
MODS = HERE.parents[3]
ROOT = MODS.parents[1]
from decomp.mods.lib.films.picker.xpp import generate as gen          # noqa: E402  lib/films/picker/xpp/generate.py (X100VI engine, curve fit)
from decomp.mods.lib.films.picker.xpro3_200_xp4 import x100f_model              # noqa: E402

C_OUT = MODS / 'lib/films/xe4/films.generated.c'
LABELS_OUT = MODS / 'lib/films/xe4-choice/include/film_labels.generated.c'
JSON_OUT = MODS / 'film-sims/xe4/films.generated.json'
SOURCES = HERE / 'x100f_films.json'

SEGMENTS = (3, 3, 4, 5, 6, 6, 6, 7, 6, 6)       # the stock curve header (film_curve_select out + 0xba)
# The segment header of each base's stock curve record (routine harness, test_processing.py): every stock film's
# but CLASSIC Neg.'s, whose three channel records use the X100VI schedule. A film's knots are fitted on its base's
# segments, which the curve hook requires in the header stock fetched.
CN_SEGMENTS = (1, 1, 2, 3, 4, 5, 6, 7, 7, 7)
BASE_SEGMENTS = {19: CN_SEGMENTS}
FIRST_KEY = 0x20
KEEP_CURVE, KEEP_LUMA, HIGHLIGHT_LOWER = 1, 2, 4   # film_xe4.h XE4_*
# film_slot_for_stored 0x1fffdcc (stored codes are the conversion table's column 2, X100VI numbering)
SLOT = {0: 0, 1: 5, 2: 0, 3: 4, 4: 2, 5: 3, 6: 1, 7: 2, 8: 2, 9: 2, 10: 2, 11: 6, 12: 7, 13: 8, 14: 0xc,
        15: 0xe, 16: 0xd, 17: 0xf, 18: 9, 19: 10, 20: 11}
# slot -> matrix selector (0x12eb6e0; slot 2 depends on profile +0x5e and is never a base)
SELECTOR = {0: 0, 1: 1, 3: 13, 4: 1, 5: 2, 6: 3, 7: 4, 8: 5, 9: 6, 10: 7, 11: 8, 12: 14, 13: 15, 14: 16, 15: 17}
TABLES = dict(matrix_ids=0x24edeb0, matrix_rows=0x24eda54, chroma_ids=0x24eb720, chroma_rows=0x24eb770)
BASE = {'provia': 0, 'astia': 1, 'velvia': 3, 'pro-neg-std': 11, 'pro-neg-hi': 12, 'classic-chrome': 13,
        'eterna': 18, 'classic-neg': 19, 'bleach-bypass': 20}
SHARED_X100VI = [0, 3, 1, 11, 12, 13, 18, 19, 20]
SHARED_X100F = [0, 3, 1, 11, 12, 13]

# Recipe order = picker order (after ETERNA BLEACH BYPASS, before ACROS) = keys FIRST_KEY + i. The SETTINGS.JSN
# name is the slug with '_'; the HIDE FILMS id is lib/films/names.c's (17, 18) or the X70 file number.
FILMS = [
    dict(slug='nostalgic-neg', name='NOSTALGIC NEGATIVE', source='x100vi', x100vi=21, base='provia', id=17,
         description='Amber tinted highlights\nand rich shadow tone\nfor printed photo look'),
    dict(slug='reala-ace', name='REALA ACE', source='x100vi', x100vi=22, base='provia', id=18,
         description='Faithful color reproduction\nwith hard tonality suitable\nfor various scenes'),
    dict(slug='leica-x', name='LEICA X', source='x100f-leica', base='classic-chrome', id=213,
         description=gen.LEICA_DESCRIPTION),
    dict(slug='superia-400', name='SUPERIA 400', source='x100f-card', file='204SUP40.JSN', id=204),
    dict(slug='portra-400', name='PORTRA 400', source='x100f-card', file='206POR40.JSN', id=206, shift=(1, -1)),
    dict(slug='cinestill-800t', name='CINESTILL 800T NIGHT', source='x100f-card', file='214CS800.JSN', id=214,
         shift=(-2, 0), description='Tungsten film at 3200K:\nneutral under lamps,\nblue in daylight.'),
    dict(slug='kodak-gold-200', name='KODAK GOLD 200', source='x100f-card', file='215KG200.JSN', id=215, shift=(0, -3)),
    # FILM-LOOKS.md (2026-11-18): CINESTILL 800T DAY, NIGHT's film data without the baked shift (5000K default).
    dict(slug='cinestill-800t-day', name='CINESTILL 800T DAY', source='x100f-card', file='214CS800.JSN', id=216,
         description='CineStill 800T at 5000K:\nlab-scanned daylight,\nwarm lamps.'),
]
# The X-E4's own stock film, native there and an added film on the X-Pro3 (key 0x28, after the X-E4's 0x27): its data is
# the X-E4's (matrix/chroma rows by XE4.stock(20), curve and luma records in EBB_DATA), description the X-E4's own text.
EBB = dict(slug='bleach-bypass', name='ETERNA BLEACH BYPASS', source='xe4-stock', stored=20, base='eterna', id=16,
           description='This Film Simulation mode\napplies a Bleach Bypass\neffect to the ETERNA mode.\n'
                       'This creates a high-contrast\nand low-saturation look\nwhich gives a touch of profoundness,\n'
                       'loved by many filmmakers, which is\nperfect for a more dramatic edit.')
EBB_DATA = HERE / 'ebb_xe4.json'
# KO's film sims (decomp/mods/ko-film-sims): eight looks first made as SD cards, each relative to
# PROVIA (a transfer curve per channel and a matrix F, looks.json). Those cards applied them after the still's capture
# record was built on stock PROVIA; the record holds film_curve_select's knots 1..30 and film_matrix_row_read's output
# unchanged (emulator, provia_xpro3.json), so a recipe on PROVIA's slot with the looks applied to PROVIA's knots and
# matrix gives the still the record those cards made, and live view the same look. HIDE FILMS ids 217..224.
KO_LOOKS = MODS / 'ko-film-sims/looks.json'
PROVIA_DATA = HERE / 'provia_xpro3.json'
# Per-body outputs and stock tables. X-Pro3 2.00 (lib/films/xe4 README.md "X-Pro3"): film_slot_for_stored 0x1f362dc
# is the X-E4 map without stored 20 (19 cases), the selector switch 0x11b6808 the X-E4's, matrix ids 0x23fc7e8 (the
# normal table; +0x4a == 0x17 picks 0x23fc830, which differs only for slots 0..8, never a base here), matrix rows
# 0x23fc38c, chroma ids 0x23fa0a0, chroma rows 0x23fa130 (film_matrix_row_read 0x1f29a7c, film_chroma_base_read
# 0x1f23c68). Its films start at key 0x22 so every added film keeps its X-E4 key (looks.c, recipes).
BODIES = {
    'xe4-201': dict(label='X-E4 2.01', tables=TABLES, slots=SLOT, films=FILMS, c_out=C_OUT, labels_out=LABELS_OUT,
                    json_out=JSON_OUT, schema='xe4-film-recipes-v1', choice='xe4-choice'),
    'xpro3-200': dict(label='X-Pro3 2.00', tables=dict(matrix_ids=0x23fc7e8, matrix_rows=0x23fc38c,
                                                      chroma_ids=0x23fa0a0, chroma_rows=0x23fa130),
                      slots={k: v for k, v in SLOT.items() if k != 20}, films=FILMS + [EBB], first_key=0x20,
                      donor='xe4-201', ko=True,
                      c_out=HERE / 'films.generated.c',
                      labels_out=MODS / 'lib/films/picker/include/xpro3-200-xp4/film_labels_xpro3.generated.h',
                      json_out=MODS / 'lib/films/picker/xpro3-200-xp4/films.generated.json', schema='xpro3-film-recipes-v1',
                      choice='xpro3-200-xp4'),
}

# FILM-LOOKS.md: a film's baked WB shift (the X100F column of the per-body table: the X-E4 runs the X100F fit) is part
# of its look, multiplied into the matrix columns as the WB row's R / B gains scale the matrix input (X100F emulator
# gains per step, fcmodel.py; validated ΔE00 mean <= 0.016 against the WB row), so the user's WB SHIFT row starts at 0
# and adds on top. LEICA X's R+1 B-2 was already inside its calibrated matrix.
WB_GAIN_R, WB_GAIN_B = 1.0301, 1.0326


def bake_shift(matrix, shift):
    g = (WB_GAIN_R ** shift[0], 1.0, WB_GAIN_B ** shift[1])
    return [clamp13(matrix[3 * r + c] * g[c]) for r in range(3) for c in range(3)]


def transfer(v, curve, step):
    """A look's transfer curve at tone v (u14), as the cards computed it: linear
    between the points every `step` (a power of two), rounded half up, clamped to 0x3fff."""
    shift = step.bit_length() - 1
    v = min(v, 0x3fff)
    i, f = v >> shift, v & (step - 1)
    return min((curve[i] * (step - f) + curve[i + 1] * f + (step >> 1)) >> shift, 0x3fff)


def relative_matrix(f, m):
    """F x M in Q10, as the cards computed it: each sum + 0x200 shifted right 10
    (arithmetic), saturated to 16 bits."""
    out = []
    for i in range(3):
        for j in range(3):
            v = (f[3 * i] * m[j] + f[3 * i + 1] * m[3 + j] + f[3 * i + 2] * m[6 + j] + 0x200) >> 10
            out.append(max(-32768, min(32767, v)))
    return out


def ko_films():
    """KO's film sims, in their looks.json order (decomp/mods/ko-film-sims)."""
    return [dict(slug=look['slug'], name=look['name'], id=look['id'], source='ko-relative', base='provia',
                 description=look['description'], picker_text=look['picker_text'], look=look)
            for look in json.loads(KO_LOOKS.read_text())['looks']]


def sx12(v):
    """The stock builders' sign rule for a 16-bit store value: any of bits 12..15 set makes it negative."""
    v &= 0xffff
    return (v & 0xfff) - 0x1000 if v & 0xf000 else v


class XE4:
    def __init__(self, firmware='xe4-201', tables=TABLES, slots=SLOT):
        from fujimod import recovery
        from tools import firmware_registry as registry
        self.tables, self.slots, self.firmware = tables, slots, firmware
        source = registry.source_path(registry.load(firmware)).read_bytes()
        self.sha256 = hashlib.sha256(source).hexdigest()
        inverted = registry.invert(source)
        image = recovery.transform(inverted, recovery.recipe(firmware)['plan'])
        loader = next(i for i in image.manifest['layout'] if int(i['ram'], 16) == 0)
        if not loader['name'].startswith('loader') or not loader['source'].startswith('DAT '):
            raise ValueError('loader section does not start the partition image')
        partition = int(loader['source'].split()[1].rstrip(';'), 16)
        self.ram = image.data
        self.store = inverted[partition + 0xa0000:partition + 0xa0000 + 0x80000]

    def u32(self, address, count=1):
        return list(struct.unpack_from(f'<{count}I', self.ram, address))

    def cfg16(self, cfg_id):
        return self.store[cfg_id] | self.store[cfg_id + 1] << 8

    def stock(self, stored):
        slot = self.slots[stored]
        selector = SELECTOR[slot]
        matrix_row = self.store[self.u32(self.tables['matrix_ids'] + 4 * selector)[0]]
        chroma_row = self.store[self.u32(self.tables['chroma_ids'] + 4 * slot)[0]]
        if not 1 <= matrix_row <= 0x1f or not 1 <= chroma_row <= 0xf:
            raise ValueError(f'{self.firmware} stored {stored}: matrix row {matrix_row} / chroma row {chroma_row} '
                             'bypassed')
        matrix = [sx12(self.cfg16(i)) for i in self.u32(self.tables['matrix_rows'] + 0x24 * (matrix_row - 1), 9)]
        chroma = [sx12(self.cfg16(i)) for i in self.u32(self.tables['chroma_rows'] + 0x10 * (chroma_row - 1), 4)]
        return dict(stored=stored, slot=slot, selector=selector, matrix_row=matrix_row, chroma_row=chroma_row,
                    matrix=matrix, chroma=chroma)


def mapping(pairs):
    """Additive mean offset over (source vector, target vector) pairs, and its leave-one-out error."""
    offset = [sum(t[i] - v[i] for v, t in pairs) / len(pairs) for i in range(13)]
    loo = []
    for k in range(len(pairs)):
        rest = [p for j, p in enumerate(pairs) if j != k]
        o = [sum(t[i] - v[i] for v, t in rest) / len(rest) for i in range(13)]
        v, t = pairs[k]
        loo.append([abs(v[i] + o[i] - t[i]) for i in range(13)])
    return offset, dict(matrix=round(sum(sum(r[:9]) for r in loo) / (9 * len(loo)), 1),
                        chroma=round(sum(sum(r[9:]) for r in loo) / (4 * len(loo)), 1))


def clamp13(v):
    return max(-4096, min(4095, round(v)))


def refit(points, segments_from, segments):
    return gen.fit_standard(lambda x: gen.evaluate(segments_from, points, x), segments)


def generate(body='xe4-201'):
    cfg = BODIES[body]
    xe4 = XE4(body, cfg['tables'], cfg['slots'])
    donor = XE4(cfg['donor']) if cfg.get('donor') else None     # X-E4 rows of films this body has no slot for
    body_films = cfg['films'] + (ko_films() if cfg.get('ko') else [])
    first_key = cfg.get('first_key', FIRST_KEY)
    with_vi = any(f['source'] == 'x100vi' for f in body_films)
    engine, x100vi_sha = gen.x100vi_engine() if with_vi else (None, None)
    films = engine['films'] if with_vi else {}
    sources = json.loads(SOURCES.read_text())
    wanted = (set(SHARED_X100VI) if with_vi else set(SHARED_X100F)) | {BASE[b] for b in BASE if BASE[b] in cfg['slots']}
    stock = {s: (xe4 if s in cfg['slots'] else donor).stock(s) for s in sorted(wanted)}
    if any(f['source'] == 'xe4-stock' for f in body_films):
        stock[20] = donor.stock(20)
    vec = lambda s: gen.vector(s['matrix'], s['chroma'])
    vi_vec = lambda v: gen.vector(films[v]['colour_matrix']['coefficients']['q10'],
                                  gen.x100vi_store_order(films[v]['chroma_matrix']['coefficients']['q10_builder_order']))
    off_vi, loo_vi = mapping([(vi_vec(s), vec(stock[s])) for s in SHARED_X100VI]) if with_vi else (None, None)
    f_rows = sources['x100f_stock']['rows']
    off_f, loo_f = mapping([(gen.vector(f_rows[str(s)]['matrix'], f_rows[str(s)]['chroma']), vec(stock[s]))
                            for s in SHARED_X100F])
    recipes = []
    for i, film in enumerate(body_films):
        r = dict(slug=film['slug'], name=film['name'], key=first_key + i, id=film['id'], source=film['source'])
        luma = None
        base = film.get('base') or sources['documents'][film['file']]['base']
        segments = BASE_SEGMENTS.get(BASE[base], SEGMENTS)
        if film['source'] == 'x100vi':
            src = films[film['x100vi']]
            mapped = [clamp13(a + b) for a, b in zip(vi_vec(film['x100vi']), off_vi)]
            ids = src['tone'][0]['curve_ids_by_remap_slot'][0]
            curves = [engine['curves'][c] for c in ids]
            fits = [gen.fit_standard(lambda x, k=k: gen.evaluate(k['segment_exponents'], k['points_u14'], x), segments)
                    for k in curves]
            r.update(base=film['base'], matrix=mapped[:9], chroma=mapped[9:], keep=0, points=fits[0][0],
                     curve_error_u14=round(max(e for _, e in fits), 3), x100vi_curve_ids=list(ids))
            if len(set(ids)) > 1:
                r.update(points2=fits[1][0], points3=fits[2][0])
            bands = src['luma_bands'][0]
            if bands['enabled']:
                luma = (list(bands['boundaries']['raw']), list(bands['values']['corrections']),
                        list(bands['values']['gains_x256']))
            r['description'] = film['description']
        elif film['source'] == 'xe4-stock':
            ebb = json.loads(EBB_DATA.read_text())
            if tuple(ebb['segments']) != segments or ebb['segments'] != ebb['eterna_segments']:
                raise ValueError('EBB curve segments differ from ETERNA: refit the knots on the base segments')
            s = stock[film['stored']]
            if tuple(ebb['matrix_builder']) != tuple(s['matrix']):
                raise ValueError('EBB matrix: the store row differs from the stock builder output')
            r.update(base=film['base'], matrix=s['matrix'], chroma=s['chroma'], keep=0, points=ebb['points'],
                     curve_error_u14=0, description=film['description'])
            luma = (ebb['bounds'], ebb['corrections'], ebb['gains'], ebb['luma'])
        elif film['source'] == 'ko-relative':
            provia, s = json.loads(PROVIA_DATA.read_text()), stock[BASE['provia']]
            if tuple(provia['segments']) != segments:
                raise ValueError("PROVIA's curve segments differ from the stock header the knots are fitted on")
            if tuple(provia['matrix_builder']) != tuple(s['matrix']):
                raise ValueError("PROVIA's matrix: the builder output the looks multiply differs from the store row")
            # The cards remapped the still record's knots 1..30 and left knot 0 (PROVIA's 0) as it was.
            look = film['look']
            curves = [provia['points'][:1] + [transfer(v, curve, look['transfer']['step']) for v in provia['points'][1:]]
                      for curve in look['transfer']['channels']]
            r.update(base='provia', matrix=relative_matrix(look['matrix'], provia['matrix_builder']), chroma=s['chroma'],
                     keep=KEEP_LUMA, points=curves[0], points2=curves[1], points3=curves[2], curve_error_u14=0,
                     description=film['description'], picker_text=film['picker_text'])
        elif film['source'] == 'x100f-leica':
            lx = sources['leica_x']
            x100f = dict(matrix=lx['matrix'], chroma=lx['chroma'])
            mapped = [clamp13(a + b) for a, b in zip(gen.vector(lx['matrix'], lx['chroma']), off_f)]
            r.update(base=film['base'], matrix=mapped[:9], chroma=mapped[9:], keep=KEEP_CURVE | KEEP_LUMA | HIGHLIGHT_LOWER,
                     points=[0] * 31, curve_error_u14=0, x100f=x100f, description=film['description'])
        else:
            doc = sources['documents'][film['file']]
            conv = x100f_model.convert(doc)
            x100f = dict(matrix=conv['matrix'], chroma=conv['chroma'], points=conv['points'])
            if film['file'] == '204SUP40.JSN':
                sr = sources['superia_x100f_recipe']
                c = sr['chroma_design']
                x100f = dict(matrix=sr['matrix'], chroma=[c[0], c[3], c[1], c[2]], points=sr['points'],
                             points2=sr['points2'], points3=sr['points3'])
                luma = (sr['bounds'], sr['corrections'], sr['gains'])
            else:
                luma = (conv['bounds'], conv['corrections'], conv['gains'], conv['luma'])
            mapped = [clamp13(a + b) for a, b in zip(gen.vector(x100f['matrix'], x100f['chroma']), off_f)]
            fits = [refit(x100f[k], x100f_model.STD, segments) for k in ('points', 'points2', 'points3') if k in x100f]
            r.update(base=doc['base'], matrix=mapped[:9], chroma=mapped[9:], keep=0, points=fits[0][0],
                     curve_error_u14=round(max(e for _, e in fits), 3), x100f=x100f, file=film['file'],
                     description=film.get('description', doc['description']))
            if 'shift' in film:
                r.update(shift=list(film['shift']), matrix_unshifted=r['matrix'],
                         matrix=bake_shift(r['matrix'], film['shift']))
            if len(fits) == 3:
                r.update(points2=fits[1][0], points3=fits[2][0])
        if luma:     # (bounds, corrections, gains[, enabled]): an X100F card film keeps its flag (KODAK GOLD 200: 0)
            r.update(luma=luma[3] if len(luma) > 3 else 1, bounds=list(luma[0]), corrections=list(luma[1]),
                     gains=list(luma[2]))
        else:
            r.update(luma=0, bounds=[0, 0, 0, 0], corrections=[0] * 5, gains=[256] * 5)
        r['base_stored'] = BASE[r['base']]
        r['segments'] = list(segments)
        r['slot'] = cfg['slots'][r['base_stored']]
        recipes.append(r)
    calibration = dict(x100f=dict(method='x100f + mean(x-e4 - x100f) over stored ' + ', '.join(map(str, SHARED_X100F)),
                                  offset=[round(o, 1) for o in off_f], leave_one_out_mean_abs=loo_f))
    if with_vi:
        calibration = dict(x100vi=dict(method='x100vi + mean(x-e4 - x100vi) over stored ' +
                                       ', '.join(map(str, SHARED_X100VI)),
                                       offset=[round(o, 1) for o in off_vi], leave_one_out_mean_abs=loo_vi), **calibration)
    if body == 'xe4-201':
        inputs = dict(xe4_201=xe4.sha256, x100vi_131=x100vi_sha, x100f_sources=sources['source'])
    else:
        inputs = {body.replace('-', '_'): xe4.sha256, 'x100f_sources': sources['source']}
        if cfg.get('ko'):
            inputs.update(ko_looks=hashlib.sha256(KO_LOOKS.read_bytes()).hexdigest(),
                          provia=hashlib.sha256(PROVIA_DATA.read_bytes()).hexdigest())
        if donor:
            inputs.update(xe4_201=donor.sha256)
        if with_vi:
            inputs.update(x100vi_131=x100vi_sha)
        calibration['x100f']['method'] = calibration['x100f']['method'].replace('x-e4', body)
    return dict(schema=cfg['schema'], inputs=inputs, calibration=calibration,
                curve=dict(segments=list(SEGMENTS), classic_neg_segments=list(CN_SEGMENTS), knots=31),
                stock=[stock[s] for s in sorted(stock)], films=recipes)


def nums(values):
    return ', '.join(str(v) for v in values)


def render_c(receipt, body='xe4-201'):
    head = (['/* Generated by lib/films/xe4/generate_xe4.py from the registered X-E4 2.01 and X100VI 1.31',
             ' * firmware and the X100F sources (x100f_films.json). Do not edit. */'] if body == 'xe4-201' else
            [f"/* Generated by lib/films/picker/xpro3-200-xp4/generate_xe4.py --body {body} from the registered {BODIES[body]['label']}",
             ' * firmware and the X100F sources (x100f_films.json). Do not edit. */'])
    lines = head + ['#include "film_xe4.h"', '',
             'const struct xe4_film_recipe xe4_film_recipes[XE4_FILM_COUNT] = {']
    for r in receipt['films']:
        channels = 'points2' in r
        lines.append(f"    /* {r['name']} ({r['source']}; base {r['base']}, stored {r['base_stored']}, slot {r['slot']}) */")
        lines.append(f"    {{ {r['key']}, {r['base_stored']}, {r['slot']}, {r['keep']}, {r['luma']}, {int(channels)}, "
                     f"{{ {nums(r['segments'])} }}, {{ {nums(r['bounds'])} }},")
        lines.append(f"      {{ {nums(r['matrix'])} }},")
        lines.append(f"      {{ {nums(r['chroma'])} }},")
        lines.append(f"      {{ {nums(r['corrections'])} }}, {{ {nums(r['gains'])} }},")
        lines.append(f"      {{ {nums(r['points'])} }}" + (',' if channels else ' },'))
        if channels:
            lines.append(f"      {{ {nums(r['points2'])} }},")
            lines.append(f"      {{ {nums(r['points3'])} }} }},")
    lines += ['};', '']
    return '\n'.join(lines)


# The picker's description plate wraps one string over two lines (about 21 characters each, as stock's "Ideal for a wide /
# range of subjects"); a newline ends the text there, so these are single complete sentences, no colon (the films' own
# multi-line descriptions stay in the film data).
# The plate draws ONE line, full size up to 32 characters; longer text is squeezed to narrower letters (up to about 46, blank
# past that) and a newline ends the text, so every plate string is at most 32 characters (one line, one letter width).
PLATE_MAX = 32
PLATE_TEXT = {
    "nostalgic-neg": "Amber highlights, rich shadows",
    "reala-ace": "Faithful color, hard tonality",
    "leica-x": "Rich warm color, soft highlights",
    "superia-400": "Green shadows and punchy color",
    "portra-400": "Warm skin tones, soft contrast",
    "cinestill-800t": "3200K tungsten, blue in daylight",
    "kodak-gold-200": "Warm consumer color negative",
    "cinestill-800t-day": "5000K daylight, warm under lamps",
    "bleach-bypass": "High contrast, low saturation"
}


def c_text(s):
    return json.dumps(s)


def render_labels(receipt, body='xe4-201'):
    head = (['/* Generated by lib/films/xe4/generate_xe4.py. Do not edit. The X-E4 2.01 rows of the shared stock',
             ' * choice: the added films (names and descriptions as our X100F cards show them), then the card films',
             ' * (hidden, no_cards.c). Artwork: lib/films/xe4-icons (film_xe4_artwork.h). */'] if body == 'xe4-201' else
            [f"/* Generated by lib/films/picker/xpro3-200-xp4/generate_xe4.py --body {body}. Do not edit. The {BODIES[body]['label']} rows",
             ' * of the shared stock choice: the added films, then the card films (hidden, no_cards.c). Artwork:',
             ' * film_xe4_artwork.h (lib/films/picker/include/xpro3-200-xp4). */'])
    lines = head + [
             '#include "xpp_menu_stock.h"', '#include "film_xe4.h"', '#include "film_xe4_artwork.h"', '',
             'extern struct xpp_menu_text film_card_names[XE4_FILM_CARDS], film_card_details[XE4_FILM_CARDS];', '']
    for r in receipt['films']:
        n = r['slug'].replace('-', '_')
        lines.append(f"XPP_MENU_TEXT(film_xe4_name_{n}, {c_text(r['name'])});")
        plate = r.get('picker_text') or PLATE_TEXT.get(r['slug'], r['description'].replace('\n', ' '))
        assert len(plate) <= PLATE_MAX, f"{r['slug']}: plate text over {PLATE_MAX} characters ({len(plate)})"
        lines.append(f"XPP_MENU_TEXT(film_xe4_description_{n}, {c_text(plate)});")
    lines += ['', 'XPP_MENU_TEXT(film_xe4_name_cinestill_800t_parent, "CINESTILL 800T");',
              'XPP_MENU_TEXT(film_xe4_child_cinestill_800t_night, "NIGHT");',
              'XPP_MENU_TEXT(film_xe4_child_cinestill_800t_day, "DAY");',
              'const struct xpp_menu_text *const film_fold_text[3] = {',
              '    &film_xe4_name_cinestill_800t_parent,',
              '    &film_xe4_child_cinestill_800t_night,',
              '    &film_xe4_child_cinestill_800t_day,',
              '};']
    lines += ['', 'const struct xpp_menu_stock_label film_labels[XE4_FILM_COUNT + XE4_FILM_CARDS] = {']
    for r in receipt['films']:
        n = r['slug'].replace('-', '_')
        lines.append(f"    {{ &film_xe4_name_{n}, &film_xe4_description_{n}, FILM_XE4_ARTWORK({n}) }},")
    for k in range(10):
        lines.append(f"    {{ &film_card_names[{k}], &film_card_details[{k}], FILM_CARD_ARTWORK({k}) }},")
    lines += ['};', '']
    return '\n'.join(lines)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--check', action='store_true')
    parser.add_argument('--body', default='xpro3-200', choices=sorted(BODIES))
    args = parser.parse_args(argv)
    cfg = BODIES[args.body]
    receipt = generate(args.body)
    outputs = {cfg['c_out']: render_c(receipt, args.body), cfg['labels_out']: render_labels(receipt, args.body),
               cfg['json_out']: json.dumps(receipt, indent=1) + '\n'}
    stale = [p.name for p, t in outputs.items() if not p.exists() or p.read_text() != t]
    if args.check:
        if stale:
            raise SystemExit('stale: ' + ', '.join(stale))
        return 0
    for path, text in outputs.items():
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)
    print(json.dumps(receipt['calibration']))
    for r in receipt['films']:
        print(r['name'], r['base'], r['slot'], r['matrix'], r['chroma'], r['curve_error_u14'])
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
