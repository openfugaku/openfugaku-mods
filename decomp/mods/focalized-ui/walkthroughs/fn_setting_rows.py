"""FUNCTION (Fn) SETTING shows the body and each button's own assignment."""
from io import BytesIO

import numpy as np
from PIL import Image
from fujimod.walkthroughs import ref, walkthrough
from emulator.testbed.guest_calls import guest_call
from tools.focalized_ui.drawn_text import drawn_texts
from tools.bringup.reference_inputs import firmware_document

from .hero import _app_row, _published_snapshot

OVERVIEW = ref(menu='ui_qfn_fn_buttons_node')
FUNCTIONS = 'ui_qfn_fn_assignment_node'


def _assigned(camera, slot, code_count):
    owner = guest_call(camera.board, camera.symbols['x70_qfn_assigned'], slot)
    if owner:
        return guest_call(camera.board, camera.symbols['x70_qfn_fn_key'],
                          code_count, owner)
    value = guest_call(camera.board,
                       camera.symbols['ui_setting_get_current_profile_value_forward'],
                       camera.setting_name('UI_SETP_FUNC_SET') + slot, 0)
    return guest_call(camera.board, camera.symbols['uicom_map_setting_code'],
                      camera.setting_name('UI_SETP_FUNC_SET'), value, 1, 0)


def _wait_popup(camera, opened):
    camera.wait_until(
        lambda: camera.focalized_ui_menu.popup_open(camera.board) == opened,
        'the Fn assignment popup', seconds=15, track_frames=False)


# The body beside the rows: stock's X70 art and our drawings paint 155 gray
# lines on the page's black. The marker (the cursor color) and the rows are
# not counted; a frame that is not mostly black is not the page yet.
DIAGRAM_BOX = (45, 50, 500, 470)
BODY_GRAY = (100, 200)
BODY_PIXELS = 2000


def _body_pixels(camera):
    """Body pixels in the next settled frame, or 0 while it is not the page."""
    left, top, right, bottom = DIAGRAM_BOX
    rgb = np.asarray(Image.open(BytesIO(camera.capture().png())).convert('RGB'),
                     dtype=int)[top:bottom, left:right]
    low, high = BODY_GRAY
    gray = ((rgb.max(axis=2) - rgb.min(axis=2) <= 8) & (rgb.min(axis=2) >= low) &
            (rgb.max(axis=2) <= high))
    black = rgb.max(axis=2) <= 24
    return int(gray.sum()) if black.mean() >= 0.8 else 0


def _wait_body(camera):
    """The body's pixel count once the page draws it, or the last count."""
    for _ in range(10):
        drawn = _body_pixels(camera)
        if drawn >= BODY_PIXELS:
            return drawn
        camera.advance(20_000_000)
    return drawn


# The leader from the focused row to its button: 1 px of the body's gray, level
# with the row from the diagram's right edge (LCD x 518) until just past the
# body. The strip left of the rows holds nothing else; stock lists the buttons
# from y 72 in 48-pixel rows.
LEADER_STRIP = (500, 516)
FN_ROWS_TOP = 72
FN_ROW_PITCH = 48


def _leader_rows(camera):
    """The LCD rows the leader strip is wholly gray on, in the next frame."""
    left, right = LEADER_STRIP
    rgb = np.asarray(Image.open(BytesIO(camera.capture().png())).convert('RGB'),
                     dtype=int)[:, left:right]
    low, high = BODY_GRAY
    gray = ((rgb.max(axis=2) - rgb.min(axis=2) <= 8) & (rgb.min(axis=2) >= low) &
            (rgb.max(axis=2) <= high))
    return [int(y) for y in np.flatnonzero(gray.all(axis=1))]


def _wait_leader(camera, slot):
    """The leader's rows once it meets Fn `slot`'s row, or the last rows seen."""
    middle = FN_ROWS_TOP + slot * FN_ROW_PITCH + FN_ROW_PITCH // 2
    for _ in range(10):
        rows = _leader_rows(camera)
        if any(abs(y - middle) <= 2 for y in rows):
            return middle, rows
        camera.advance(20_000_000)
    return middle, rows


def _texts(camera):
    return drawn_texts(camera.board, camera.symbols)


