"""FILM SIMULATION picker descriptions: every film's text, font and contrast.

One guide per menu theme walks the SHOOTING MENU film picker over every row:
the stock films, the films this mod adds, ACROS (+Ye/R/G) among them
(descriptions.json), and LEICA X (its film file's description field). On each
row the selected film's description must be drawn with the expected lines,
in the stock help font (plain Unicode text, as stock's own descriptions; the
narrow fixed-pitch 0xe100+byte glyphs looked wrong on the camera), at full horizontal scale within the panel's text width, and
readable: on the OSD plane (the panel is translucent over live view),
composited over black and over white, its glyphs differ from the panel by
at least MIN_LUMA in luma, or by as much as the theme's stock descriptions.

Every row gets a screenshot step first and the checks are collected, so a
failing build still records every film's description for review.
"""
from tools.walkthroughs.card_json import card_json
import json
from pathlib import Path

import numpy as np
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.target import built
from tools.walkthroughs.fixtures import SETTINGS, card_files
from tools.walkthroughs.films.catalog import catalog
from tools.walkthroughs.films.choices import drawn_labels, film_setting
from tools.walkthroughs.films.leica_x import FILM
from tools.walkthroughs.films.observe import wait_loaded
from tools.walkthroughs.menu_style import offered, stock_offered

ROOT = Path(__file__).resolve().parents[4]
THEMES = ('stock', 'x100vi', 'cupertino', 'teenage', 'eva01')
# Stock X70 descriptions, unchanged by the mods.
STOCK = {
    0: ['Ideal for a wide', 'range of subjects'],
    3: ['Vibrant reproduction,', 'ideal for landscape', 'and nature'],
    1: ['Softer color and', 'contrast for', 'a more subdued look'],
    13: ['Soft color and enhanced', 'shadow contrast', 'for a calm look'],
    12: ['Ideal for portrait', 'with slightly', 'enhanced contrast.'],
    11: ['Ideal for portrait', 'with soft gradations', 'and skin tones.'],
    7: ['Shoots in', 'black and white.'],
    9: ['Slightly enhances', 'contrast and', 'darkens skies.'],
    8: ['Enhances contrast', 'and darkens skies', 'considerably.'],
    10: ['Produces pleasing', 'skin tones', 'in portrait.'],
    5: ['Shoots in', 'sepia tone.'],
}
WIDTH = 22          # FILM_DESCRIPTION_WIDTH
TEXT_WIDTH = 280    # panel text width, pane units (stock's longest line: 243)
MIN_LUMA = 70       # menu-theme contrast walkthrough's text/plate minimum
MIN_GLYPH_FRACTION = 0.02


def added_descriptions(builtins):
    table = card_json((ROOT/'decomp/mods/lib/films/descriptions.json').read_text())['films']
    return {film.value: table[film.slug.replace('_', '-')] for film in builtins if film.value >= 14}


def wrap(text, width=WIDTH):
    """lib/film-storage document.c's panel lines: words wrap at `width`, '\\n' breaks, three lines."""
    lines, space = [[]], -1
    for ch in text:
        line = lines[-1]
        if ch == '\n':
            if len(lines) == 3:
                break
            lines.append([])
            space = -1
            continue
        if ord(ch) < 32 or (ord(ch) & 192) == 128:
            continue
        ch = '?' if ord(ch) >= 128 else ch
        if ch == ' ' and not line:
            continue
        if len(line) == width:
            if ch == ' ':
                if len(lines) == 3:
                    break
                lines.append([])
                space = -1
                continue
            moved = line[space + 1:] if space >= 0 else []
            del line[space if space >= 0 else len(line):]
            if len(lines) == 3:
                break
            lines.append(list(moved))
            space, line = -1, lines[-1]
        if ch == ' ':
            space = len(line)
        line.append(ch)
    if not lines[-1]:
        lines.pop()
    return [''.join(line) for line in lines]


def card_film_files():
    """The LEICA X film file CARD FILMS ships."""
    return {'FUJIMOD/FILMS/' + FILM.name: FILM.read_bytes()}


def card_documents():
    return {int(Path(path).name[:3]): card_json(data) for path, data in card_film_files().items()}


def card_descriptions():
    return {ident: wrap(document['description']) for ident, document in card_documents().items()}


def luma(rgb):
    rgb = np.asarray(rgb, dtype=float)
    return rgb[..., 0] * .299 + rgb[..., 1] * .587 + rgb[..., 2] * .114


def legibility(rgba, box):
    """Panel color, glyph share and glyph/panel luma difference in a box of
    the OSD plane, composited over black and over white (the panel is
    translucent): the worst of the two."""
    x0, y0, x1, y1 = box
    area = rgba[max(y0, 0):y1, max(x0, 0):x1].reshape(-1, 4).astype(float)
    colors, counts = np.unique(area, axis=0, return_counts=True)
    paper = colors[counts.argmax()]
    apart = area[np.abs(area - paper).max(axis=1) >= 48]
    if not len(apart):
        return dict(paper=paper.tolist(), glyphs=0.0, contrast=0.0)
    contrast = []
    for ground in (0, 255):
        def over(rgba):
            alpha = rgba[..., 3:4] / 255
            return rgba[..., :3] * alpha + ground * (1 - alpha)
        # The glyph interiors: the decile furthest from the paper.
        difference = np.abs(luma(over(apart)) - luma(over(paper)))
        contrast.append(float(np.percentile(difference, 90)))
    return dict(paper=paper.tolist(), glyphs=len(apart) / len(area), contrast=min(contrast))


