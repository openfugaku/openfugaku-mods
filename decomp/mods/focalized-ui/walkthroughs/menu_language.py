"""Focalized UI shows FujiMod's own menu text in the camera's language. In
English the LIGHT LEAKS rows and picker and FUJIMOD SET-UP keep the declared
text; after the stock LANGUAGE list sets Simplified Chinese they show
decomp/mods/locales/messages/zh-Hans.json, and English returns with English."""
import json

from fujimod.walkthroughs import ref, walkthrough

from tools.focalized_ui.drawn_text import drawn_text_boxes
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.navigation import select_value
from tools.walkthroughs.stock_language import language_route, reads_menu_roots
from tools.walkthroughs.target import firmware_id
from tools.walkthroughs.waits import wait_focalized_ui_started
from decomp.mods.lib.actions.fm_i18n import first_start_catalog, language_locales

LEAKS = ref(menu='light_leaks_level_item')
SETUP = ref(menu='fujimod_setup_item')
_TARGET = firmware_id()
# A firmware without a first-start catalog has no translated language list, and an
# X-Processor Pro menu has no route here, so the module defines no guide there.
_CATALOG = first_start_catalog(_TARGET)
if _CATALOG is not None and not reads_menu_roots(_TARGET):
    _CATALOG = None


def _language_keys(path):
    """{locale: LANGUAGE list row key}: the first-start catalog gives each
    row's setting value, which differs from its key, and its locale."""
    locales = language_locales(path)
    return {locales[row['value']]: row['key'] for row in json.loads(path.read_text())['languages']}


# Declared English and the zh-Hans catalog's text for the rows checked.
LEAKS_ROWS = (('LEAKS', '漏光'), ('COLOR', '颜色'), ('EXPIRED', '过期胶片'))
LEAKS_CHOICES = (('SUBTLE', '轻微'), ('STRONG', '强'))
SETUP_ROWS = (('APPEARANCE', '外观'), ('BACK UP INTERNAL DATA', '备份内部数据'))


def _texts(camera):
    return [text for text, _ in drawn_text_boxes(camera.board, camera.symbols)]


def _assert_shown(camera, pairs, chinese):
    """Each pair's text in the shown language is drawn, the other is not."""
    texts = _texts(camera)
    for english, translated in pairs:
        shown, other = (translated, english) if chinese else (english, translated)
        assert shown in texts, (shown, texts)
        assert other not in texts, (other, texts)


def _open_menu(camera, guide):
    menu, display = camera.focalized_ui_menu, camera.focalized_ui_display
    if not menu.open(camera.board):
        wait_focalized_ui_started(camera)
        with guide.step('Press MENU/OK'):
            camera.press('menu', capture=False)
            camera.wait_until(lambda: menu.open(camera.board) and display.owns_display(camera.board),
                              'Focalized UI presents the menu')


def _set_language(camera, guide, value, label):
    _open_menu(camera, guide)
    camera.open_menu_item(LANGUAGE)
    with guide.step('Choose ' + label + ' in LANGUAGE'):
        select_value(camera, value)
    camera.press('ok', navigation=True, capture=False)


def _walk(camera, guide, chinese, language):
    _open_menu(camera, guide)
    camera.select_menu_item(LEAKS)
    with guide.step('LIGHT LEAKS in ' + language):
        _assert_shown(camera, LEAKS_ROWS, chinese)
    camera.open_menu_item(LEAKS)
    with guide.step('The LEAKS picker in ' + language):
        _assert_shown(camera, LEAKS_CHOICES, chinese)
    camera.press('back', navigation=True, capture=False)
    camera.select_menu_item(SETUP)
    camera.open_menu_item(SETUP)
    with guide.step('FUJIMOD SET-UP in ' + language):
        _assert_shown(camera, SETUP_ROWS, chinese)


if _CATALOG is not None:
    _MENU, _KEY, _ = language_route(_TARGET)
    LANGUAGE = ref(menu=_MENU, key=_KEY)
    _KEYS = _language_keys(_CATALOG)
    ENGLISH, SIMPLIFIED_CHINESE = _KEYS['en'], _KEYS['zh-Hans']

    @needs_built('light-leaks')
    @walkthrough('FujiMod menu text follows the LANGUAGE setting', role='test')
    def follows_language(camera, guide):
        _set_language(camera, guide, ENGLISH, 'ENGLISH')
        _walk(camera, guide, False, 'English')
        _set_language(camera, guide, SIMPLIFIED_CHINESE, '简体中文')
        _walk(camera, guide, True, 'Simplified Chinese')
        _set_language(camera, guide, ENGLISH, 'ENGLISH')
        _walk(camera, guide, False, 'English')
