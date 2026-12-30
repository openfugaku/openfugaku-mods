"""Exercise live choices once each; focus applies before the frame is published."""
from tools.walkthroughs.applicability import has_capability
from .hero import (_app_snapshot, _counter_delta, _page_text, _published_snapshot,
                   _session_counter_snapshot, _setting_value, _wait_focalized_ui_page)


WHITE_PRIORITY, AMBIENCE_PRIORITY = 0x10001, 0x10002


def wb_keys(camera):
    """The entire resident wheel in display order, including optional Auto variants."""
    keys = [0, 1, *range(3, 11)]
    if 'FM_Development_awbPriority' in camera.symbols:
        keys[:1] = [WHITE_PRIORITY, 0, AMBIENCE_PRIORITY]
    return keys


def stock_key(key):
    """The two extra Auto choices both use stock Auto's shift bank."""
    return 0 if key in (WHITE_PRIORITY, AMBIENCE_PRIORITY) else key


def assert_picker_pixels(graphics):
    """Inspect the actual GPU graphics alpha and the floating back ink."""
    # Clear pixels beside the centered artwork/check lane. The focus overlay
    # and strip must still let the live image through, including at rest.
    alpha = graphics.getchannel('A').crop((530, 220, 532, 260)).getextrema()
    assert 0 < alpha[0] <= alpha[1] < 255, ('opaque picker focus', alpha)
    # Separate the translucent chevron ink from the name plate and its text.
    import numpy as np
    pixels = np.asarray(graphics)
    ys, xs = np.nonzero(np.all(pixels[217:263, 80:518, :3] >= 235, axis=2)
                        & (pixels[217:263, 80:518, 3] >= 180)
                        & (pixels[217:263, 80:518, 3] < 230))
    assert len(xs) >= 8, 'Missing floating back chevron beside the picker title'
    bounds = (int(xs.min()) + 80, int(ys.min()) + 217,
              int(xs.max()) + 81, int(ys.max()) + 218)
    assert bounds[2] - bounds[0] <= 32 and bounds[3] - bounds[1] <= 32, bounds
    return dict(focus_alpha=alpha, back_ink_bounds=bounds)


def assert_picker_artwork(camera, guide):
    from emulator.viewer.graphics_memory import compose_graphics

    capture = guide.report['captures'][-1]['output_metadata']['scanout']
    graphics = compose_graphics(camera.board.native.physical_inspect, 720, 480,
                                capture['graphics'])
    guide.report.setdefault('picker_artwork', []).append(assert_picker_pixels(graphics))


def _fling_toward_edge(camera, page, target):
    """Move toward a distant end with the wheel's native flick gesture."""
    from tools.walkthroughs.touch import touch_drag, touch_up

    ys = (440, 340, 200, 80) if target > page.popup_focused else (80, 200, 340, 440)
    before = _session_counter_snapshot(camera)
    touch_drag(camera, (719, ys[0]), [(719, y) for y in ys[1:]], interval=.015)
    touch_up(camera, (719, ys[-1]))

    def presented(current):
        counters = _session_counter_snapshot(camera)
        advanced = _counter_delta(before['last_input'], counters['last_input'])
        shown = _counter_delta(counters['last_input'], counters['presented'])
        result = (current.popup_open and current.popup_focused != page.popup_focused
            and current.popup_current == current.popup_focused and 0 < advanced < 0x80000000
            and shown < 0x80000000 and not camera.word(camera.symbols['FM_FocalHost_animationRunning']))
        print('FLING', page.popup_focused, current.popup_focused, current.popup_current,
              current.popup_open, advanced, shown, result, flush=True)
        return result
    return _wait_focalized_ui_page(camera, 'Presented live picker flick selection',
                            presented, session_before=before)


def move_to(camera, target):
    from .menu_walk import _press_camera_contact

    selector = camera.catalog.entry['id'] == 'xe2-411'
    page = _published_snapshot(camera)
    menu = camera.menu()
    assert menu['screen_kind'] == 'live_picker', menu
    assert page.popup_open and 0 <= target < page.popup_count, target
    assert menu['item_statuses'][target] < 2, (target, menu['item_statuses'])
    count = page.popup_count
    if (not selector and hasattr(camera, 'touch_screen') and
            abs(target - page.popup_focused) > 8 and target in (0, count - 1)):
        page = _fling_toward_edge(camera, page, target)
    for _ in range(count):
        if page.popup_focused == target:
            return page
        previous = page.popup_focused
        before = _session_counter_snapshot(camera)
        if selector:
            _press_camera_contact(camera, 'down' if previous < target else 'up')
            page = _wait_focalized_ui_page(camera, 'the next picker option', lambda current:
                current.popup_open and current.popup_focused != previous)
        else:
            with camera._input():
                camera.turn_control('command_control', 1 if previous < target else -1,
                    result=lambda: (current := _app_snapshot(camera)) is not None
                        and current.popup_open and current.popup_focused != previous)
            page = _published_snapshot(camera)
        assert page.popup_count == count
        focused = page.popup_focused
        def presented(current):
            counters = _session_counter_snapshot(camera)
            command = counters['last_input']
            advanced = _counter_delta(before['last_input'], command)
            shown = _counter_delta(command, counters['presented'])
            return (current.popup_open and current.popup_focused == focused
                and current.popup_current == focused and 0 < advanced < 0x80000000
                and shown < 0x80000000)
        # The choice setter and REC preview finish before this new model
        # can be rendered. Then Guide.step still requires quiet scanout
        # pixels, so an old stable frame cannot qualify the new cursor.
        # Each choice's preview runs ahead of stock's command-dial scanner;
        # the next detent waits for it so the scanner sees every phase.
        page = _wait_focalized_ui_page(camera, f'Presented live picker choice {focused}',
                                       presented, session_before=before)
        if focused == target:
            return page
    raise AssertionError(f'Live picker did not select option {target}')


def choose_every_option(camera, guide, *, expected_keys=None, indices=None):
    """Select, apply, assert and illustrate every option (or those at
    `indices`), restoring the opener.

    Navigation and labels use the atomic published screen, rather than asking
    the ARM mailbox to format every row after every key.
    Each guide step still captures through the shared settled-display gate.
    """
    menu = camera.menu()
    assert menu['screen_kind'] == 'live_picker', menu
    keys = [row['value'] for row in menu['raw_items']]
    if expected_keys is not None:
        assert keys == list(expected_keys), keys
    assert len(menu['item_statuses']) == len(keys)
    assert all(status < 2 for status in menu['item_statuses']), menu['item_statuses']
    page = _published_snapshot(camera)
    assert page.popup_count == len(keys)
    initial = page.popup_current
    assert 0 <= initial < len(keys)
    labels = [''] * len(keys)
    chosen = range(len(keys)) if indices is None else indices
    order = [index for index in chosen if index != initial] + [initial]
    for index in order:
        page = move_to(camera, index)
        labels[index] = _page_text(page.popup_focused_label.utf8)
        # The wheel keeps moving after applying a choice. Observe its motion
        # flag until rest before asking the screenshot gate to hash pixels;
        # that gate still requires three quiet presented graphics frames.
        camera.wait_until(lambda: not camera.word(camera.symbols['FM_FocalHost_animationRunning']),
                          'the live picker wheel to finish moving', track_frames=False)
        with guide.step(f'Choose {labels[index]}', hold=.05):
            assert page.popup_focused == page.popup_current == index
            assert _setting_value(camera, menu['setting_id']) == stock_key(keys[index])
        assert_picker_artwork(camera, guide)
    return dict(keys=keys, labels=labels, initial=initial, setting=menu['setting_id'])
