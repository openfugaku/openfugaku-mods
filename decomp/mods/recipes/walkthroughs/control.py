"""SETTING CONTROL: every row set to both of its values through native input
and checked in FUJIMOD/SETTINGS.JSN, then DATE STAMP proven both ways by
selecting custom settings."""
from tools.walkthroughs.card_json import card_json
import json

from fujimod.walkthroughs import ref, walkthrough
from tools.emulator.prepare.card import CardBusy, InvalidFile
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.framing.outcomes import apply_menu_choice

from ._fixtures import document, filename, files
from ._helpers import action, current_file, mapping, open_favorite, open_root, status, wait_card

# SETTING CONTROL order (lib/settings/schemas/recipe.schema.json, x-custom-settings):
# id, row label, whether the row starts GLOBAL.
ROWS = (('grain_effect', 'GRAIN EFFECT', False), ('color_chrome', 'COLOR CHROME', False),
        ('halation', 'HALATION', False), ('clarity', 'CLARITY', False), ('smooth_skin', 'SMOOTH SKIN EFFECT', False),
        ('light_leaks', 'LIGHT LEAKS', False), ('d_range_priority', 'D RANGE PRIORITY', False),
        ('film_borders', 'FILM BORDERS', True), ('negative', 'NEGATIVE', True), ('date_stamp', 'DATE STAMP', True),
        ('matte', 'MATTE', False))
CHOICES = ('GLOBAL', 'FROM CUSTOM SETTING')        # the popup's order
STORED = ('global', 'from_custom_setting')

CARD = files(7)
STAMPED = document(1)
STAMPED['date_stamp'] = {'enabled': True, 'style': 'yellow', 'format': 'time', 'corner': 'left'}
CARD['FUJIMOD/CSETTING/' + filename(1)] = json.dumps(STAMPED).encode('ascii')
SETTINGS = card_json(CARD['FUJIMOD/SETTINGS.JSN'])
SETTINGS['recipes']['current'] = ''
CARD['FUJIMOD/SETTINGS.JSN'] = json.dumps(SETTINGS, separators=(',', ':')).encode('ascii')
# The same SD card with DATE STAMP carried by custom settings.
CARRIED_CARD = dict(CARD)
CARRIED = card_json(json.dumps(SETTINGS))
CARRIED['setting_control'] = {'date_stamp': 'from_custom_setting'}
CARRIED_CARD['FUJIMOD/SETTINGS.JSN'] = json.dumps(CARRIED, separators=(',', ':')).encode('ascii')


def saved_control(camera, setting):
    """The row as SETTINGS.JSN holds it, None while the file is being rewritten.
    A row at its default is omitted."""
    try:
        return mapping(camera).get('setting_control', {}).get(setting, 'default')
    except (CardBusy, InvalidFile, FileNotFoundError, json.JSONDecodeError):
        return None


def is_global(camera, index):
    return camera.word(camera.symbols['FM_CustomSetting_global'] + 4 * index)


def owned(camera, rows):
    """The rows SETTING CONTROL lists on this build: a row shows only when the
    mod owning its setting is installed (recipes/menu.c control_row), which
    links that mod's FM_CustomSetting_<setting>."""
    return [(index, row) for index, row in rows if f'FM_CustomSetting_{row[0]}' in camera.symbols]


def exercise(camera, guide, rows):
    rows = owned(camera, rows)
    if not rows:
        with guide.step('SETTING CONTROL lists none of these rows: their mods are not installed'):
            camera.select_menu_item(ref(menu='recipes_root_control'))
        return
    for index, (setting, label, starts_global) in rows:
        item = f'recipes_control_{setting}'
        # A choice commits only when it changes the value: leave the default first.
        for choice in ((1, 0) if starts_global else (0, 1)):
            apply_menu_choice(camera, guide, item, choice, CHOICES[choice])

            def verify(camera, guide, index=index, setting=setting, label=label, choice=choice,
                       default=choice == (0 if starts_global else 1)):
                camera.wait_until(lambda: is_global(camera, index) == (choice == 0),
                                  f'{label} is {CHOICES[choice]}', seconds=10)
                camera.wait_until(lambda: saved_control(camera, setting) == ('default' if default else STORED[choice]),
                                  f'{label} {CHOICES[choice]} saved', seconds=10)
                with guide.step(f'{label}: {CHOICES[choice]}'):
                    assert is_global(camera, index) == (choice == 0)
            camera.verify_option(item, choice, verify)


@card_files(CARD)
@walkthrough('SETTING CONTROL: the look settings, GLOBAL and FROM CUSTOM SETTING',
             role='hero', hero=ref(menu='recipes_root_control'))
def look_rows(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    exercise(camera, guide, list(enumerate(ROWS))[:6])
    camera.return_to_shooting()


@card_files(CARD)
@walkthrough('SETTING CONTROL: FILM BORDERS, NEGATIVE and DATE STAMP, FROM CUSTOM SETTING and GLOBAL')
def global_rows(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    exercise(camera, guide, list(enumerate(ROWS))[6:10])
    camera.return_to_shooting()


@needs_built('matte')
@card_files(CARD)
@walkthrough('SETTING CONTROL: MATTE uses FROM CUSTOM SETTING or GLOBAL')
def matte_row(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    exercise(camera, guide, list(enumerate(ROWS))[10:])
    camera.return_to_shooting()


def select(camera, guide, slot, file):
    open_root(camera, guide)
    if status(camera)['current'] >= 0:
        action(camera, guide, 'recipes_root_unselect')
        camera.wait_until(lambda: status(camera)['current'] == -1, 'CURRENT cleared', seconds=10)
    open_favorite(camera, guide, slot)
    action(camera, guide, 'recipes_setting_select')
    camera.wait_until(
        lambda: bytes(camera.board.read_memory(camera.symbols['recipes_loaded_file'], 13, 0))
        .split(b'\0', 1)[0].decode('ascii') == file,
        'custom setting applied', seconds=30)
    camera.return_to_shooting()


def stamp(camera):
    return tuple(camera.word(camera.symbols[name]) for name in
                 ('date_stamp_on', 'date_stamp_style', 'date_stamp_format', 'date_stamp_corner'))


@needs_built('date-stamp')
@card_files(CARRIED_CARD)
@walkthrough('DATE STAMP FROM CUSTOM SETTING: each custom setting has its own stamp')
def date_stamp_from_custom_setting(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    select(camera, guide, 2, filename(1))
    with guide.step('C2 stamps: ON, YELLOW, TIME, BOTTOM LEFT'):
        assert current_file(camera) == filename(1)
        assert stamp(camera) == (1, 2, 3, 1), stamp(camera)
    select(camera, guide, 1, filename(0))
    with guide.step('C1 does not name the stamp: OFF'):
        assert stamp(camera) == (0, 0, 0, 0), stamp(camera)


@needs_built('date-stamp')
@card_files(CARD)
@walkthrough('DATE STAMP GLOBAL: selecting a custom setting leaves the stamp alone')
def date_stamp_global(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    apply_menu_choice(camera, guide, 'date_stamp_on_item', 1, 'ON')
    camera.return_to_shooting()
    select(camera, guide, 1, filename(0))
    with guide.step('C1 does not name the stamp and it stays ON'):
        assert stamp(camera)[0] == 1, stamp(camera)
    apply_menu_choice(camera, guide, 'date_stamp_on_item', 0, 'OFF')
    camera.return_to_shooting()
    select(camera, guide, 2, filename(1))
    with guide.step('C2 names the stamp ON and it stays OFF'):
        assert stamp(camera)[0] == 0, stamp(camera)
