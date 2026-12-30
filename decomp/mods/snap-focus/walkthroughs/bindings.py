"""Snap trigger lifetimes on unlocked/native Fn buttons and all Q distances."""
from tools.walkthroughs.card_json import card_json
from functools import cache
from pathlib import Path

from fujimod.walkthroughs import ref, walkthrough
from decomp.mods.controls.walkthroughs.controls import _choose, _option
from decomp.mods.controls.walkthroughs.picker import row_value
from .distance import DISTANCES, HYPERFOCAL, TICKS_PER_SECOND, _badge, _confirm_choice, _counter, _lens, _runtime, _saved, _select, _show_indicators, _signed, _verify, _wait
from decomp.mods.controls.walkthroughs.controls import _wait as _wait_saved
from decomp.mods.controls.walkthroughs.selection import saved_binding
from decomp.mods.controls.walkthroughs.picker import row_value


def _assignment_direction(camera, key):
    menu = camera.menu()
    keys = [row['value'] for row in menu['raw_items']]
    start, target = keys.index(menu['selected_item']['value']), keys.index(key)
    if menu['wraps_navigation']:
        return 'up' if (start - target) % len(keys) < (target - start) % len(keys) else 'down'
    return 'up' if target < start else 'down'


def assign_fn(camera, guide, item, title=None):
    camera.return_to_shooting()
    # FUNCTION (Fn) SETTING's button list and per-button assignment list are
    # named stock nodes on every body; their menu codes differ (X70 0x2a,
    # X100T 0x26). Select the physical Fn button that hosts the assignment.
    buttons = ref(menu='ui_qfn_fn_buttons_node')
    physical_fn = ref(menu='ui_qfn_fn_buttons_node', key=camera.function_button_selector)
    with guide.step(t'Choose {buttons.path()}'):
        camera.select_menu_item(buttons)
    camera.open_menu_item(buttons)
    with guide.step(t'Choose {physical_fn.path(relative_to=buttons)}'):
        camera.select_menu_item(physical_fn)
    camera.open_menu_item(physical_fn)
    rows = camera.menu()['raw_items']
    key = camera.assignment_key(item)
    # A command has no menu row to name it by.
    with guide.step(f'Choose {title}' if title else t'Choose {ref(menu=item)}'):
        camera.until(_assignment_direction(camera, key),
                     lambda menu: menu['selected_item']['value'] == key, len(rows))
    camera.press('menu')
    camera.return_to_shooting()


def reached(camera, pulses):
    lens = _lens(camera)
    aim = pulses + (0 if lens['direction'] == 1 else camera.word('snap_reversal_offset'))
    return not lens['motion'] and abs(lens['position'] - aim) <= camera.word('snap_tolerance')


@cache
def _crec_offset(firmware):
    """C_REC's byte offset in ui_current_operation_status from the body's
    checked layout: X70 1.10 OPERATION_RECORD_STATE +0x8c (machine 70), the
    X100T 1.11 located RECORD_TRANSITION_STATE +0x94 (machine 74)."""
    from decomp.tools import mod_layout
    target = card_json((Path(__file__).resolve().parents[2]/'targets'/f'{firmware}.json').read_text())
    _, fields = mod_layout.load(target)
    for name, key in (('OPERATION_RECORD_STATE', 'OFFSET'), ('RECORD_TRANSITION_STATE', 'RECORD_OFFSET')):
        field = fields.get(name)
        if field and field['status'] == 'reviewed':
            return field['constants'][key]
    raise ValueError(f'{firmware} has no reviewed C_REC state offset')


def _crec(camera):
    return _signed(camera, camera.symbols['ui_current_operation_status'] + _crec_offset(camera.catalog.firmware_id), 2)


def _command_control(camera):
    """The body's command encoder: X70 command_control, X100T command_dial.
    The first enrolled turning binding control that is not a ring, from the
    body's own catalog, as lib/screen-cache and controls' native guides read it."""
    from tools.bringup.control_mod import documents
    from decomp.mods.lib.resources.stock_choice_inputs import StockInputs
    firmware = camera.catalog.firmware_id
    profile = StockInputs(firmware)
    table = {row['id']: row for row in profile.controls()['controls']}
    body, _ = documents(firmware)
    return next(identifier for identifier in profile.profile['binding_controls']
                if table[identifier].get('kind') == 'turning'
                and (body['controls'].get(identifier, {}).get('behavior') or {}).get('kind') != 'ring')


