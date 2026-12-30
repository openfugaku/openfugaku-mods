"""NOISE REDUCTION on the X-T20: the nine stock levels, then NR LOW and NR OFF below them, each chosen in
the I.Q. menu; the two new levels are also checked in the strengths a photograph's development uses."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs import saved_settings
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.stock_settings import value
from tools.walkthroughs.target import stock_setting_row

ROW = stock_setting_row('ui_shooting_menu_node', 'UI_SETP_NR')
# The stock key is the level plus four. 9 is stock's availability query, so the mod's keys start at 10.
STOCK = tuple((level + 4, f'{level:+d}' if level else '0') for level in range(4, -5, -1))
# key: label, saved value, development strength (xpp/noise_reduction.c).
ADDED = {10: ('NR LOW', 'minus_5', 10), 11: ('NR OFF', 'minus_6', 0)}
LOWEST = 0  # the stock key the added levels stand on


def saved_level(camera):
    document = saved_settings.saved(camera)
    if not isinstance(document, dict):
        return False
    rows = document.get('stock_choices', {}).get('current', {}).get('values', [])
    return next((row.get('value') or None for row in rows if row.get('setting') == 'noise_reduction'), None)


def choose(camera, guide, key, label):
    camera.open_menu_item(ROW)
    keys = [entry['value'] for entry in camera.menu()['raw_items']]
    assert keys == [key for key, _ in STOCK] + list(ADDED), keys
    with guide.step(f'Choose NOISE REDUCTION {label}'):
        # The rows are not in key order.
        place = keys.index
        down = place(key) > place(camera.menu()['selected_item']['value'])
        camera.until('down' if down else 'up', lambda menu: menu['selected_item']['value'] == key, len(keys))
    camera.press('menu')
    camera.return_to_shooting()


@walkthrough('Choose every stock NOISE REDUCTION level')
def stock_levels(camera, guide):
    camera.set_focus_mode('mf')
    # From the lowest level up, so that every choice changes the setting.
    for key, label in reversed(STOCK):
        choose(camera, guide, key, label)
        with guide.step(f'NOISE REDUCTION is {label}'):
            assert value(camera, 'noise_reduction') == key, (label, value(camera, 'noise_reduction'))
            assert camera.word('nr_xt20_enabled') == 0


def _photograph(camera, guide, key):
    label, saved, strength = ADDED[key]
    camera.set_focus_mode('mf')
    camera.prepare_still_capture()
    choose(camera, guide, key, label)
    camera.wait_until(lambda: saved_level(camera) == saved, f'{label} saved', seconds=15)
    with guide.step(f'NOISE REDUCTION is {label}'):
        assert camera.word('nr_xt20_enabled') == 1 and camera.word('nr_xt20_value') == key
        assert value(camera, 'noise_reduction') == LOWEST
    writes = camera.word('nr_xt20_writes')
    photo = camera.take_photo()
    with guide.step(f'The photograph is developed with {label}'):
        assert camera.word('nr_xt20_writes') > writes, 'stock strength left in place'
        assert camera.word('nr_xt20_last') == strength
        assert camera.word('nr_xt20_mismatches') == 0
    camera.enter_playback(photo)
    with guide.step('View the photograph'):
        pass


@still_capture_inputs
@walkthrough('Take an NR LOW photograph')
def nr_low(camera, guide):
    _photograph(camera, guide, 10)


@still_capture_inputs
@walkthrough('Take an NR OFF photograph')
def nr_off(camera, guide):
    _photograph(camera, guide, 11)
