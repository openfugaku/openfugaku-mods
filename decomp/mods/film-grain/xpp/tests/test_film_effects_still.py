"""The current XPP effects on the strict X-T20 graph board, through native input.

One composed image, the stock control, six individual passes, all tone options, shuffle and the fused chain.
The engine's inspection contract locates rows; no old menu-layout offsets or drive
byte are assumed. Run this file alone through the machine-wide emulator slot.
"""
import io
import json

import numpy as np
import pytest
from PIL import Image

from decomp.mods.film_grain.xpp.tests.effects_board import boot_camera, mod_word
from emulator.viewer.xpp.mod_menu import TABLE_BYTES, ModMenu
from decomp.mods.lib.menu.xpp.tests.xt20_menu import NODE, cursor, leave_menu, step, tap
from decomp.mods.lib.menu.xpp.tests.test_setup_list import TAB_BAR
from tools.walkthroughs.inventory import Inventory

DOCUMENT = 'FUJIMOD/SETTINGS.JSN'
DIMENSIONS = (6000, 4000)


def picture(data):
    with Image.open(io.BytesIO(data)) as image:
        assert image.size == DIMENSIONS
        return np.asarray(image.convert('YCbCr')).copy()


def mean_rgb(data):
    with Image.open(io.BytesIO(data)) as image:
        assert image.size == DIMENSIONS
        return np.asarray(image.convert('RGB'), dtype=np.float64).mean(axis=(0, 1))


def shoot(camera, name):
    """Allow the full-frame passes their bounded guest budget; always release S1/S2."""
    gpio = camera.board.native.xpp_gpio_input
    camera.focus_manual()
    camera.run(50_000_000)
    before = camera.photos() or []
    gpio('gpio', 0, 0, False)
    camera.run(20_000_000)
    gpio('gpio', 0, 1, False)
    try:
        for _ in range(400):
            camera.run(10_000_000)
            new = [p for p in (camera.photos() or []) if p not in before]
            if new:
                break
        else:
            state = {key: mod_word(camera, key) for key in (
                'ui_mode', 'xpp_still_begins', 'xpp_still_mains', 'xpp_still_ran', 'xpp_still_walks',
                'xpp_still_aborted', 'tone_effects_shots', 'tone_effects_last_status',
                'tone_effects_last_applied')
                if key in camera.symbols}
            state['menu_open'] = camera.word(NODE + 0x850) & 0xff
            state['menu_node'] = camera.word(NODE)
            raise AssertionError('no photo on the SD card', state)
    finally:
        gpio('gpio', 0, 1, True)
        gpio('gpio', 0, 0, True)
    camera.run(200_000_000)
    data = bytes(camera.board.native.card_read('sd', new[-1]))
    (camera.root / f'{name}.jpg').write_bytes(data)
    if 'xpp_still_aborted' in camera.symbols:
        assert mod_word(camera, 'xpp_still_aborted') == 0
        assert mod_word(camera, 'xpp_still_arena_failed') == 0
        assert mod_word(camera, 'xpp_effect_arena') == 0
    return data


def go_to(camera, table, row):
    """Follow the cursor across native pages; the composed I.Q. list exceeds 40 rows."""
    count = camera.word(NODE + 0x10)
    assert 0 <= row < count
    for _ in range(2 * count + 8):
        if camera.word(NODE) == table and cursor(camera) == row:
            return
        tap(camera, 'UP' if cursor(camera) > row else 'DOWN')
    raise AssertionError((table, row, camera.word(NODE), cursor(camera)))