def drawn_description(camera, lines):
    """The text objects drawing `lines`, with raw code units and geometry."""
    objects = drawn_labels(camera)
    return [next((o for o in objects if o['text'].strip() == line), None) for line in lines]


def check_row(camera, guide, theme, film, name, expected, failures):
    drawn = drawn_description(camera, expected)
    row = dict(film=name, value=film.value, expected=expected,
               drawn=[o and {k: o[k] for k in ('text', 'x', 'y', 'width', 'height', 'clip_x',
                                                'clip_width', 'scale_x', 'byte_font')} for o in drawn])
    guide.report.setdefault('descriptions', []).append(row)
    missing = [line for line, o in zip(expected, drawn) if o is None]
    if missing:
        others = sorted({o['text'] for o in drawn_labels(camera)})
        failures.append((theme, name, 'description not drawn', missing, others))
        return
    for o in drawn:
        if o['byte_font']:
            failures.append((theme, name, 'fixed-pitch byte glyphs, not the help font', o['text']))
        if o['scale_x'] != 100 or o['width'] > TEXT_WIDTH:
            failures.append((theme, name, 'line squeezed or wider than the panel', o))
    from tools.walkthroughs.framing.outcomes import _graphics
    rgba, = _graphics(camera)
    # Pad right: glyph ink can start a few pixels after the object's x.
    box = [min(o['x'] for o in drawn), min(o['y'] for o in drawn),
           max(o['x'] + o['width'] for o in drawn) + 32, max(o['y'] + o['height'] for o in drawn)]
    measured = legibility(rgba, box)
    row.update(box=box, **measured)
    if measured['glyphs'] < MIN_GLYPH_FRACTION:
        failures.append((theme, name, 'no description glyphs on the OSD', measured))
    return row


def walk(camera, guide, theme):
    linked = catalog(camera)
    # The image's built-in films are the target's (lib/films target_films.json).
    offered = {film.value for film in linked.builtins}
    expected = {value: lines for value, lines in STOCK.items() if value in offered}
    expected.update(added_descriptions(linked.builtins))
    # Card films are listed while card-films is built and not hidden (a profile can hide it).
    available = {row['name'] for row in camera.inventory.manifest['availability'] if row['available']}
    cards_shown = 'card-films' in available and camera.word('film_cards_enabled') != 0
    # Without the SD card loader only the build's built-in card films are listed.
    shown = None if linked.loads_cards else {film.value for film in linked.builtin_cards}
    cards = {ident: lines for ident, lines in card_descriptions().items()
             if shown is None or ident in shown}
    if cards_shown:
        wait_loaded(camera, sorted(cards))
        expected.update(cards)
    by_key = {film.key: film for film in linked.films}
    names = {ident: document['name'] for ident, document in card_documents().items()}
    camera.return_to_shooting()
    row = film_setting(camera)
    with guide.step(t'Choose {row.path()}'):
        camera.select_menu_item(row)
    camera.open_menu_item(row)
    rows = [by_key[row['value']] for row in camera.menu()['raw_items']]
    assert {film.value for film in rows} == set(expected), \
        ('Picker rows differ from the description table', [film.value for film in rows], sorted(expected))
    failures, measured = [], {}
    for index, film in enumerate(rows):
        name = names.get(film.value, film.label)
        current = next(i for i, row in enumerate(camera.menu()['raw_items'])
                       if row['value'] == camera.menu()['selected_item']['value'])
        camera.until('up' if index < current else 'down',
                     lambda menu: menu['selected_item']['value'] == film.key, len(rows) + 1)
        lines = expected[film.value]
        try:
            camera.wait_until(lambda: all(drawn_description(camera, lines)),
                              f'{name} description drawn', seconds=3)
        except Exception:      # recorded below; keep walking for the review screenshots
            pass
        with guide.step(f'{theme.upper()}: {name}', hold=1):
            pass
        row = check_row(camera, guide, theme, film, name, lines, failures)
        if row and 'contrast' in row:
            measured[film.value] = (name, row['contrast'])
    camera.press('back')
    camera.return_to_shooting()
    # Added films are at least as readable as the theme's stock descriptions
    # (or MIN_LUMA, whichever is lower).
    stock = [contrast for value, (_, contrast) in measured.items() if value in STOCK]
    floor = min([MIN_LUMA] + stock)
    guide.report['description_contrast_floor'] = floor
    failures += [(theme, name, 'description contrast below stock', contrast, floor)
                 for value, (name, contrast) in measured.items()
                 if value not in STOCK and contrast < floor]
    assert stock, 'No stock description measured'
    assert not failures, failures


def _theme(option):
    settings = {'films': {'hidden': []}, 'menu': {'style': THEMES[option]}}

    @card_files({**card_film_files(), SETTINGS: json.dumps(settings).encode()})
    @walkthrough(f'Film descriptions in the help font, {THEMES[option].upper()} theme')
    def descriptions(camera, guide):
        assert camera.word('x70_menu_style_selected') == option
        walk(camera, guide, THEMES[option])
    descriptions.walkthrough_factory = True
    return descriptions


# Each guide asserts its saved style loaded: only where MENU STYLE offers it
# (a Focalized-only build offers neither STOCK nor a theme).
default = stock_offered(_theme(0))
# The other themes exist only where menu-theme is built (lib/menu-setup).
if built('menu-theme'):
    x100vi = offered(1, _theme(1))
    cupertino = offered(2, _theme(2))
    teenage = offered(3, _theme(3))
    eva01 = offered(4, _theme(4))
