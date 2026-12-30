"""Verify root-only accent ink in actual composed GPU screenshots."""
from PIL import Image
import numpy as np

from fujimod.walkthroughs import ref, walkthrough
from .hero import _published_snapshot, _wait_focalized_ui_page


def _assert_stripe(guide, *, accent=None):
    step = guide.report['steps'][-1]
    with Image.open(guide.output / step['screenshot']) as image:
        pixels = np.asarray(image.convert('RGB'))
    # Only count root focus ink at the list's left edge; option check boxes
    # can independently use the theme's blue accent inside a sheet.
    stripe = (pixels[:, 102:106] if accent else pixels).astype(np.int16)
    # Scanout conversion can round a channel by one (X-E2S draws black as 1,1,1).
    for color in ((185, 16, 0), (0, 104, 216)):
        count = int(np.count_nonzero(np.all(np.abs(stripe - color) <= 2, axis=2)))
        assert count >= 100 if color == accent else count == 0, (step['number'], color, count)


def _shown_frames(camera):
    """Frames Focal has presented; showing the display restarts the count."""
    display = camera.focalized_ui_display
    return display.frame_count(camera.board) if display.owns_display(camera.board) else 0


@walkthrough('Use red shooting and blue SET-UP stripes on root rows only', role='test')
def screens(camera, guide):
    autofocus = ref(menu='ui_shooting_menu_node', key=0x8d)
    frames = _shown_frames(camera)
    camera.select_menu_item(autofocus)
    _wait_focalized_ui_page(camera, 'focused shooting list',
                            lambda page: page.depth == 1)
    camera.wait_until(lambda: camera.focalized_ui_display.presented_after(camera.board, frames),
                      'focus row presented', seconds=15, track_frames=False)
    with guide.step('View the focused root menu row'):
        assert _published_snapshot(camera).depth == 1
    _assert_stripe(guide, accent=(185, 16, 0))

    frames = _shown_frames(camera)
    camera.select_menu_item(ref(menu='ui_setup_menu_node', key=0x98))
    _wait_focalized_ui_page(camera, 'focused SET-UP list',
                            lambda page: page.depth == 1)
    camera.wait_until(lambda: camera.focalized_ui_display.presented_after(camera.board, frames),
                      'focus row presented', seconds=15, track_frames=False)
    with guide.step('View the blue focus stripe on the SET-UP root row'):
        assert _published_snapshot(camera).depth == 1
    _assert_stripe(guide, accent=(0, 104, 216))

    camera.open_menu_item(autofocus)
    with guide.step('View AUTOFOCUS SETTING without an accent stripe'):
        page = _published_snapshot(camera)
        assert page.depth == 2 and page.text(page.title) == 'AUTOFOCUS SETTING'
    _assert_stripe(guide)

    camera.select_menu_item(ref(menu='ui_shooting_menu_node', key=0x8e))
    camera.press('right', navigation=True)
    with guide.step('View the interval editor with gray focus alone'):
        assert _published_snapshot(camera).editor_open
    _assert_stripe(guide)

    camera.press('ok', navigation=True)
    with guide.step('View START WAITING TIME with gray focus alone'):
        assert _published_snapshot(camera).editor_open
    _assert_stripe(guide)
    camera.press('right', navigation=True)
    with guide.step('Move the gray focus background to waiting minutes'):
        assert _published_snapshot(camera).editor_open
    _assert_stripe(guide)
    camera.press('back', navigation=True)

    camera.open_menu_item(ref(menu='ui_qfn_fn_buttons_node'))
    with guide.step('View FUNCTION (Fn) SETTING with gray focus alone'):
        page = _published_snapshot(camera)
        assert page.text(page.title) == 'FUNCTION (Fn) SETTING'
    _assert_stripe(guide)

@walkthrough('Move the gray background between value editor fields', role='test')
def value_fields(camera, guide):
    time_difference = ref(menu='ui_setup_menu_node', key=0x98)
    editors = (
        (ref(menu=0x4d), 'DATE/TIME'),
        (ref(menu=73, key=1, via=time_difference), 'TIME DIFFERENCE'),
    )
    for editor, title in editors:
        camera.open_menu_item(editor)
        with guide.step('View the first focused field in ' + title):
            assert _published_snapshot(camera).editor_open
        _assert_stripe(guide)
        camera.press('right', navigation=True)
        with guide.step('Move focus to the next field in ' + title):
            assert _published_snapshot(camera).editor_open
        _assert_stripe(guide)
        camera.press('back', navigation=True)
