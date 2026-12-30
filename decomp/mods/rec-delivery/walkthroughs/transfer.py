"""Companion settings, pairing and the JPEG queue through native menu input."""

from decomp.mods.recipe_qr_import.walkthroughs.read import review_open, shutter, wait_review
from decomp.mods.recipes.walkthroughs._fixtures import WRITABLE_CARD
from decomp.mods.recipes.walkthroughs._helpers import wait_card
from fujimod.walkthroughs import ref, walkthrough
from tools.focalized_ui.drawn_text import drawn_texts
from tools.focalized_ui.row_query import app_row
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.framing.outcomes import apply_menu_choice

from ._delivery import delivery, delivery_address
from .pair import RECEIVER, TEST, show_code
from tools.walkthroughs import saved_settings

PAGE = ref(menu='companion_setup_item')
ITEM = 'companion_setup__rec_auto_send_item'
SETTINGS = 'FUJIMOD/SETTINGS.JSN'


def _row(camera, index):
    row = app_row(camera.board, camera.symbols, index)
    assert row is not None, index
    return row


def _open(camera, guide):
    with guide.step(t'Choose {PAGE.path()}'):
        camera.select_menu_item(PAGE)
        page = camera.focalized_ui_menu.snapshot(camera.board)
        assert page and page.focused > 0
        assert _row(camera, page.focused - 1).label.utf8 == b'FUJIMOD SET-UP'
        assert _row(camera, page.focused).icon_glyph == 0xf227
    camera.open_menu_item(PAGE)


def _rows(camera):
    page = camera.focalized_ui_menu.snapshot(camera.board)
    assert page and page.title.utf8 == b'COMPANION APP SETUP'
    rows = [_row(camera, index) for index in range(page.item_count)]
    return {row.label.utf8.decode(): row for row in rows}


def _command(camera, guide, name, label):
    with guide.step(f'Choose {label}'):
        camera.select_menu_item(ref(menu=f'companion_setup__{name}_item'))
        page = camera.focalized_ui_menu.snapshot(camera.board)
        assert page and page.focused_label.utf8.decode() == label
    camera.press('menu', capture=False)


def _saved(camera, enabled):
    section = saved_settings.section(camera, 'save_data', {})
    if section is None:
        return False
    if enabled:
        return 'rec_auto_send' not in section
    return section.get('rec_auto_send') is False


def _change(camera, guide, enabled):
    index, label = (0, 'ON') if enabled else (1, 'OFF')

    def check_previous(camera, guide):
        assert camera.menu()['selected_item']['value'] == 1 - index

    apply_menu_choice(camera, guide, ITEM, index, label, observe=check_previous)

    def verify(camera, guide):
        with guide.step(f'Check AUTO IMAGE TRANSFER {label}'):
            assert camera.word('FM_recAutoSend') == int(enabled)
            camera.return_to_shooting()
            camera.wait_until(lambda: _saved(camera, enabled), f'Save AUTO IMAGE TRANSFER {label}', seconds=15)

    camera.verify_option(ITEM, index, verify)


@card_files(WRITABLE_CARD)
@walkthrough('Keep AUTO IMAGE TRANSFER off across a restart and restore ON', role='test')
def transfer(camera, guide):
    _open(camera, guide)
    with guide.step('Check the unpaired phone and empty transfer queue'):
        rows = _rows(camera)
        assert rows['PAIRED PHONE'].value.utf8 == b'NOT PAIRED'
        assert rows['CONNECT NOW'].disabled
        assert rows['FORGET PHONE'].disabled
        assert rows['QUEUED IMAGES'].value.utf8 == b'0'
        assert rows['TRANSFER STATUS'].value.utf8
        assert rows['CANCEL QUEUED ITEMS'].disabled
        assert not rows['SCAN QR CODE'].disabled
        assert camera.word('FM_recAutoSend') == 1
    _change(camera, guide, False)
    with guide.fixture('Turn the camera off and on with the same SD card'):
        camera.power_cycle()
    camera.wait_until(lambda: camera.word('FM_recAutoSend') == 0, 'Reload AUTO IMAGE TRANSFER OFF', seconds=15)
    _change(camera, guide, True)


@card_files(WRITABLE_CARD)
@still_capture_inputs
@walkthrough('Scan one Companion code and cancel pairing', role='test')
def scan(camera, guide):
    camera.prepare_still_capture()
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    _open(camera, guide)
    show_code(camera)
    _command(camera, guide, 'rec_scan', 'SCAN QR CODE')
    with guide.step('Take one picture of the pairing code'):
        camera.advance(280_000_000)
        shutter(camera)
    with guide.step('Check the phone name and cancel'):
        wait_review(camera, expected=('PAIR WITH COMPANION?', 'Test Hotspot', 'PAIR', 'CANCEL'))
        assert not camera.focalized_ui_menu.open(camera.board)
        camera.press('menu', capture=False)
    camera.wait_until(lambda: not review_open(camera), 'Dismiss the pairing prompt')
    # Keep the same code in view. A one-shot scan must not offer it again.
    camera.advance(230_000_000)
    assert not review_open(camera)


