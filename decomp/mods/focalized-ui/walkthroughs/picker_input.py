"""Native key and dial input at the live pickers' boundaries."""
from fujimod.walkthroughs import ref, walkthrough
from .hero import _app_snapshot, _press_focalized_ui, _published_snapshot, _setting_value
from .live_picker import move_to, stock_key


def _keys(camera, row):
    camera.open_menu_item(ref(menu='ui_shooting_menu_node', key=row))
    menu = camera.menu()
    assert menu['screen_kind'] == 'live_picker' and menu['wraps_navigation']
    return menu['setting_id'], [item['value'] for item in menu['raw_items']]


def _assert_choice(camera, setting, keys, target):
    page = _published_snapshot(camera)
    assert page.popup_focused == page.popup_current == target
    assert _setting_value(camera, setting) == stock_key(keys[target])


def _wrap(camera, guide, row):
    setting, keys = _keys(camera, row)
    move_to(camera, 0)
    for key, target in (('up', len(keys) - 1), ('down', 0)):
        _press_focalized_ui(camera, key, 'wrapped picker option', settle=True)
        with guide.step(key.upper() + ' wraps to the opposite end'):
            _assert_choice(camera, setting, keys, target)
    for direction, target in ((-1, len(keys) - 1), (1, 0)):
        camera.turn_control('command_control', direction,
            result=lambda: (page := _app_snapshot(camera)) is not None and page.popup_current == target)
        camera.wait_until(lambda: not camera.word('FM_FocalHost_animationRunning'), 'settled wrapped picker',
                          track_frames=False)
        with guide.step('Rear dial ' + str(direction) + ' wraps to the opposite end'):
            _assert_choice(camera, setting, keys, target)


@walkthrough('Wrap FILM SIMULATION at both ends with keys and the rear dial')
def film_wrap(camera, guide):
    _wrap(camera, guide, 0x16)


@walkthrough('Wrap WHITE BALANCE at both ends with keys and the rear dial')
def white_balance_wrap(camera, guide):
    _wrap(camera, guide, 0x1f)


def _steps_and_hold(camera, guide, row):
    setting, keys = _keys(camera, row)
    move_to(camera, 0)
    expected = 0
    for direction in (1, 1, -1, -1, 3, -3):
        expected = (expected + direction) % len(keys)
        camera.turn_control('command_control', direction,
            result=lambda: (page := _app_snapshot(camera)) is not None and page.popup_current == expected)
        camera.wait_until(lambda: not camera.word('FM_FocalHost_animationRunning'), 'settled dial step',
                          track_frames=False)
        with guide.step('Rear dial ' + str(direction) + ' advances exactly that many options'):
            _assert_choice(camera, setting, keys, expected)
    traces = []
    for key, amount in (('down', 1), ('up', -1)):
        expected = (expected + amount) % len(keys)
        _press_focalized_ui(camera, key, 'stepped picker option', settle=True)
        with guide.step(key.upper() + ' advances one option'):
            _assert_choice(camera, setting, keys, expected)
        expected = len(keys) - 2 if amount > 0 else 1
        move_to(camera, expected)
        observed = [expected]
        def repeated(menu):
            page = _app_snapshot(camera)
            if page is None:
                return False
            current = page.popup_focused
            if current != observed[-1]:
                assert current == (observed[-1] + amount) % len(keys), observed + [current]
                observed.append(current)
            return len(observed) >= 5
        camera.hold_until(key, repeated)
        expected = _published_snapshot(camera).popup_focused
        camera.wait_until(lambda: not camera.word('FM_FocalHost_animationRunning'), 'settled held key',
                          track_frames=False)
        with guide.step('Holding ' + key.upper() + ' repeats one option at a time'):
            _assert_choice(camera, setting, keys, expected)
            assert len(observed) >= 5
        traces.append(dict(key=key, options=observed))
    guide.report['picker_key_repeats'] = traces


@walkthrough('FILM SIMULATION rear dial, d-pad presses and held repeats')
def film_steps_and_hold(camera, guide):
    _steps_and_hold(camera, guide, 0x16)


@walkthrough('WHITE BALANCE rear dial, d-pad presses and held repeats')
def white_balance_steps_and_hold(camera, guide):
    _steps_and_hold(camera, guide, 0x1f)
