"""SHOOTING MENU > FILM EFFECTS through native input, in every menu theme: the
row after COLOR CHROME, its page (HALATION, LIGHT LEAKS, FILM BORDERS,
NEGATIVE, DATE STAMP, each with its row icon), the UI task's stack while the
page and its pages and popups open, and the mod setting ids in use.

A FUJIMOD/SETTINGS.JSN written by the 20261105c card, when HALATION and LIGHT
LEAKS were SHOOTING MENU rows of their own, FILM BORDERS opened a page holding
NEGATIVE, and DATE STAMP sat under FUJIMOD, loads unchanged: the settings
sections did not move, only the rows."""
import json
import struct

from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.per_theme import for_each_theme, in_stock_style
from tools.walkthroughs import saved_settings

PAGE = 'film_effects_item'
ROWS = ('halation_item', 'light_leaks_item', 'borders_item', 'negative_item', 'date_stamp_item')
LABELS = {'halation_item': 'HALATION', 'light_leaks_item': 'LIGHT LEAKS', 'borders_item': 'FILM BORDERS',
          'negative_item': 'NEGATIVE', 'date_stamp_item': 'DATE STAMP'}

# The UI task's stack (task 1, which runs lib/menu's row callbacks). Stock
# dispatch_check_task_stack reads its base from the dispatch methods' slot
# table and halts when the four guard words at the base change.
UI_TASK = 1
SLOTS, SLOT_SIZE, SLOT_STACK = 0x184, 0x2c, 0x0c
GUARD = 16
FILL, FILL_BYTES = 0xa5, 0x600     # recipes/NOTES.md "UI task stack" filled the same span
SPAN = 0x2000                      # compared before and after, above the fill

SETTINGS_20261105C = {
    'halation': {'strength': 'strong', 'color': 'red'},
    'light-leaks': {'leaks': 'strong', 'color': 'rainbow', 'expired': 'on'},
    'film-borders': {'borders': 'on', 'style': 'conversion', 'frame': 12},
    'film-negative': {'negative': 'on'},
    'date-stamp': {'on': 'on', 'style': 'yellow', 'format': 'time', 'corner': 'left'},
}
OWNERS = {'halation': 'halation_strength', 'light-leaks': 'light_leaks_level', 'film-borders': 'borders_enabled',
          'film-negative': 'negative_enabled', 'date-stamp': 'date_stamp_on'}
RESTORED = {'halation_strength': 3, 'halation_color': 2,
            'light_leaks_level': 2, 'light_leaks_color': 2, 'light_leaks_expired': 1,
            'borders_enabled': 1, 'borders_style': 4, 'borders_frame': 12, 'negative_enabled': 1,
            'date_stamp_on': 1, 'date_stamp_style': 2, 'date_stamp_format': 3, 'date_stamp_corner': 1}


def _built(camera):
    by_name = {item['name']: item['key'] for item in camera.inventory.items.values()}
    return [(name, by_name[name]) for name in ROWS if name in by_name]


def _key(camera, name):
    return next(item['key'] for item in camera.inventory.items.values() if item['name'] == name)


def _ui_stack_base(camera):
    """The UI task's stack base, the first guard word; checked against the guard pattern."""
    pattern = UI_TASK * 0x01010101
    for interface in range(2):
        methods = camera.word(camera.symbols['dispatch_interfaces'] + 4 * interface)
        if not methods:
            continue
        stack = camera.word(camera.word(methods + SLOTS + (UI_TASK - 1) * SLOT_SIZE + SLOT_STACK))
        guard = struct.unpack('<4I', camera.board.read_memory(stack, GUARD, 0))
        if guard == (pattern,) * 4:
            return stack
    raise AssertionError('no UI task stack guard found')


def _fill_stack(camera, base):
    camera.board.write_memory(base + GUARD, bytes([FILL]) * FILL_BYTES, 0)


def _snapshot(camera, base):
    return camera.board.read_memory(base + GUARD, SPAN, 0)


def _untouched(before, after):
    """Bytes above the guard that nothing wrote between the snapshots: the
    filled span must still hold the fill, the rest must be unchanged. A frame
    written with the bytes already there is not seen, so this is the deepest
    write, not a bound proven for every path."""
    return next((i for i, (a, b) in enumerate(zip(before, after))
                 if b != (FILL if i < FILL_BYTES else a)), SPAN)


def _open_and_back(camera, guide, name, text):
    row = ref(menu=name)
    camera.select_menu_item(row)
    with guide.step(text):
        camera.open_menu_item(row)
    camera.press('menu')


