"""Exercise all Print Order choices with FocalUI in control."""

from fujimod.walkthroughs import walkthrough
from tools.emulator.prepare.card import CardBusy, CardFiles, InvalidFile
from tools.focalized_ui.drawn_text import drawn_texts
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.fixtures import still_capture_inputs

from .hero import _page_text, _wait_focalized_ui_page
from .menu_walk import _press_camera_contact, _require_stock_cursor_inactive
from .raw_conversion import _capture_raw


@still_capture_inputs
@needs_linked('MenuPrintOrder')
@walkthrough('Edit and reset Print Order with the stock cursor closed',
             role='test', feature='focalized_ui')
def print_order(camera, guide):
    _capture_raw(camera, guide, count=2)
    playback, editor = {'x70-110': (240, 314), 'xe2-411': (238, 312)}[camera.catalog.entry['id']]
    card = CardFiles.for_board(camera.board)
    marker = 'C:/MISC/AUTPRINT.MRK'

    def press(key):
        _press_camera_contact(camera, key)

    def wait_scene(scenes, title):
        camera.wait_until(lambda: camera.render_probe()['current_page'] in scenes,
                          title, seconds=20, track_frames=False)

    def wait_root():
        return _wait_focalized_ui_page(camera, 'FocalUI Playback',
                                      lambda p: p.depth == 1 and p.item_count > 0,
                                      settle=True)

    def wait_text(*labels):
        camera.wait_until(lambda: set(labels).issubset(drawn_texts(camera.board, camera.symbols)),
                          ', '.join(labels), seconds=15, track_frames=False)

    def open_choice(option, title, scenes):
        page = wait_root()
        for _ in range(page.item_count):
            if _page_text(page.focused_label.utf8).startswith('PRINT ORDER'):
                press('ok')
                break
            previous = page.focused
            press('down')
            page = _wait_focalized_ui_page(camera, 'Next Playback row',
                                           lambda p: p.focused != previous)
        else:
            raise AssertionError('Print Order was not offered')
        choice = _wait_focalized_ui_page(camera, 'Print Order choices',
                                         lambda p: p.popup_open and p.popup_count == 3, settle=True)
        while choice.popup_focused != option:
            position = choice.popup_focused + (1 if option > choice.popup_focused else -1)
            press('down' if option > choice.popup_focused else 'up')
            choice = _wait_focalized_ui_page(camera, title, lambda p:
                                            p.popup_open and p.popup_focused == position, settle=True)
        press('ok')
        wait_scene(scenes, f'Fuji {title} controller')
        _wait_focalized_ui_page(camera, f'FocalUI {title}',
                               lambda p: p.depth == 2 and not p.item_count, settle=True)
        wait_text('PRINT ORDER')

    def order_bytes():
        try:
            return card.read(marker)
        except (CardBusy, InvalidFile):
            return None

    def marker_absent():
        try:
            entries = card.tree()['entries']
        except CardBusy:
            return False
        return not any(entry['name'].upper() == 'AUTPRINT.MRK'
                       for folder in entries if folder['name'].upper() == 'MISC'
                       for entry in folder['children'])

    def save_order(quantity, dated):
        with guide.step('Review the dated order' if dated else 'Review the undated order'):
            press('ok')
            wait_scene((editor + 2,), 'Print Order review')
            wait_text('TOTAL SHEETS', f'{quantity:05d}')
            count = f'PRT QTY = {quantity:03d}'.encode('ascii')
            camera.wait_until(lambda: count in (order_bytes() or b''),
                              'Updated Print Order marker', seconds=20, track_frames=False)
            order = order_bytes()
            assert order.count(b'[JOB]') == 1 and (b'CFG DSC =' in order) == dated, order
        press('ok' if dated else 'back')
        wait_root()
        wait_scene((playback, playback + 4), 'Playback after Print Order')
        return order

    wait_scene((playback, playback + 4), 'settled Playback display')
    with _require_stock_cursor_inactive(camera):
        press('menu')
        with guide.step('Set one copy With Date'):
            open_choice(0, 'With Date', (editor, editor + 1))
            wait_text('COPIES', '00', 'TOTAL SHEETS', '00000')
            press('up')
            wait_text('COPIES', '01', 'TOTAL SHEETS', '00001')
            press('left')
            wait_text('COPIES', '00', 'TOTAL SHEETS', '00001')
            press('up')
            wait_text('COPIES', '01', 'TOTAL SHEETS', '00002')
            press('down')
            wait_text('COPIES', '00', 'TOTAL SHEETS', '00001')
            press('right')
            wait_text('COPIES', '01', 'TOTAL SHEETS', '00001')
        first = save_order(1, dated=True)
        with guide.step('Change to two copies Without Date'):
            open_choice(1, 'Without Date', (editor, editor + 1))
            wait_text('COPIES', '01', 'TOTAL SHEETS', '00001')
            press('up')
            wait_text('COPIES', '02', 'TOTAL SHEETS', '00002')
        second = save_order(2, dated=False)
        assert first != second
        with guide.step('Open Reset All confirmation'):
            open_choice(2, 'Reset All', (editor + 3,))
            wait_text('RESET ALL PRINT ORDERS?')
        press('back')
        wait_root()
        assert order_bytes() == second
        with guide.step('Confirm Reset All and return to FocalUI Playback'):
            open_choice(2, 'Reset All', (editor + 3,))
            press('ok')
            wait_root()
            wait_scene((playback, playback + 4), 'Playback after Reset All')
            camera.wait_until(marker_absent, 'Print Order marker removed',
                              seconds=20, track_frames=False)
