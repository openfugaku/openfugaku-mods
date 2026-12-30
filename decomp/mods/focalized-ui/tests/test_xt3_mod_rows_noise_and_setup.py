"""X-T3 5.11 emulator coverage of the remaining mod rows of Focalized UI's menu (T11a, part 2): noise-reduction's
NOISE REDUCTION picker, date-folders, hide-films and fujimod's DEVTOOLS. HIDE FEATURES is in MENU STYLE X100VI
(xt3/walkthroughs/x100vi_setup.py, which checks that it lists no FOCALIZED UI row).
"""
import struct

import pytest

from decomp.mods.focalized_ui.tests.test_xt3_root_native import (close_page, menu_state, open_page, root_probe, shot,
                                                                 thumb_pixels, without_glyph)
from decomp.mods.focalized_ui.tests.xt3_mod_rows_support import (CPU_SECONDS, SET_UP, camera, change_and_restore, enter_group, focused_label,
                                                             goto_label, leave_group, picker_labels, rail_to, row_index, signed)

pytestmark = [pytest.mark.slow, pytest.mark.focalized_ui_cpu_seconds(CPU_SECONDS),
              pytest.mark.timeout(CPU_SECONDS)]


def test_xt3_mod_rows_noise_and_setup(camera):
    assert root_probe(camera)['registered'] == 1 and root_probe(camera)['error'] == 0
    open_page(camera)

    # NOISE REDUCTION: the picker lists the mod's rows (LUMA NR OFF, COLOR NR LOW) after the stock
    # values, a stock value applies and restores, and the keypad selects LUMA NR OFF (the choice
    # layer checks a mod's extra key as its like key, as the stock menu does).
    state = goto_label(camera, 'NOISE REDUCTION')
    camera.press('menu_ok', until=lambda: menu_state(camera)['picker'] == 1, description='NR picker')
    state = menu_state(camera)
    assert state['choices'] == 11 and state['apply_refused'] == 0, state
    assert 3 < len(picker_labels(state)) < state['choices'], state  # a window of the 11 choices
    shot(camera, 'mod_row_noise_reduction_picker.png')
    assert thumb_pixels(camera) >= 60, 'the picker of 11 choices has no scroll thumb'
    camera.press('back', until=lambda: menu_state(camera)['picker'] == 0, description='NR picker to close')
    shown = lambda: without_glyph(menu_state(camera)['values'][row_index(menu_state(camera))])
    change_and_restore(camera, 'NOISE REDUCTION', shown)

    enabled, value = camera.mod_address('nr_xp4_enabled'), camera.mod_address('nr_xp4_value')
    nr_state = lambda: struct.unpack('<II', camera.read(enabled, 4) + camera.read(value, 4))
    first_value, first_nr = shown(), nr_state()
    assert first_nr[0] == 0, first_nr
    goto_label(camera, 'NOISE REDUCTION')
    camera.press('menu_ok', until=lambda: menu_state(camera)['picker'] == 1, description='NR picker')
    state = menu_state(camera)
    original = state['choice']
    for _ in range(state['choices']):
        if focused_label(menu_state(camera)) == 'LUMA NR OFF':
            break
        before = menu_state(camera)['choice']
        camera.press('down', until=lambda before=before: menu_state(camera)['choice'] != before,
                     description='the next NR value')
    assert focused_label(menu_state(camera)) == 'LUMA NR OFF', menu_state(camera)
    count = menu_state(camera)['apply_count']
    camera.press('menu_ok', until=lambda: menu_state(camera)['picker'] == 0, description='LUMA NR OFF to apply')
    state = menu_state(camera)
    assert state['apply_count'] == count + 1 and state['apply_refused'] == 0, state
    assert without_glyph(state['values'][row_index(state)]) == 'LUMA NR OFF', state['values']
    assert nr_state() == (1, 10), nr_state()
    shot(camera, 'mod_row_noise_reduction_luma_off.png')
    camera.press('menu_ok', until=lambda: menu_state(camera)['picker'] == 1, description='NR picker again')
    while menu_state(camera)['choice'] != original:
        before = menu_state(camera)['choice']
        camera.press('up', until=lambda before=before: menu_state(camera)['choice'] != before,
                     description='the previous NR value')
    camera.press('menu_ok', until=lambda: menu_state(camera)['picker'] == 0, description='the first NR value to apply')
    assert shown() == first_value and nr_state()[0] == 0, (shown(), nr_state())

    # SET UP tab: the groups the mods add rows to.
    rail_to(camera, SET_UP)
    enter_group(camera, 'SAVE DATA SET-UP')
    change_and_restore(camera, 'DATE FOLDERS', signed(camera, camera.mod_address('save_data_date_folders')))
    leave_group(camera)

    enter_group(camera, 'HIDE FILMS')
    state = menu_state(camera)
    first_film = without_glyph(state['labels'][0])
    hidden = lambda: without_glyph(menu_state(camera)['values'][0])
    assert first_film and hidden() == 'SHOW', state
    change_and_restore(camera, first_film, lambda: hidden() == 'HIDE')
    leave_group(camera)

    enter_group(camera, 'DEVTOOLS')
    change_and_restore(camera, 'BUILD OVERLAY', signed(camera, camera.mod_address('build_overlay_enabled')))
    leave_group(camera)

    close_page(camera)