@card_files({**WRITABLE_CARD, RECEIVER: TEST})
@still_capture_inputs
@walkthrough('Cancel a queued transfer and forget the phone', role='test')
def queue(camera, guide):
    from tools.focalized_ui.host_status import host_status_addresses

    menu, display = camera.focalized_ui_menu, camera.focalized_ui_display
    revisions = host_status_addresses(camera.symbols)

    def wait_rows(before, description, expected, seconds=15):
        # Text can already be in a layer while the menu is still publishing.
        # Keep the wait passive and query the UI task only after presentation.
        def ready():
            if not display.presented_after(camera.board, before) or not menu.laid_out(camera.board):
                return False
            if camera.word(revisions['presented']) != camera.word(revisions['requested']):
                return False
            page = menu.snapshot(camera.board)
            return (page is not None and page.title.utf8 == b'COMPANION APP SETUP'
                    and not page.popup_open and expected.issubset(drawn_texts(camera.board, camera.symbols)))

        camera.wait_until(ready, description, seconds=seconds, track_frames=False)
        return _rows(camera)

    camera.prepare_still_capture()
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    with guide.step('Take a photo with the paired phone offline'):
        photo = camera.take_photo()
        jpeg = camera.card_file(photo['path'])
        flow = delivery_address(camera)
        camera.wait_until(lambda: delivery(camera.board, flow).retries > 0,
                          'Retry delivery with the hotspot offline', seconds=45, track_frames=False)
        counters = delivery(camera.board, flow)
        assert counters.last_failure in (1, 2) and not counters.wifi_joins, counters
    _open(camera, guide)
    with guide.step('Check the paired phone and pending image'):
        rows = wait_rows(0, 'Show the saved phone and queued image', {'Test Hotspot', '1'})
        if counters.last_failure == 2:
            assert rows['TRANSFER STATUS'].value.utf8 == b'NO WI-FI'
        assert rows['PAIRED PHONE'].value.utf8 == b'Test Hotspot'
        assert rows['QUEUED IMAGES'].value.utf8 == b'1'
        assert rows['CONNECT NOW'].disabled
        assert not rows['CANCEL QUEUED ITEMS'].disabled
    before = display.frame_count(camera.board)
    _command(camera, guide, 'rec_cancel', 'CANCEL QUEUED ITEMS')
    with guide.step('Check the original photo and phone are still saved'):
        rows = wait_rows(before, 'Empty the queue', {'Test Hotspot', '0', 'IDLE'}, seconds=30)
        assert rows['QUEUED IMAGES'].value.utf8 == b'0'
        assert rows['CANCEL QUEUED ITEMS'].disabled
        assert camera.card_file(photo['path']) == jpeg
        assert camera.card_file(RECEIVER) == TEST
        canceled = delivery(camera.board, flow)
        assert canceled[:4] == (1, 1, 0, 1) and canceled.last_failure in (1, 2), canceled
    before = display.frame_count(camera.board)
    _command(camera, guide, 'rec_forget', 'FORGET PHONE')
    with guide.step('Check the phone is no longer paired'):
        rows = wait_rows(before, 'Forget the saved phone', {'NOT PAIRED', '0', 'IDLE'})
        assert rows['PAIRED PHONE'].value.utf8 == b'NOT PAIRED'
        assert rows['CONNECT NOW'].disabled
        assert rows['FORGET PHONE'].disabled
        assert not any(camera.card_file(RECEIVER))


@card_files({**WRITABLE_CARD, RECEIVER: TEST})
@walkthrough('Connect to the paired phone once with automatic transfer off', role='test')
def connect(camera, guide):
    _change(camera, guide, False)
    _open(camera, guide)
    flow = delivery_address(camera)
    with guide.step('Check the saved phone and empty queue'):
        rows = _rows(camera)
        assert not rows['CONNECT NOW'].disabled
        assert rows['TRANSFER STATUS'].value.utf8 == b'OFF'
    _command(camera, guide, 'rec_connect', 'CONNECT NOW')
    with guide.step('Check that an unavailable hotspot ends the attempt'):
        def done():
            return bool({'NO WI-FI', 'WI-FI ERROR'}.intersection(drawn_texts(camera.board, camera.symbols)))

        camera.wait_until(done, 'Show the connection failure', seconds=50, track_frames=False)
        camera.advance(120_000_000)
        rows = _rows(camera)
        assert not rows['CONNECT NOW'].disabled
        assert rows['TRANSFER STATUS'].value.utf8 in (b'NO WI-FI', b'WI-FI ERROR')
        counters = delivery(camera.board, flow)
        assert counters[:5] == (0, 0, 0, 0, 0) and counters.attempt == 1, counters
        assert camera.word('FM_recAutoSend') == 0
        assert camera.card_file(RECEIVER) == TEST
