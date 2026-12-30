"""FILM SIMULATION choices on the X-T20, whose added and SD card films stand on stock PROVIA.

lib/films' X-Processor Pro choice (decomp/mods/lib/films/picker/xpp/choice.c) lists each added film and
each loaded card film as an extra key of the stock picker and keeps the stock setting at PROVIA.
A guide picks the film with native input, then reads the color block and the still's parameters
that the firmware built for the image pipeline: they must hold the film's own matrix, chroma and
tone. The X-T20 2.11 addresses are those of decomp/mods/film-sims/xpp/tests/film_camera.py.
Everything here reads guest memory; nothing executes or writes.
"""
from dataclasses import dataclass
from functools import cache
from io import BytesIO
import json
from pathlib import Path
import struct

import numpy as np
from PIL import Image

from .catalog import Film

ROOT = Path(__file__).resolve().parents[3]
FIRMWARE = 'xt20-211'
PHOTO_SIZE = (6000, 4000)                   # L 3:2, the size this body starts with
KEEP_CURVE = 4                              # film_xt20.h: the recipe keeps its stock film's curve
CARD_ACTIVE = 0xff                          # film_sims_active while a card film is processed
FILM_MODE_TAG = 0x1401
BLOCK, BLOCK_BYTES = 0x1a52198, 0x320       # color block of the live view and of each still
STILL, STILL_BYTES = 0x1d0771c, 0x340       # parameters of the still's own build
MOVIE_DRIVE, MOVIE_MODE = 0x1baaa64, 0x2c   # movie_drive, and its value with the drive dial on MOVIE
STORED_FILM = tuple(bank + 0x124 for bank in (0x114c36c, 0xfd30a0, 0x11d5d80))
RECIPE_BYTES, RECIPE_POINTS = 224, 54       # struct xt20_film_recipe
FIRST_ADDED = 0x20                          # film_body_xt20.h FILM_BODY_FIRST
NOTHING = 0x7ffffffe                        # film_conv_table: a row of no stored film


@dataclass(frozen=True)
class StockFilm:
    slug: str
    label: str
    key: int
    group: int | None = None                # the picker row whose child list holds the film


# Picker keys (film_menu.generated.c). The stored value of each is film_conv_table's.
STOCK = (
    StockFilm('provia', 'PROVIA / STANDARD', 0), StockFilm('velvia', 'Velvia / VIVID', 3),
    StockFilm('astia', 'ASTIA / SOFT', 1), StockFilm('classic_chrome', 'CLASSIC CHROME', 14),
    StockFilm('pro_neg_hi', 'PRO Neg. Hi', 13), StockFilm('pro_neg_std', 'PRO Neg. Std', 12),
    StockFilm('monochrome', 'MONOCHROME', 8, 7), StockFilm('mono_ye', 'MONOCHROME + Ye FILTER', 10, 7),
    StockFilm('mono_r', 'MONOCHROME + R FILTER', 9, 7), StockFilm('mono_g', 'MONOCHROME + G FILTER', 11, 7),
    StockFilm('sepia', 'SEPIA', 5),
    StockFilm('acros', 'ACROS', 16, 15), StockFilm('acros_ye', 'ACROS+Ye FILTER', 18, 15),
    StockFilm('acros_r', 'ACROS+R FILTER', 17, 15), StockFilm('acros_g', 'ACROS+G FILTER', 19, 15),
)
BY_SLUG = {film.slug: film for film in STOCK}
WARM_CHROME = Film('leica_x', 'WARM CHROME', 24, 0x26)      # the X-T20's added film of its own
# The maker note names the stock setting: this port has no FilmMode of its own (lib/films/picker/xpp/README.md).
PROVIA_MODE = 0


def selects_films(camera):
    """Whether this image offers its films as extra keys of the stock picker."""
    return 'film_choice_key' in camera.symbols


def built_choices(symbols):
    """The same question of a build's symbols, for guide factories."""
    return symbols is not None and 'film_choice_key' in symbols


@cache
def recipes():
    """The added films' recipes by slug, in picker order, from the generator's own record."""
    path = ROOT / 'decomp/mods/lib/films/xt20/films.generated.json'
    return {film['slug'].replace('-', '_'): film for film in json.loads(path.read_text())['films']}


def _checked(camera):
    if camera.catalog.firmware_id != FIRMWARE:
        raise ValueError(f'{camera.catalog.firmware_id}: the film color block is located on {FIRMWARE} only')


# Observation

def _memory(camera, address, size):
    return bytes(camera.board.read_memory(address, size, 0))


def _s13(value):
    value &= 0x1fff
    return value - 0x2000 if value & 0x1000 else value