@walkthrough('Show each button its own Fn assignment', role='test')
def rows(camera, guide):
    stock = camera.symbols['ui_qfn_fn_assignment_node']
    facts = firmware_document(camera.inventory.camera_catalog.entry)
    code_count = facts['facts']['menu_symbol_tables']['value']['code'][
        str(camera.word(stock + 8))]['count']

    with camera._focalized_ui_navigation(capture=False):
        camera.open_menu_item(OVERVIEW)
    assert camera.word('x70_menu_style_selected') == 5
    with guide.step('View the body beside the Fn buttons'):
        _published_snapshot(camera)
        drawn = _wait_body(camera)
        assert drawn >= BODY_PIXELS, f'no body diagram beside the Fn rows ({drawn} body pixels)'

    for slot in range(2):
        with camera._focalized_ui_navigation(capture=False):
            camera.select_menu_item(ref(menu='ui_qfn_fn_buttons_node', key=slot))
        with guide.step(f'View the leader from Fn{slot + 1} to its button'):
            _published_snapshot(camera)
            middle, rows = _wait_leader(camera, slot)
            assert any(abs(y - middle) <= 2 for y in rows), \
                f'no leader at Fn{slot + 1}\'s row (y {middle}); gray rows {rows}'

    button = ref(menu='ui_qfn_fn_buttons_node', key=0)
    with camera._focalized_ui_navigation(capture=False):
        camera.select_menu_item(button)
        camera.press('ok', navigation=True, capture=False)
    _wait_popup(camera, True)
    camera.wait_until(lambda: 'SET' in _texts(camera) and 'CANCEL' in _texts(camera),
                      'the assignment SET and CANCEL hints', seconds=10)
    with guide.step('View Fn1 with its stock SET and CANCEL hints'):
        texts = _texts(camera)
        assert 'SET' in texts and 'CANCEL' in texts, texts
    menu = camera.menu()
    choices = [row['value'] for row, status in zip(menu['raw_items'], menu['item_statuses'])
               if status < 2]

    labels = {}
    targets = []
    for key in choices:
        if len(targets) == 3:
            break
        with camera._focalized_ui_navigation(capture=False):
            camera.select_menu_item(ref(menu=FUNCTIONS, key=key, via=button))
        page = _published_snapshot(camera)
        label = page.text(page.popup_focused_label)
        if label in labels.values():
            continue
        labels[key] = label
        targets.append(key)
    assert len(targets) == 3, labels
    with camera._focalized_ui_navigation(capture=False):
        camera.press('back', navigation=True, capture=False)
    _wait_popup(camera, False)
    camera.wait_until(lambda: 'CANCEL' not in _texts(camera),
                      'the assignment hints to leave', seconds=10)

    expected = {}
    for slot, key in zip(range(3), targets):
        button = ref(menu='ui_qfn_fn_buttons_node', key=slot)
        with camera._focalized_ui_navigation(capture=False):
            camera.select_menu_item(button)
            camera.press('ok', navigation=True, capture=False)
        _wait_popup(camera, True)
        # Stock titles each button's chooser for that button. The X-E2 titled
        # every one "Fn1 BUTTON SETTING".
        camera.wait_until(lambda: any(text.endswith(' BUTTON SETTING') for text in _texts(camera)),
                          "the button's chooser title", seconds=10)
        titles = [text for text in _texts(camera) if text.endswith(' BUTTON SETTING')]
        assert len(titles) == 1 and titles[0].endswith(f'Fn{slot + 1} BUTTON SETTING'), titles
        camera.select_menu_item(ref(menu=FUNCTIONS, key=key, via=button))
        page = _published_snapshot(camera)
        assert page.text(page.popup_focused_label) == labels[key]
        with camera._focalized_ui_navigation(capture=False):
            camera.press('ok', navigation=True, capture=False)
        _wait_popup(camera, False)
        assert _assigned(camera, slot, code_count) == key, slot
        expected[slot] = labels[key]
        with guide.step(f'Set Fn{slot + 1} to {labels[key]}'):
            assert camera.focalized_ui_menu.open(camera.board)

    page = _published_snapshot(camera)
    assert page.item_count == len(camera._menu_references().stock.nodes[
        camera.symbols['ui_qfn_fn_buttons_node']]['rows']) and not page.popup_open
    with guide.step('View each button with its own assignment'):
        assert camera.word('x70_menu_style_selected') == 5
        for slot in range(3):
            shown = _app_row(camera, slot).value.utf8.decode()
            assert shown == expected[slot], (slot, shown, expected[slot],
                                             hex(_assigned(camera, slot, code_count)))