def select(camera, item_name, value, *, close=True):
    """Find main's live row, then select and accept a value with native menu keys."""
    menu = ModMenu(Inventory(camera.root / 'built'), camera.board.read_memory, table_bytes=TABLE_BYTES)
    address = camera.symbols[item_name]
    key, popup = menu.row_key(address), menu.table(address)
    assert key is not None and popup is not None, item_name
    table = camera.symbols['recmenu_image_table']
    if not (camera.word(NODE + 0x850) & 0xff and camera.word(NODE) == table):
        step(camera, 'EXE_M')
        for _ in range(6):
            if camera.word(NODE) == TAB_BAR:
                break
            step(camera, 'LEFT')
        go_to(camera, TAB_BAR, 0)
        step(camera, 'RIGHT')
    assert camera.word(NODE) == table
    rows = camera.word(table + 0x10)
    keys = [camera.word(rows + 8 * i) for i in range(camera.word(NODE + 0x10))]
    assert key in keys, (item_name, keys)
    go_to(camera, table, keys.index(key))
    step(camera, 'RIGHT')
    assert camera.word(NODE) == popup
    count = camera.word(NODE + 0x10)
    assert 0 <= value < count
    go_to(camera, popup, value)
    camera.save(camera.root / f'{item_name}-{value}.png')
    # MENU/OK has no cursor-repeat risk; use the full hold and prove acceptance
    # before DISP/BACK could cancel and restore the popup's original setting.
    step(camera, 'EXE_M')
    assert camera.word(NODE) != popup, item_name
    if close:
        leave_menu(camera)
        camera.run(150_000_000)


@pytest.fixture(scope='module')
def reference(camera):
    camera.run(400_000_000)
    assert mod_word(camera, 'xpp_menu_status') == 0
    data = shoot(camera, 'off')
    assert mod_word(camera, 'xpp_still_ran') == 0
    assert mod_word(camera, 'xpp_still_walks') == 0
    return data


def test_graph_off_matches_stock(camera, reference, tmp_path_factory):
    from tools.sd_boot import xpp_mods
    from tools.walkthroughs.jpegs import assert_same_still
    stock = boot_camera(tmp_path_factory, 'xt20-effects-stock', ffboot=xpp_mods.base_image('xt20-211')[0].data)
    try:
        assert_same_still(reference, shoot(stock, 'stock'))
    finally:
        stock.board.close()


CASES = [
    ('tone', [('tone_vignette_item', 3)],
     'tone_effects_shots', 'tone_effects_last_status', 'tone_vignette_item', (0,)),
    ('halation', [('halation_strength_item', 2)],
     'halation_shots', 'halation_last_status', 'halation_strength_item', (0,)),
    ('mist', [('mist_grade_item', 2)],
     'mist_shots', 'mist_last_status', 'mist_grade_item', (0,)),
    ('leaks', [('light_leaks_level_item', 2)],
     'light_leaks_shots', 'light_leaks_last_status', 'light_leaks_level_item', (0,)),
    ('borders', [('borders_enabled_item', 1)],
     'borders_shots', 'borders_last_status', 'borders_enabled_item', (0,)),
    ('stamp', [('date_stamp_on_item', 1)],
     'date_stamp_shots', 'date_stamp_last_status', 'date_stamp_on_item', (0,)),
]


def pin_leak_seed(camera):
    """One frame in six has no leak by design (lib/light-leaks `x70_leak_plan_draw`); the pass tests
    want a leak, so they pin the draw's seed instead of depending on the count of earlier shots."""
    if 'light_leaks_seed_override' in camera.symbols:
        camera.board.write_memory(camera.symbols['light_leaks_seed_override'],
                                  (0x12345678).to_bytes(4, 'little'))