@cache
def onepush_af_machine(firmware):
    """ONEPUSH_AF's UI machine: ui_machine_131_event_dispatch passes 0x83 on
    the X70 1.10 (0xf7e1d8); a target whose counterpart passes another number
    declares it as onepush_af_machine (X100T 1.11 0xf7eed8: 0x8c)."""
    target = card_json((Path(__file__).resolve().parents[2]/'targets'/f'{firmware}.json').read_text())
    return int(str(target.get('onepush_af_machine', 131)), 0)


def _instant_af_finished(camera):
    # ONEPUSH_AF (UI machine 131) enters state 1 for rec_onepush_af and
    # returns to 0 on its 0x816 completion. C_REC stays in 6 while held;
    # it does not enter 7 when this AF operation finishes.
    started = False
    machine = onepush_af_machine(camera.catalog.firmware_id)
    def finished(menu):
        nonlocal started
        state = _signed(camera, camera.symbols['ui_current_operation_status'] + machine * 2, 2)
        started |= state == 1
        return started and state == 0 and _crec(camera) == 6 and not _lens(camera)['motion']
    return finished


def _confirm_binding(camera, guide, control, action):
    camera.return_to_shooting()
    with guide.step('Confirm the ' + control.replace('_', ' ') + ' assignment'):
        # SETTINGS.JSN writes wait for shooting mode.
        _wait_saved(camera, lambda: saved_binding(camera, control, action), 'Native binding save did not finish')
        assert saved_binding(camera, control, action)


@walkthrough('Restore the stock AE-L/AF-L button')
def stock_focus_lock(camera, guide):
    camera.set_focus_mode('mf')
    _choose(camera, guide, 'bindings_row_af_ae_lock_button', _option('stock'))
    def verify(camera, guide):
        camera.return_to_shooting()
        _wait(camera, lambda: saved_binding(camera, 'af_ae_lock_button', 'stock'),
              'Stock AE-L/AF-L assignment was not saved')
        presses = _counter(camera, 0)
        with guide.step('Press AE-L/AF-L with its stock assignment'):
            camera.tap_control('af_ae_lock_button')
            assert _counter(camera, 0) == presses, 'Unbound AE-L/AF-L invoked Snap Focus'
    camera.verify_option('bindings_row_af_ae_lock_button', _option('stock'), verify)


@walkthrough('Double-tap a bound button to save the previous focus distance')
def save_distance(camera, guide):
    camera.set_focus_mode('mf')
    _select(camera, guide, 8)
    _show_indicators(camera, guide)
    camera.tap_control('af_ae_lock_button')
    _wait(camera, lambda: reached(camera, -119), 'Initial infinity snap did not finish')
    _select(camera, guide, 3)
    camera.return_to_shooting()
    before = _lens(camera)
    target = before['position'] - (0 if before['direction'] == 1 else camera.word('snap_reversal_offset'))
    sets = _counter(camera, 0x68)
    window_ms = camera.word('bindings_double_tap_ms')
    pulses = []
    with guide.step('Double-tap AE-L/AF-L to save infinity'):
        # A single input scope avoids display settling between taps consuming
        # the shared double-tap window. Both pulses still use native debounce.
        with guide.action(), camera._input():
            for tap in range(2):
                pressed = camera.set_input('af_ae_lock_button', 'pressed', edge=True)
                if pulses:
                    assert (pressed - pulses[0]['released']) * 1000 < window_ms * TICKS_PER_SECOND, \
                        'Second native tap missed the configured double-tap interval'
                released = camera.set_input('af_ae_lock_button', 'released', edge=False)
                pulses.append(dict(pressed=pressed, released=released))
                if tap == 0:
                    # A second press during the first move is rejected by
                    # stock C_REC. Keep both contacts inside the real window.
                    camera.wait_until(lambda: reached(camera, -57) and
                        _crec(camera) in (4, 5),
                        'first snap returning to idle REC', seconds=window_ms / 1000)
        _wait(camera, lambda: _counter(camera, 0x68) == sets + 1, 'Double tap did not save a distance')
    guide.report['double_tap'] = dict(window_ms=window_ms, pulses=pulses)
    _wait(camera, lambda: reached(camera, target), 'Double tap did not return to the saved distance')
    _wait(camera, lambda: _saved(camera, 8, target), 'Double-tapped distance was not saved to the card')
    _wait(camera, lambda: _runtime(camera, 'ov_started') == _runtime(camera, 'ov_fired'),
          'Double-tap badge clear timer did not finish')
    _show_indicators(camera, guide)
    with guide.step('View the saved infinity preset'):
        assert _signed(camera, camera.symbols['snap_target']) == target
        assert target == -119
        _badge(camera, 8)


