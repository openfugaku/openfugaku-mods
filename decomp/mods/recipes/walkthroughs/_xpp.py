"""EDIT/SAVE CUSTOM SETTING on X-Processor Pro bodies.

The recipes UI there (decomp/mods/recipes/xpp) fills its pages as they open and declares no
menu record for their rows, so a guide finds each row by the caption the menu shows. The
catalog is published in the `rx_` symbols instead of the X70 family's `recipes_` ones."""
from tools.focalized_ui.drawn_text import drawn_texts
from tools.walkthroughs import saved_settings
from tools.walkthroughs.films.xpp import STORED_FILM, stored_films
from tools.walkthroughs.target import built_symbols_or_none

IMAGE_QUALITY_PAGE = 46
ROOT_CAPTION = 'EDIT/SAVE CUSTOM SETTING'
NONE = 0xffffffff
FILM_OFFSET, SETTINGS_BYTES = 0x124, 0x700  # films.xpp STORED_FILM: the film within a settings bank


def is_xpp(camera):
    return 'rx_state' in camera.symbols


def hero_row(name, *, xpp='recipes_list'):
    """The menu record a hero guide names: `name`, or `xpp`, a row the X-Processor Pro
    build declares: LOAD RECIPE for the recipes pages."""
    symbols = built_symbols_or_none()
    return xpp if symbols and 'rx_state' in symbols else name


def shown(camera):
    return drawn_texts(camera.board, camera.symbols)


def labels(camera):
    return list(camera.native_menu_labels().values())


def choose(camera, guide, *captions, button='menu'):
    """Focus the row with one of `captions` on the page shown, then press `button`."""
    with guide.step(f'Choose {captions[0]}'):
        camera.select_native_menu_label(*captions)
    camera.press(button)


def wait_shown(camera, text, *, seconds=10):
    camera.wait_until(lambda: text in shown(camera), f'{text} on screen', seconds=seconds)


def open_root(camera, guide):
    with camera._input():
        camera._open_menu_root(IMAGE_QUALITY_PAGE)
    choose(camera, guide, ROOT_CAPTION, button='right')
    camera.wait_until(lambda: 'UNSELECT' in labels(camera), 'the custom setting page', seconds=10)
    wait_shown(camera, 'SAVE CURRENT AS NEW')


def open_favorite(camera, guide, slot):
    """Open the page of the setting pinned to C1-C7's `slot` from the root page."""
    choose(camera, guide, f'C{slot}')
    camera.wait_until(lambda: 'SHOW QR CODE' in labels(camera), 'the setting page', seconds=10)


def loaded(camera):
    """The catalog index of CURRENT, or None."""
    index = camera.word('rx_loaded')
    return None if index == NONE else index


def current_settings(camera):
    """The blocks of live settings that hold the stored film: stock's three banks."""
    return [bytes(camera.board.read_memory(address - FILM_OFFSET, SETTINGS_BYTES, 0))
            for address in STORED_FILM]


def saved_recipes(camera):
    """The recipes section as SETTINGS.JSN holds it; empty while it is being rewritten."""
    return saved_settings.section(camera, 'recipes', {}) or {}


def recipe_files(camera):
    return {name for name in saved_recipes(camera).values() if isinstance(name, str)}


def unselect(camera, guide):
    choose(camera, guide, 'UNSELECT')
    camera.wait_until(lambda: loaded(camera) is None, 'CURRENT cleared', seconds=10)
    wait_shown(camera, 'NONE')