@pytest.mark.parametrize('name,settings,counter,status,off,statuses', CASES, ids=[c[0] for c in CASES])
def test_graph_individual_pass(camera, reference, name, settings, counter, status, off, statuses):
    for item, value in settings:
        select(camera, item, value)
    if name == 'leaks':
        pin_leak_seed(camera)
        assert mod_word(camera, 'light_leaks_level') == 2, {
            'level': mod_word(camera, 'light_leaks_level'),
            'shuffle': list(bytes(camera.board.read_memory(camera.symbols['xpp_effects_shuffle'], 9, 0))),
        }
    before = mod_word(camera, counter)
    result = shoot(camera, name)
    assert mod_word(camera, counter) == before + 1
    assert mod_word(camera, status) in statuses
    baseline, changed = picture(reference), picture(result)
    delta = np.abs(changed.astype(np.int16) - baseline.astype(np.int16))
    if name == 'tone':
        assert delta[:200, :200, 0].mean() > 2
        assert mod_word(camera, 'tone_effects_last_applied') == 1
    elif name == 'halation':
        assert mod_word(camera, 'halation_last_lit') > 0
        assert (delta[:, :, 0] > 4).sum() > 100
    elif name == 'mist':
        assert mod_word(camera, 'mist_last_lit') > 0
        # The diffusion filter veils the whole frame (shadow lift and halation of bright cells).
        assert delta[:, :, 0].mean() > 1, delta[:, :, 0].mean()
        assert delta[:, :, 0].max() > 8, delta[:, :, 0].max()
        # A committed menu change saves the section (and the next boot reads it back).
        saved = json.loads(bytes(camera.board.native.card_read('sd', DOCUMENT)))
        assert saved.get('mist', {}).get('grade') == '1/4', saved.get('mist')
    elif name == 'leaks':
        assert delta.max() > 4
        assert delta[:, :, 1:].mean() > 0
    elif name == 'borders':
        assert delta[1300:1500, :120, 0].mean() >= 20
        assert delta[1900:2100, 2900:3100, 0].mean() <= 1
    else:
        assert (delta[2000:, 3000:, 0] > 4).sum() >= 20
        assert delta[1900:2100, 2900:3100, 0].max() <= 3
    select(camera, off, 0)


def test_graph_fused_chain(camera, reference):
    for _, settings, _, _, _, _ in CASES:
        for item, value in settings:
            select(camera, item, value)
    # Strong vignette removes the scene's bright halation inputs. Split toning
    # preserves luma, so every pass has observable work in this fused shot.
    select(camera, 'tone_vignette_item', 0)
    select(camera, 'tone_shadow_item', 1)
    # CLARITY and COLOR CHROME use XPP_MENU_ENTRY declarations, covered by their
    # own native-input tests; this run composes the other passes.
    pin_leak_seed(camera)
    before = {counter: mod_word(camera, counter) for _, _, counter, _, _, _ in CASES}
    data = shoot(camera, 'fused')
    assert picture(data).shape == (4000, 6000, 3)
    for _, _, counter, status, _, statuses in CASES:
        assert mod_word(camera, counter) == before[counter] + 1, counter
        assert mod_word(camera, status) in statuses, (counter, mod_word(camera, status))
    assert mod_word(camera, 'halation_last_lit') > 0
    assert mod_word(camera, 'tone_effects_last_applied') == 8
    # HALATION and MIST FILTER each close a walk with their settle (CLARITY is off here):
    # three fused walks.
    assert mod_word(camera, 'xpp_still_walks') == 3
    # HALATION's workspace plus MIST FILTER's exceed the old 1 MiB block (they are skipped when the
    # reservation does not fit; test_still_arena_capacity.py pins that they run).
    assert mod_word(camera, 'xpp_still_arena_bytes') > 1 << 20
    saved = json.loads(bytes(camera.board.native.card_read('sd', DOCUMENT)))
    assert saved['date-stamp']['on'] == 'on'


TONE_ROWS = [
    ('tone_vignette_item', 'tone_vignette', range(4), 0),
    ('tone_rolloff_item', 'tone_rolloff', range(3), 0),
    ('tone_shadow_item', 'tone_shadow', range(3), 0),
    ('tone_shadow_hue_item', 'tone_shadow_hue', range(8), 4),
    ('tone_highlight_item', 'tone_highlight', range(3), 0),
    ('tone_highlight_hue_item', 'tone_highlight_hue', range(8), 1),
    ('tone_balance_item', 'tone_balance', range(5), 2),
]


def open_iq(camera):
    step(camera, 'EXE_M')
    for _ in range(6):
        if camera.word(NODE) == TAB_BAR:
            break
        step(camera, 'LEFT')
    go_to(camera, TAB_BAR, 0)
    step(camera, 'RIGHT')
    assert camera.word(NODE) == camera.symbols['recmenu_image_table']