# Focalized UI lists the effects under IMAGE EFFECTS and has no FILM EFFECTS row.
@in_stock_style
@walkthrough('Open FILM EFFECTS', role='test')
def film_effects_page(camera, guide):
    rows = _built(camera)
    base = _ui_stack_base(camera)
    _fill_stack(camera, base)
    before = _snapshot(camera, base)
    with guide.step('View FILM EFFECTS in the SHOOTING MENU'):
        camera.select_menu_item(ref(menu=PAGE))
        assert camera.menu()['selected_item']['value'] == _key(camera, PAGE)
    with guide.step('View the FILM EFFECTS page with HALATION selected'):
        camera.select_menu_item(ref(menu=rows[0][0]))
        menu = camera.menu()
        assert [row['value'] for row in menu['raw_items']] == [key for _, key in rows], menu['raw_items']
    # Each row selected in turn: its icon on the selected band and on the list.
    for name, key in rows[1:]:
        with guide.step(f'View the FILM EFFECTS page with {LABELS[name]} selected'):
            camera.select_menu_item(ref(menu=name))
            assert camera.menu()['selected_item']['value'] == key
    # Every page and popup the FILM EFFECTS page opens.
    _open_and_back(camera, guide, 'halation_strength_item', 'Open HALATION > STRENGTH')
    _open_and_back(camera, guide, 'light_leaks_level_item', 'Open LIGHT LEAKS > LEAKS')
    _open_and_back(camera, guide, 'borders_style_item', 'Open FILM BORDERS > STYLE')
    _open_and_back(camera, guide, 'negative_item', 'Open NEGATIVE')
    if 'date_stamp_format_item' in camera.symbols:
        _open_and_back(camera, guide, 'date_stamp_format_item', 'Open DATE STAMP > FORMAT')
    untouched = _untouched(before, _snapshot(camera, base))
    settings = camera.word(camera.symbols['x70_mod_settings_count'])
    refusals = camera.word(camera.symbols['x70_mod_setting_refusals'])
    guide.report['ui_stack'] = dict(base=hex(base), filled=FILL_BYTES, compared=SPAN, untouched_above_guard=untouched)
    guide.report['mod_settings'] = dict(count=settings, refusals=refusals)
    with guide.step('The UI task stack keeps its headroom'):
        assert untouched >= 512, ('FILM EFFECTS came within 512 bytes of the UI stack guard', untouched)
        assert refusals == 0, ('a mod setting id was refused', refusals)
    camera.return_to_shooting()


for_each_theme(film_effects_page)


def _section(camera, name):
    return saved_settings.section(camera, name)


def _choice(camera, guide, item, index, label):
    row = ref(menu=item)
    camera.select_menu_item(row)
    camera.open_menu_item(row)
    with guide.step(f'Read {label} from the 20261105c settings'):
        assert camera.menu()['selected_item']['value'] == index
    camera.press('menu')


@card_files({'FUJIMOD/SETTINGS.JSN': json.dumps(SETTINGS_20261105C).encode()})
@walkthrough('Keep the effects saved before FILM EFFECTS', role='test')
def settings_from_20261105c(camera, guide):
    names = [name for name in RESTORED if name in camera.symbols]
    camera.wait_until(lambda: {name: camera.word(camera.symbols[name]) for name in names} ==
                      {name: RESTORED[name] for name in names}, 'restore the 20261105c settings', seconds=15)
    if 'halation_strength_item' in camera.symbols:
        _choice(camera, guide, 'halation_strength_item', 3, 'HALATION > STRENGTH STRONG')
    if 'light_leaks_level_item' in camera.symbols:
        _choice(camera, guide, 'light_leaks_level_item', 2, 'LIGHT LEAKS > LEAKS STRONG')
    _choice(camera, guide, 'borders_style_item', 4, 'FILM BORDERS > STYLE 35-TO-120')
    _choice(camera, guide, 'negative_item', 1, 'NEGATIVE ON')
    if 'date_stamp_format_item' in camera.symbols:
        _choice(camera, guide, 'date_stamp_format_item', 3, 'DATE STAMP > FORMAT TIME')
    camera.return_to_shooting()
    with guide.step('The saved sections are unchanged'):
        for name, section in SETTINGS_20261105C.items():
            if OWNERS[name] in camera.symbols:
                assert _section(camera, name) == section, (name, _section(camera, name))