def color(camera):
    """The color block's matrix, chroma (in store order) and three tone slots."""
    _checked(camera)
    block = _memory(camera, BLOCK, BLOCK_BYTES)
    words = struct.unpack_from('<12H', block, 0x54)
    chroma = [_s13(value) for value in struct.unpack_from('<4H', block, 0x124)]
    return dict(matrix=[_s13(words[at]) for at in (0, 1, 2, 4, 5, 6, 8, 9, 10)],
                chroma=[chroma[at] for at in (0, 2, 1, 3)],
                tone=[[value & 0x3fff for value in struct.unpack_from('<28H', block, at)]
                      for at in (0x6c, 0xa8, 0xe4)])


def still_color(camera):
    """The matrix and first tone slot of the last still's own build."""
    _checked(camera)
    still = _memory(camera, STILL, STILL_BYTES)
    return dict(matrix=list(struct.unpack_from('<9h', still, 0x12a)),
                tone=[value & 0x3fff for value in struct.unpack_from('<28H', still, 0x13c)])


def stored_films(camera):
    """The stock film setting in its three banks."""
    return {_memory(camera, address, 1)[0] for address in STORED_FILM}


def stored_value(camera, key):
    """The stored film value of a stock picker key, from the firmware's conversion table."""
    value = camera.word(camera.stock_address('film_conv_table') + 16 * key)
    assert value != NOTHING, ('No stored film for picker key', key)
    return value


def film_mode(payload):
    """The FilmMode of a photograph's Fujifilm maker note."""
    with Image.open(BytesIO(payload)) as image:
        note = image.getexif().get_ifd(0x8769).get(0x927c, b'')
    assert note[:8] == b'FUJIFILM', 'The photograph has no Fujifilm maker note'
    offset, = struct.unpack_from('<I', note, 8)
    count, = struct.unpack_from('<H', note, offset)
    rows = (struct.unpack_from('<HHII', note, offset + 2 + 12 * at) for at in range(count))
    modes = [value & 0xffff for tag, kind, length, value in rows if (tag, kind, length) == (FILM_MODE_TAG, 3, 1)]
    assert len(modes) == 1, ('Maker note FilmMode', modes)
    return modes[0]


# Input

def _film_row(camera):
    from tools.walkthroughs.target import stock_setting_row
    return stock_setting_row('ui_shooting_menu_node', 'UI_SETP_FILM_SIM', firmware=camera.catalog.firmware_id)


def choose(camera, guide, key, label, *, group=None):
    """Pick a row of FILM SIMULATION with native input and return to the shooting screen.

    `group` is the row (ACROS, MONOCHROME) whose own list holds `key` in stock's picker; Focalized
    UI's picker lists the filters themselves."""
    row = _film_row(camera)
    camera.return_to_shooting()
    with guide.step(t'Choose {row.path()}'):
        camera.open_menu_item(row)
    with guide.step(f'Choose {label}'):
        if group is not None and camera.select_menu_option_if_available(group):
            camera.press('right')
        assert camera.select_menu_option_if_available(key), ('FILM SIMULATION does not list', label, camera.menu())
    camera.press('menu')
    camera.return_to_shooting()


# Films

@dataclass(frozen=True)
class Choice:
    """One film of the picker and what the image pipeline must hold for it."""
    label: str
    key: int
    active: int                             # film_sims_active
    expected: dict | None                   # matrix, chroma, tone; None for a stock film
    group: int | None = None


def stock_choice(slug):
    film = BY_SLUG[slug]
    return Choice(film.label, film.key, 0, None, film.group)


def added_choice(slug, stock):
    """An added film. `stock` is the color of the stock film its recipe is based on."""
    index = list(recipes()).index(slug)
    recipe = recipes()[slug]
    tone = [recipe[name] if name in recipe else recipe['points'] for name in ('points', 'points2', 'points3')]
    if recipe.get('keep', 0) & KEEP_CURVE:
        tone = stock['tone']
    label = WARM_CHROME.label if slug == WARM_CHROME.slug else recipe['name']
    return Choice(label, FIRST_ADDED + index, index + 1,
                  dict(matrix=recipe['matrix'], chroma=recipe['chroma'], tone=tone))


def card_choice(camera, ident, document, stock):
    """A loaded card film: its document's own groups over PROVIA's (`stock`)."""
    from tools.walkthroughs.films.observe import loaded_ids
    loaded = loaded_ids(camera)
    assert camera.word('film_card_shown') == len(loaded), (camera.word('film_card_shown'), loaded)
    assert document['base'] == 'provia' and not set(document) & {'tone_curve', 'luma'}, document
    expected = dict(stock, **{name: document[name] for name in ('matrix', 'chroma') if name in document})
    return Choice(document['name'], FIRST_ADDED + len(recipes()) + loaded.index(ident), CARD_ACTIVE, expected)