def open_iq_child(camera, child):
    open_iq(camera)
    table = camera.word(NODE)
    rows = camera.word(table + 0x10)
    children = [camera.word(rows + 8 * i + 4) for i in range(camera.word(NODE + 0x10))]
    go_to(camera, table, children.index(child))
    step(camera, 'RIGHT')
    assert camera.word(NODE) == child


def select_film(camera, key, stored):
    open_iq_child(camera, camera.symbols['recmenu_fsim_table'])
    table = camera.word(NODE)
    child_name = ('recmenu_fsim_mono_table' if 8 <= key <= 11 else
                  'recmenu_fsim_acros_table' if 16 <= key <= 19 else None)
    if child_name:
        # Stock's MONOCHROME (key 7) and ACROS (15) rows open their filter choices.
        rows = camera.word(table + 0x10)
        children = [camera.word(rows + 8 * i + 4) for i in range(camera.word(NODE + 0x10))]
        child = camera.symbols[child_name]
        go_to(camera, table, children.index(child))
        step(camera, 'RIGHT')
        assert camera.word(NODE) == child
        table = child
    rows = camera.word(table + 0x10)
    keys = [camera.word(rows + 8 * i) for i in range(camera.word(NODE + 0x10))]
    go_to(camera, table, keys.index(key))
    step(camera, 'EXE_M')
    leave_menu(camera)
    camera.run(150_000_000)
    bank = camera.symbols['persistent_settings_banks']
    assert bytes(camera.board.read_memory(bank + 0x124, 1, 0))[0] == stored


def test_graph_tone_options(camera, reference):
    # Restore the preceding fused run's settings through the same native controls.
    for _, _, _, _, off, _ in CASES:
        select(camera, off, 0)
    for item, variable, values, default in TONE_ROWS:
        for index in values:
            select(camera, item, index, close=False)
            expected = index - 2 if variable == 'tone_balance' else index
            assert mod_word(camera, variable) == expected & 0xffffffff
        select(camera, item, default, close=False)
    leave_menu(camera)
    camera.run(150_000_000)
    # A combined tone shot proves the non-vignette paths also run on the real plane.
    select(camera, 'tone_rolloff_item', 2)
    select(camera, 'tone_shadow_item', 2)
    select(camera, 'tone_highlight_item', 2)
    before = mod_word(camera, 'tone_effects_shots')
    shoot(camera, 'split-rolloff')
    assert mod_word(camera, 'tone_effects_shots') == before + 1
    assert mod_word(camera, 'tone_effects_last_applied') == 10
    assert mod_word(camera, 'tone_effects_last_status') == 0
    record = mod_word(camera, 'osd_record_state')
    aperture = int.from_bytes(bytes(camera.board.read_memory(record + 0x1da, 2, 0)), 'little')
    assert mod_word(camera, 'tone_effects_last_f_number') == aperture
    for item in ('tone_rolloff_item', 'tone_shadow_item', 'tone_highlight_item'):
        select(camera, item, 0)


