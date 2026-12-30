"""Check the native face-detection override in the shooting menu and Q."""
from PIL import Image

from fujimod.walkthroughs import ref, walkthrough
from .hero import _page_text, _press_focalized_ui, _published_snapshot, sectioned_menu
# Imported here, not in the guide: q_menu reads the firmware being discovered.
from .q_menu import (Q_PAGE_ASSIGNMENT, Q_PAGE_CHOICES, Q_PAGE_ROOT, _owned, _q_page, _slot_assignment,
                     _slot_choices)


def _yellow_box(guide, crop):
    image = Image.open(guide.output / guide.report['steps'][-1]['screenshot']).convert('RGB')
    pixels = image.crop(crop)
    hits = [(x, y) for y in range(pixels.height) for x in range(pixels.width)
            if (lambda rgb: rgb[0] >= 220 and rgb[1] >= 220 and rgb[2] < 35)(pixels.getpixel((x, y)))]
    assert hits, 'stock yellow indicator is not visible'
    return (max(x for x, _ in hits) - min(x for x, _ in hits) + 1,
            max(y for _, y in hits) - min(y for _, y in hits) + 1)


@walkthrough('Put PHOTOMETRY in Q', role='test')
def prepare_q(camera, guide):
    _prepare_q(camera, guide, close=True)


def _prepare_q(camera, guide, *, close):
    tile, photometry = 7, 25  # B4 and stock's PHOTOMETRY function key
    camera.press_and_wait('q', lambda: _owned(camera), 'the Q menu')
    camera.select_q_tile(2, 4)
    keys = _slot_choices(camera, tile)
    current = _slot_assignment(camera, tile)
    camera.hold_until('q', lambda menu: _q_page(camera) == Q_PAGE_ASSIGNMENT)
    camera.press('ok', navigation=True)
    camera.wait_until(lambda: _q_page(camera) == Q_PAGE_CHOICES, 'Q assignment choices', seconds=2)
    distance = keys.index(photometry) - keys.index(current)
    for _ in range(abs(distance)):
        camera.press('down' if distance > 0 else 'up', navigation=True)
    camera.press('ok', navigation=True)
    camera.wait_until(lambda: _q_page(camera) == Q_PAGE_ASSIGNMENT, 'Q assignment tiles', seconds=2)
    with guide.step('Assign PHOTOMETRY to B4'):
        assert _slot_assignment(camera, tile) == photometry
    camera.press('back', navigation=True)
    camera.wait_until(lambda: _q_page(camera) == Q_PAGE_ROOT, 'Q after assignment', seconds=2)
    if close:
        camera.press('q', navigation=True)
        camera.return_to_shooting()


@sectioned_menu
@walkthrough('Face detection overrides PHOTOMETRY in the menu and Q', role='test')
def face_detection(camera, guide):
    from tools.walkthroughs.menu_labels import select_row
    from tools.walkthroughs.navigation import select_value

    camera.open_menu_item(ref(menu=0x31, key=6))
    select_value(camera, 0)  # FACE DETECTION ON
    camera.press('ok', navigation=True)
    # PHOTOMETRY is held and cannot be selected. DOWN from ISO, the row
    # before it on every body, passes it and brings it into view; ISO alone
    # can be the last row shown (X70).
    select_row(camera, 'SHOOTING MENU', 'ISO')
    _press_focalized_ui(camera, 'down', 'the row after PHOTOMETRY', settle=True,
                        predicate=lambda page: _page_text(page.focused_label.utf8) not in ('ISO', 'PHOTOMETRY'))
    with guide.step('View the PHOTOMETRY override'):
        page = _published_snapshot(camera)
        assert not page.popup_open
    width, height = _yellow_box(guide, (400, 48, 710, 425))
    # Stock GVFF 0xff000420 has a 60x48 viewport and a 50x40 ink box, which
    # stock stretches 9/8 wide from its 640-unit layout to the LCD. The
    # yellow threshold drops the anti-aliased pixel at each edge.
    assert abs(width - 54) <= 2 and abs(height - 38) <= 2, (width, height)
    camera.return_to_shooting()
    with guide.step('Return to shooting before opening Q'):
        assert camera.focalized_ui_menu.closed(camera.board)
    heap = getattr(camera, '_session_heap', None)
    if heap is not None and heap.awaiting_close:
        camera.wait_until(lambda: not heap.awaiting_close, 'the closed session to settle', seconds=15)
    _prepare_q(camera, guide, close=False)
    with guide.step('View the PHOTOMETRY override in Q'):
        menu = camera.menu()
        assert menu['menu_id'] == camera.catalog.grid['menu_code']
        assert menu['raw_items'][7]['child_pointer'] == camera.catalog.stock_symbols()['ui_photometry_q_picker_node']
    width, height = _yellow_box(guide, (565, 158, 697, 226))
    # Stock Q GVFF 0xff0005db has an 80x48 viewport and a 60x48 ink box,
    # stretched 9/8 wide on the LCD, less the two edge pixels.
    assert abs(width - 66) <= 2 and abs(height - 46) <= 2, (width, height)
