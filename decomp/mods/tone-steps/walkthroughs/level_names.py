"""X100VI numbers for the stock level names: every SHOOTING MENU popup and Q tile
that the X70 names with words ("(+2) HIGH", "( 0) MID") reads a number, in every
theme. COLOR and the Q tile are walked at -4, 0 and +4."""
import re
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.per_theme import for_each_theme
from tools.walkthroughs.target import built, stock_setting_row
from tools.walkthroughs.text_entry import shown_texts

from .extended import assign, choose_quick, cursor_free_q, open_quick, tile, wait_for_q_close

COLOR = stock_setting_row('ui_shooting_menu_node', 'UI_SETP_STILLCOLOR')
SHARPNESS = stock_setting_row('ui_shooting_menu_node', 'UI_SETP_SHARPNESS')
NOISE_REDUCTION = stock_setting_row('ui_shooting_menu_node', 'UI_SETP_NR')
NUMBER = re.compile(r'[+-]?\d+(\.\d)?')
# Words the X70 names its steps with; a popup row is one number, no parentheses.
WORDS = re.compile(r'\b(HIGH|LOW|MID|MEDIUM|STANDARD|SOFT|HARD)\b|[()]')
COLOR_NUMBERS = ('+4', '+3', '+2', '+1', '0', '-1', '-2', '-3', '-4')
LEVEL_NUMBERS = ('+2', '+1', '0', '-1', '-2')


def popup_texts(camera):
    """The number rows the open popup draws, failing on any word row."""
    texts = shown_texts(camera)
    for text in texts:
        # SHOOTING MENU labels behind the popup (HIGH ISO NR) are not choices.
        assert not re.search(r'[()]', text) and text not in ('HIGH', 'LOW', 'MID', 'MEDIUM', 'STANDARD'), text
    return {t for t in texts if NUMBER.fullmatch(t)}


def go(camera, position):
    """Select the popup row at `position`, moving by row order (keys are not
    monotonic: COLOR's extra choices come first)."""
    menu = camera.menu()
    keys = [row['value'] for row in menu['raw_items']]
    here, key = keys.index(menu['selected_item']['value']), keys[position]
    if here != position:
        camera.until('up' if position < here else 'down',
                     lambda m: m['selected_item']['value'] == key, 20)
    assert camera.menu()['selected_item']['value'] == key


def walk_popup(camera, guide, item, numbers, name, shots=()):
    """Move through every choice of a popup, reading the rows each draws."""
    camera.select_menu_item(item)
    camera.open_menu_item(item)
    seen = set()
    count = len(numbers)
    with guide.step(f'{name} popup at the first choice'):
        go(camera, 0)
        seen |= popup_texts(camera)
    for position in range(count):
        label = numbers[position]
        if position in shots:
            with guide.step(f'{name} {label}'):
                go(camera, position)
                camera.capture()
                seen |= popup_texts(camera)
        else:
            go(camera, position)
            seen |= popup_texts(camera)
    camera.press('menu')
    assert set(numbers) <= seen, (name, sorted(set(numbers) - seen), sorted(seen))
    guide.report.setdefault('popup_numbers', {})[name] = sorted(seen)


@walkthrough('COLOR choices read as X100VI numbers in SHOOTING MENU')
def color_popup(camera, guide):
    # raw_items runs +4 .. -4: the new extremes surround the five stock rows.
    walk_popup(camera, guide, COLOR, COLOR_NUMBERS, 'COLOR', shots=(0, 4, 8))


@walkthrough('SHARPNESS choices read as X100VI numbers in SHOOTING MENU')
def sharpness_popup(camera, guide):
    walk_popup(camera, guide, SHARPNESS, LEVEL_NUMBERS, 'SHARPNESS', shots=(0, 2, 4))


# HIGH ISO NR's choice list is noise-reduction's.
if built('noise-reduction'):
    @walkthrough('HIGH ISO NR choices read as X100VI numbers in SHOOTING MENU')
    def noise_reduction_popup(camera, guide):
        walk_popup(camera, guide, NOISE_REDUCTION, LEVEL_NUMBERS, 'HIGH ISO NR', shots=(0, 2, 4))


@walkthrough('COLOR on the Q tile reads -4, 0 and +4')
def color_tile(camera, guide):
    camera.set_focus_mode('mf'); camera.return_to_shooting()
    open_quick(camera)
    present = tile(camera, 2) is not None
    if not present or not cursor_free_q(camera):
        camera.half_press_shutter()
        wait_for_q_close(camera)
    if not present:
        assign(camera, guide, 2)
    for index in (8, 4, 0):
        # -4, 0, +4 as the extended guides choose them, so the tile frame is current.
        choose_quick(camera, guide, 2, index)


_scenarios = [color_popup, sharpness_popup, color_tile]
if built('noise-reduction'):
    _scenarios.append(noise_reduction_popup)
for _scenario in _scenarios:
    _scenario.walkthrough_factory = True
    for_each_theme(_scenario)