def test_graph_monochromatic_color(camera, reference):
    # MONOCHROME's base row (key 8 -> stored 7) goes through stock's filter page.
    # ACROS capture has a separate stock-image regression in test_stock_monochrome.py.
    inventory = Inventory(camera.root / 'built')
    menu = ModMenu(inventory, camera.board.read_memory, table_bytes=TABLE_BYTES)
    table = camera.symbols['recmenu_image_table']
    rows = camera.word(table + 0x10)
    keys = []
    for index in range(128):
        key = camera.word(rows + 8 * index)
        if key == 0x7ffffffe:
            break
        keys.append(key)
    else:
        raise AssertionError('unterminated I.Q. row list')
    film_row = keys.index(0xc8)
    assert keys[film_row + 1:film_row + 3] == [
        menu.row_key(camera.symbols['monochromatic_warm_cool_item']),
        menu.row_key(camera.symbols['monochromatic_magenta_green_item']),
    ], keys
    select_film(camera, 8, 7)
    warm_cool = ('monochromatic_warm_cool_item', 'tone_wc')
    magenta_green = ('monochromatic_magenta_green_item', 'tone_mg')
    for item, _ in (warm_cool, magenta_green):
        select(camera, item, 9)
    neutral_jpeg = shoot(camera, 'mono-zero')
    neutral_rgb = mean_rgb(neutral_jpeg)
    assert mod_word(camera, 'xpp_still_ran') == 0
    for item, variable in (warm_cool, magenta_green):
        for index in range(19):
            select(camera, item, index, close=False)
            assert mod_word(camera, variable) == (index - 9) & 0xffffffff
    leave_menu(camera)

    def tint(rgb, axis):
        if axis == 'wc':
            return rgb[0] - rgb[2]
        return rgb[1] - (rgb[0] + rgb[2]) / 2

    for item, variable, axis in ((*warm_cool, 'wc'), (*magenta_green, 'mg')):
        for value in (-9, 9):
            select(camera, item, value + 9)
            assert mod_word(camera, variable) == value & 0xffffffff
            before = mod_word(camera, 'tone_effects_shots')
            data = shoot(camera, f'{axis}-{value:+d}')
            assert mod_word(camera, 'tone_effects_shots') == before + 1
            assert mod_word(camera, 'tone_effects_last_mono') == 1
            assert mod_word(camera, 'tone_effects_last_status') == 0
            rgb = mean_rgb(data)
            delta = tint(rgb, axis) - tint(neutral_rgb, axis)
            assert value * delta > 1.0, (axis, value, rgb, neutral_rgb, delta)
        select(camera, item, 9)
        zero_rgb = mean_rgb(shoot(camera, f'{axis}-zero'))
        assert abs(tint(zero_rgb, axis) - tint(neutral_rgb, axis)) <= 1.0, (axis, zero_rgb, neutral_rgb)

    # Both native settings are ignored by the still pass for a color film.
    for item, _ in (warm_cool, magenta_green):
        select(camera, item, 18)
    select_film(camera, 0, 0)
    before = mod_word(camera, 'tone_effects_shots')
    shoot(camera, 'color-ignores-mono')
    assert mod_word(camera, 'tone_effects_shots') == before
    select_film(camera, 8, 7)
    select(camera, warm_cool[0], 9)
    select(camera, magenta_green[0], 9)
    select_film(camera, 0, 0)


def test_graph_shuffle(camera, reference):
    # Use symbols actually exported by each pass for the saved settings contract.
    saved_before = bytes(camera.board.native.card_read('sd', DOCUMENT))
    select(camera, 'effects_shuffle_item', 1)
    assert mod_word(camera, 'effects_shuffle_on') == 1
    seeds = []
    for index in range(3):
        before = mod_word(camera, 'effects_shuffle_latched')
        seeds.append(mod_word(camera, 'effects_shuffle_last_seed'))
        shoot(camera, f'shuffle-{index}')
        assert mod_word(camera, 'effects_shuffle_latched') == before + 1
        assert mod_word(camera, 'effects_shuffle_missed') == 0
        assert mod_word(camera, 'xpp_still_ran') & (4 | 8 | 16 | 32 | 64)
        assert bytes(camera.board.read_memory(camera.symbols['xpp_effects_shuffle'] + 1, 1, 0))[0] == 0
    assert len(set(seeds)) == 3
    saved = json.loads(bytes(camera.board.native.card_read('sd', DOCUMENT)))
    expected = json.loads(saved_before)
    assert saved.pop('effects-shuffle')['shuffle'] == 'on'
    expected.pop('effects-shuffle', None)
    assert saved == expected
    select(camera, 'effects_shuffle_item', 0)
    before = mod_word(camera, 'effects_shuffle_latched')
    shoot(camera, 'shuffle-off')
    assert mod_word(camera, 'effects_shuffle_latched') == before
    assert mod_word(camera, 'xpp_still_ran') == 0