def base_color(camera, guide, slug='provia'):
    """Select a stock film and return the color its live view uses."""
    film = stock_choice(slug)
    choose(camera, guide, film.key, film.label, group=film.group)
    assert_live(camera, guide, film)
    return color(camera)


def assert_live(camera, guide, film):
    """The film is selected, and the live view is processed with it."""
    # An added or card film stands on PROVIA; a stock film is the setting itself.
    stored = 0 if film.active else stored_value(camera, film.key)

    def applied():
        return (stored_films(camera) == {stored} and camera.word('film_sims_active') == film.active
                and camera.word('film_choice_key') == (film.key if film.active else 0)
                and (film.expected is None or color(camera) == film.expected))
    with guide.step(f'View {film.label} in shooting', hold=2):
        try:
            camera.wait_until(applied, f'{film.label} in the live view', seconds=5)
        except TimeoutError as error:
            raise AssertionError(dict(film=film, stored=stored_films(camera), active=camera.word('film_sims_active'),
                                      key=camera.word('film_choice_key'), color=color(camera))) from error


def photograph(camera, guide, film, *, stock=None):
    """Take a photograph with the film, then review it in playback and on its information page.

    `stock` is PROVIA's color, which a film of its own must differ from."""
    camera.prepare_still_capture()
    assert_live(camera, guide, film)
    if stock is not None:
        assert color(camera) != stock, (film.label, 'leaves PROVIA on screen')
    photo = camera.take_photo()
    with guide.step('View the captured photograph'):
        assert tuple(photo['dimensions']) == PHOTO_SIZE
        if film.expected is not None:
            still = still_color(camera)
            assert still['matrix'] == film.expected['matrix'], (film.label, still)
            assert still['tone'] == film.expected['tone'][0], (film.label, still)
        payload = camera.card_file(photo['path'])
        if film.active:
            assert film_mode(payload) == PROVIA_MODE, (film.label, hex(film_mode(payload)))
        with Image.open(BytesIO(payload)) as image:
            image.draft('RGB', (image.width // 8, image.height // 8))
            pixels = np.asarray(image.convert('RGB'), dtype=float)
        assert pixels.std() > 12, 'The photographed scene is empty or flat'
    with guide.step(f'View {film.label} in playback', hold=2):
        playback = camera.enter_playback(photo)
        assert playback['path'] == photo['path'] and tuple(playback['dimensions']) == PHOTO_SIZE
    with guide.step('View the photograph information'):
        information = camera.show_photo_information()
        assert information['path'] == photo['path'] and tuple(information['dimensions']) == PHOTO_SIZE
    camera.return_to_shooting()
    return photo


def film_base(camera, slug):
    """The stock film an added film's recipe keeps groups of: PROVIA, or CLASSIC CHROME."""
    base = recipes()[slug]
    if not base.get('keep', 0) & KEEP_CURVE:
        return 'provia'
    # Classic Chrome is the one stock film a recipe keeps groups of (stored value 13).
    assert base['base'] == stored_value(camera, BY_SLUG['classic_chrome'].key)
    return 'classic_chrome'


def film_choice(camera, slug, stock):
    """A stock or added film. `stock` holds the color of each film a recipe may be based on."""
    return stock_choice(slug) if slug in BY_SLUG else added_choice(slug, stock[film_base(camera, slug)])


def named_choice(camera, guide, slug, *, card=None):
    """A film and PROVIA's color, which it is based on. `card` is `(ID, document)` for a card film."""
    provia = base_color(camera, guide)
    if card is not None:
        film = card_choice(camera, *card, provia)
    elif slug in BY_SLUG:
        film = stock_choice(slug)
    else:
        base = film_base(camera, slug)
        stock = provia if base == 'provia' else base_color(camera, guide, base)
        film = added_choice(slug, stock)
    return film, provia


def film_and_photograph(camera, guide, slug, *, card=None):
    """The whole choice: PROVIA first, then the film, its live view and its photograph."""
    film, provia = named_choice(camera, guide, slug, card=card)
    if slug == 'provia':
        # Selecting PROVIA is a change only from another film.
        base_color(camera, guide, 'velvia')
    choose(camera, guide, film.key, film.label, group=film.group)
    return photograph(camera, guide, film, stock=None if slug == 'provia' else provia)


# Movies

def turn_to_movie(camera, guide):
    """Turn the drive dial to MOVIE. The emulated camera does not record, and its firmware, stock
    too, stops answering once the dial leaves MOVIE, so this is the last step a guide takes there."""
    with guide.step('Turn the drive dial to MOVIE'):
        camera.set_dial('drive_dial', 'movie')
        camera.wait_until(lambda: camera.word(MOVIE_DRIVE) == MOVIE_MODE, 'movie live view', seconds=5)