@walkthrough('Use Snap Focus tap and hold on the Q button')
def unlocked_button(camera, guide):
    camera.set_focus_mode('mf')
    _select(camera, guide, 3)
    _show_indicators(camera, guide)
    _choose(camera, guide, 'bindings_row_quick_menu_button', _option('snap_focus'))
    camera.verify_option(
        'bindings_row_quick_menu_button', row_value(camera, 'bindings_row_quick_menu_button', _option('snap_focus')),
        lambda camera, guide: _confirm_binding(camera, guide, 'quick_menu_button', 'snap_focus'))
    _show_indicators(camera, guide)
    before = _counter(camera, 0x28) + _counter(camera, 0x2c)
    with guide.step('Tap Q to focus at 1.5m'):
        camera.tap_control('quick_menu_button')
        _wait(camera, lambda: reached(camera, -57), 'Q trigger did not reach 1.5m')
        assert _counter(camera, 0x28) + _counter(camera, 0x2c) == before + 1
        _badge(camera, 3, fired=True)
    holds = _counter(camera, 0x0c)
    snapped = _counter(camera, 0x28) + _counter(camera, 0x2c)
    with guide.step('Hold Q for instant AF'):
        camera.hold_until('q', lambda menu: _counter(camera, 0x0c) == holds + 1)
        _wait(camera, lambda: not _lens(camera)['motion'], 'Instant AF did not stop after release')
        assert _counter(camera, 0x0c) == holds + 1
        assert _counter(camera, 0x28) + _counter(camera, 0x2c) == snapped


@walkthrough('Refocus with Snap Focus after a held instant AF locks focus')
def refocus_after_lock(camera, guide):
    camera.set_focus_mode('mf')
    _choose(camera, guide, 'bindings_row_quick_menu_button', _option('snap_focus'))
    camera.verify_option(
        'bindings_row_quick_menu_button', row_value(camera, 'bindings_row_quick_menu_button', _option('snap_focus')),
        lambda camera, guide: _confirm_binding(camera, guide, 'quick_menu_button', 'snap_focus'))
    _show_indicators(camera, guide)
    holds = _counter(camera, 0x0c)
    snapped = _counter(camera, 0x28) + _counter(camera, 0x2c)
    with guide.step('Hold Q until focus locks'):
        camera.hold_until('q', _instant_af_finished(camera))
        assert _counter(camera, 0x0c) == holds + 1
    with guide.step('Release Q to end the lock'):
        _wait(camera, lambda: _crec(camera) == 4, f'Releasing Q left C_REC in {_crec(camera)}')
    holds = _counter(camera, 0x0c)
    with guide.step('Hold Q again to refocus'):
        camera.hold_until('q', _instant_af_finished(camera))
        assert _counter(camera, 0x0c) == holds + 1
    _wait(camera, lambda: _crec(camera) == 4, f'Releasing Q again left C_REC in {_crec(camera)}')
    assert _counter(camera, 0x28) + _counter(camera, 0x2c) == snapped


@walkthrough('Assign Snap Focus to a native function button')
def native_function_button(camera, guide):
    camera.set_focus_mode('mf')
    _select(camera, guide, 3)
    assign_fn(camera, guide, 'snap_focus', 'SNAP FOCUS')
    _show_indicators(camera, guide)
    before = _counter(camera, 0x28) + _counter(camera, 0x2c)
    with guide.step('Tap the Wi-Fi function button to focus at 1.5m'):
        camera.press('fn')
        _wait(camera, lambda: reached(camera, -57), 'Native Fn trigger did not reach 1.5m')
        assert _counter(camera, 0x28) + _counter(camera, 0x2c) == before + 1
        _badge(camera, 3, fired=True)


@walkthrough('Assign MF Snap Focus to a Q tile')
def q_assignment(camera, guide):
    camera.set_focus_mode('mf')
    _show_indicators(camera, guide)
    with guide.step('Press and hold Q'):
        assert camera.session.state['ui']['mode'] == 3
    camera.hold_until('q', lambda menu: menu['pointer'] == camera.address('edit_quick_menu'))
    with guide.step('Choose row 2, column 4'):
        camera.select_q_tile(2, 4)
    camera.press('menu')
    with guide.step(t'Choose {ref(menu="snap_focus_distance_item")}'):
        key = camera.assignment_key('snap_focus_distance_item')
        camera.until(_assignment_direction(camera, key),
                     lambda menu: menu['selected_item']['value'] == key, len(camera.menu()['raw_items']))
    camera.press('menu')
    camera.return_to_shooting()


def _q_distance(index):
    @walkthrough('Choose MF Snap Focus ' + DISTANCES[index][0] + ' from Q', start_from=q_assignment)
    def distance(camera, guide):
        def choose(value):
            camera.press('q')
            camera.select_q_tile(2, 4)
            for _ in range(len(DISTANCES) + 1):
                current = camera.q_preview('snap_focus_distance_item')
                if current == value:
                    break
                camera.dial(1 if value > current else -1)
            else:
                raise AssertionError('Snap distance is unreachable in Q: ' + str(value))
            with guide.step('View ' + DISTANCES[value][0] + ' in Q'):
                assert camera.q_preview('snap_focus_distance_item') == value
            camera.press('q')
        if index == 2:
            choose(3)  # The default must receive a real native commit too.
        choose(index)
        target = (_signed(camera, camera.symbols['snap_target']) if index in (0, HYPERFOCAL)
                  else DISTANCES[index][1])
        camera.verify_option('snap_focus_distance_item', index,
            lambda camera, guide: _confirm_choice(camera, guide, index))
        _verify(camera, guide, index, target)
    distance.walkthrough_factory = True
    return distance


for _index in range(len(DISTANCES)):
    globals()['q_distance_' + str(_index)] = _q_distance(_index)


@walkthrough('Choose a Snap Focus distance with a native function button')
def distance_function_button(camera, guide):
    camera.set_focus_mode('mf')
    _select(camera, guide, 2)
    assign_fn(camera, guide, 'snap_focus_distance_item')
    with guide.step('Press the Wi-Fi function button'):
        camera.open_function_picker(camera.symbols['x70_qfn_fn_view'])
    with guide.step('Choose 1.5m'):
        camera.until('down', lambda menu: menu['selected_item']['value'] == 3, len(DISTANCES))
    camera.press('menu')
    camera.verify_option('snap_focus_distance_item', 3,
        lambda camera, guide: _confirm_choice(camera, guide, 3))
    _verify(camera, guide, 3, -57)


@walkthrough('Bind the command control to the Snap Focus distance choice')
def distance_binding(camera, guide):
    camera.set_focus_mode('mf')
    _select(camera, guide, 2)
    option = _option('snap_focus_distance')
    control = _command_control(camera)
    _choose(camera, guide, 'bindings_row_' + control, option)
    camera.verify_option(
        'bindings_row_' + control, row_value(camera, 'bindings_row_' + control, option),
        lambda camera, guide: _confirm_binding(camera, guide, control, 'snap_focus_distance'))
    with guide.step('Press the command control right to choose 1.5m'):
        camera.dial(1)
        _wait(camera, lambda: _signed(camera, camera.symbols['snap_target']) == -57,
              'Bound distance choice did not select 1.5m')
    _verify(camera, guide, 3, -57)
