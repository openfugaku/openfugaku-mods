"""Send ULTRAFINE-sized JPEGs to a phone: every byte arrives, and the camera returns when either side stops."""
import json

from fujimod.walkthroughs import ref, walkthrough
from emulator.viewer.shutter import TICKS_PER_SECOND
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.companion_phone import JOINING, NEIGHBOR, Phone, photo
from tools.walkthroughs.fixtures import access_point, card_files, phone
from tools.walkthroughs.target import firmware_id

PHOTO, NEXT_PHOTO = 'DCIM/100_FUJI/DSCF0001.JPG', 'DCIM/100_FUJI/DSCF0002.JPG'
X100T = firmware_id() == 'x100t-111'         # numbers these menus differently
WIRELESS = ref(menu='ui_playback_menu_node', key=174 if X100T else 170)
RESIZE = ref(menu=0x58 if X100T else 0x60, key=1)  # WIRELESS SETTINGS, RESIZE IMAGE FOR SMARTPHONE
ONE_PHOTO_PER_CONNECTION = firmware_id() == 'xe2-411'
STOCK_LARGEST = 0xbb8000                    # what stock's send buffer is allowed to hold
PIECE = 0xc00000                            # what one read brings in
NEXT_LOAD = 0xb00000                        # the phone's next request then ends past the first piece
BUFFER, NEXT_BUFFER = 0x4760b020, 0x4820b100  # stock's send buffer and the one after it, on every body
LARGEST = 33_700_000                        # near the largest ULTRAFINE file
OTHER = 14_000_000                          # two pieces
SMALL = 8_000_000                           # stock itself sends this in one piece
OK = 0x2001
UNCACHED = 0x40000000                       # the buffer's address is the uncached view of its memory
LAST_BYTES = 0x400                          # of an answer, watched until the next piece replaces them
SWITCHING_OFF = 15                          # UI_MODE_FORCE_POWOFF


def wait(camera, what, until, seconds):
    end = camera.board.virtual_ticks + round(seconds * TICKS_PER_SECOND)
    camera.wait_until(until, what, seconds=seconds + 1, until_tick=end)


def settle(camera, seconds):
    end = camera.board.virtual_ticks + round(seconds * TICKS_PER_SECOND)
    wait(camera, 'the screen settles', lambda: camera.board.virtual_ticks >= end, seconds)


def page(camera):
    return camera.render_probe()['current_page']


def press_through(camera, what, seconds=8):
    """Press OK and wait for the screen it opens."""
    before = page(camera)
    camera.press('ok', navigation=True, capture=False)
    wait(camera, what, lambda: page(camera) != before, seconds)
    settle(camera, 1.5)


def send_at_full_size(camera, guide):
    """RESIZE IMAGE FOR SMARTPHONE OFF: the phone receives the file itself."""
    with guide.step('Turn RESIZE IMAGE FOR SMARTPHONE off'):
        camera.open_menu_item(RESIZE)
        if camera.menu()['cursor'] != 1:        # ON, OFF
            camera.press('down', navigation=True)
        camera.press('ok', navigation=True)
    camera.return_to_shooting()


def press_button(camera, name):
    camera.set_input(name, 'pressed', edge=True)
    settle(camera, .2)
    camera.set_input(name, 'released', edge=False)


def press_playback(camera):
    press_button(camera, 'playback_button')
    settle(camera, 1.5)


def offer(camera, guide, receiver, *, older=False):
    """Show the photo, join the phone to the camera and accept it."""
    press_playback(camera)
    if older:
        camera.press('left', navigation=True, capture=False)
        settle(camera, 1.5)
    camera.press('menu', navigation=True)
    for _ in range(32):
        if (camera.menu().get('selected_item') or {}).get('value') == WIRELESS.key:
            break
        camera.press('down', navigation=True)
    with guide.step('Choose WIRELESS COMMUNICATION'):
        assert (camera.menu().get('selected_item') or {}).get('value') == WIRELESS.key
    camera.press('ok', navigation=True)
    settle(camera, 2)
    before = page(camera)
    receiver.join()
    wait(camera, 'the phone asks to connect', lambda: receiver.finished or page(camera) != before, 10)
    assert receiver.error is None, receiver.error
    settle(camera, 1)
    press_through(camera, 'the phone is accepted')


def photo_on_card(size, *more):
    """Preboot inputs: photos of these sizes on the SD card, a phone and another network nearby."""
    files = dict(zip((PHOTO, NEXT_PHOTO), map(photo, (size, *more))))

    def decorate(function):
        function = access_point(NEIGHBOR)(phone(JOINING)(card_files(files)(function)))
        return needs_built('lib-encoder/exr2')(function)
    return decorate


def after_the_buffer(camera):
    end = BUFFER + PIECE
    return bytes(camera.board.inspect_memory(end, NEXT_BUFFER - end, 0))


def send(camera, guide, size, *, full_size=True):
    """Send the photo; the phone must hold every byte of it afterwards."""
    camera.return_to_shooting()
    if full_size:
        send_at_full_size(camera, guide)
    with Phone(camera) as receiver:
        offer(camera, guide, receiver)
        between = after_the_buffer(camera)
        camera.press('ok', navigation=True, capture=False)
        wait(camera, 'the photo is sent', lambda: receiver.finished, 60)
        with guide.step('No piece was read past the end of the buffer'):
            assert after_the_buffer(camera) == between
        with guide.step('The phone has the photo'):
            assert receiver.error is None, receiver.error
            assert receiver.done, ('The camera did not send the photo', receiver.state, len(receiver.data))
        guide.report['wireless'] = dict(photo=size, received=len(receiver.data))
        if full_size:
            assert (receiver.offered, len(receiver.data)) == (size, size), \
                (receiver.offered, len(receiver.data))
            assert bytes(receiver.data) == photo(size), 'The phone received other bytes'
        else:
            assert 0 < len(receiver.data) < size and receiver.data[:2] == b'\xff\xd8', len(receiver.data)


def shoots_again(camera, guide, within):
    """The camera shows the photo again, as stock does, and PLAY returns to shooting: the next photo is saved."""
    wait(camera, 'the photo is shown again', lambda: camera.render_probe()['ui_mode'] == 4, within)
    press_playback(camera)
    camera.return_to_shooting()
    with guide.step('The camera shoots again'):
        camera.take_photo()


@photo_on_card(STOCK_LARGEST - 1000)
@walkthrough('Send a JPEG that fits the send buffer', role='test', feature='jpeg_max')
def fits(camera, guide):
    send(camera, guide, STOCK_LARGEST - 1000)


@photo_on_card(STOCK_LARGEST + 1000)
@walkthrough('Send a JPEG just larger than the send buffer', role='test', feature='jpeg_max')
def just_larger(camera, guide):
    send(camera, guide, STOCK_LARGEST + 1000)


@photo_on_card(LARGEST)
@walkthrough('Send a JPEG near the largest ULTRAFINE size', role='test', feature='jpeg_max')
def largest(camera, guide):
    send(camera, guide, LARGEST)


@photo_on_card(OTHER, LARGEST)
@walkthrough('Send two large JPEGs in one connection', role='test', feature='jpeg_max')
def two_photos(camera, guide):
    """In one connection, or in two where stock ends the connection after each photo."""
    camera.return_to_shooting()
    send_at_full_size(camera, guide)
    with Phone(camera, photos=2) as receiver:
        offer(camera, guide, receiver)          # playback opens on the newest photo
        next_photo(camera, guide, receiver, LARGEST)
        if not ONE_PHOTO_PER_CONNECTION:
            camera.press('left', navigation=True, capture=False)
            settle(camera, 1.5)
            next_photo(camera, guide, receiver, OTHER)
            return
    press_playback(camera)
    with Phone(camera) as receiver:
        offer(camera, guide, receiver, older=True)
        next_photo(camera, guide, receiver, OTHER)


def next_photo(camera, guide, receiver, size):
    count = len(receiver.received) + 1
    camera.press('ok', navigation=True, capture=False)
    wait(camera, 'the photo is sent', lambda: receiver.error or len(receiver.received) >= count, 60)
    with guide.step(f'The phone has the photo of {size:,} bytes'):
        assert receiver.error is None, receiver.error
        assert receiver.received[-1] == photo(size), 'The phone received other bytes'
    settle(camera, 2)


@photo_on_card(LARGEST)
@walkthrough('Send a large JPEG resized for the phone', role='test', feature='jpeg_max')
def resized(camera, guide):
    send(camera, guide, LARGEST, full_size=False)


@photo_on_card(LARGEST)
@walkthrough('Cancel a large JPEG while it is sent', role='test', feature='jpeg_max')
def cancelled(camera, guide):
    camera.return_to_shooting()
    send_at_full_size(camera, guide)
    with Phone(camera, hold_at=NEXT_LOAD) as receiver:
        offer(camera, guide, receiver)
        camera.press('ok', navigation=True, capture=False)
        wait(camera, 'the second piece is needed', lambda: receiver.finished or receiver.holding, 60)
        assert not receiver.finished, (receiver.error, len(receiver.data))
        press_button(camera, 'disp_back_button')
        settle(camera, .2)
        receiver.go_on()
        with guide.step('Press BACK during the send'):
            wait(camera, 'the phone is told', lambda: receiver.finished, 5)
            assert not receiver.done and len(receiver.data) < LARGEST, len(receiver.data)
            assert '0x201f' in receiver.error, receiver.error       # canceled, as from stock
        shoots_again(camera, guide, 25)      # stock's closing screen: up to 19 s on the X70


@photo_on_card(LARGEST)
@walkthrough('Lose the phone while a large JPEG is sent', role='test', feature='jpeg_max')
def phone_leaves(camera, guide):
    camera.return_to_shooting()
    send_at_full_size(camera, guide)
    with Phone(camera, leave_after=PIECE) as receiver:
        offer(camera, guide, receiver)
        camera.press('ok', navigation=True, capture=False)
        wait(camera, 'the phone leaves', lambda: receiver.finished, 60)
        assert receiver.left, (receiver.error, len(receiver.data))
        with guide.step('The phone leaves during the send'):
            settle(camera, 5)
        if camera.render_probe()['ui_mode'] != 4:       # the X70 is back at the photo by itself
            press_button(camera, 'disp_back_button')
        shoots_again(camera, guide, 10)


def begin(camera, guide, receiver):
    camera.return_to_shooting()
    send_at_full_size(camera, guide)
    offer(camera, guide, receiver)
    camera.press('ok', navigation=True, capture=False)


def sd_card(camera):
    return json.loads(camera.board.native.card_state('sd'))


def later_piece_loading(camera, receiver):
    """Run until the SD card is being read for a piece after the first."""
    wait(camera, 'the second piece is needed', lambda: receiver.finished or receiver.holding, 60)
    assert not receiver.finished, (receiver.error, len(receiver.data))
    assert not sd_card(camera)['busy']
    receiver.go_on()
    wait(camera, 'the SD card is read', lambda: receiver.finished or sd_card(camera)['busy'], 10)
    assert not receiver.finished, (receiver.error, len(receiver.data))


def failed(camera, receiver, seconds=30):
    wait(camera, 'the phone is told', lambda: receiver.finished, seconds)
    assert not receiver.done and NEXT_LOAD <= len(receiver.data) < receiver.offered, len(receiver.data)


def sends_a_small_photo(camera, guide):
    """The camera shoots, and then sends a photo that stock itself can send."""
    shoots_again(camera, guide, 30)
    settle(camera, 2)                           # stock may miss a PLAY right after the shot
    with Phone(camera) as receiver:
        camera.return_to_shooting()
        offer(camera, guide, receiver, older=True)
        camera.press('ok', navigation=True, capture=False)
        wait(camera, 'the photo is sent', lambda: receiver.finished, 60)
        with guide.step('The next photo is sent'):
            assert receiver.error is None, receiver.error
            assert receiver.done and receiver.offered == len(receiver.data), (receiver.offered, len(receiver.data))


def check_answers(receiver, ranges):
    assert receiver.error is None, (receiver.error, len(receiver.answers))
    for (offset, length), (status, body) in zip(ranges, receiver.answers, strict=True):
        assert (status, len(body)) == (OK, length), (hex(offset), hex(status), len(body))
        assert body == photo(LARGEST)[offset:offset + length], hex(offset)


# Across the end of the first piece, the same again, back at the start, across a later boundary, and back once
# more. The camera closes the file once the phone has its last bytes, so those come at the end.
OUT_OF_ORDER = ((PIECE - 0x10000, 0x20000), (PIECE - 0x10000, 0x20000), (0, 0x100000),
                (2 * PIECE - 0x7fff, 0x12345), (1, 0x8001))
# Each needs a piece of its own, and the second is asked for before the first is there.
EARLY = ((PIECE - 0x400000, 0x3f0000), (2 * PIECE, 0x100000))


@photo_on_card(LARGEST)
@walkthrough('A phone asks for parts of a large JPEG out of order', role='test', feature='jpeg_max')
def out_of_order(camera, guide):
    with Phone(camera, ranges=OUT_OF_ORDER) as receiver:
        begin(camera, guide, receiver)
        wait(camera, 'the photo is sent', lambda: receiver.finished, 120)
        with guide.step('Every part is the one asked for'):
            check_answers(receiver, OUT_OF_ORDER)
            assert bytes(receiver.data) == photo(LARGEST), 'The phone received other bytes'


@photo_on_card(LARGEST)
@walkthrough('A phone asks for another piece before it has the last answer', role='test', feature='jpeg_max')
def asks_early(camera, guide):
    end = BUFFER - UNCACHED + EARLY[0][1]
    native = camera.board.native
    with Phone(camera, early=(*EARLY, 0)) as receiver:
        native.memory_watch_begin([(end - LAST_BYTES, end)], 200_000)
        begin(camera, guide, receiver)
        wait(camera, 'the photo is sent', lambda: receiver.finished, 120)
        records = native.memory_watch_state()['records']
        native.memory_watch_end()
        with guide.step('Both parts are the ones asked for'):
            check_answers(receiver, EARLY)
            assert bytes(receiver.data) == photo(LARGEST), 'The phone received other bytes'
            # Playback itself reads the first piece, for the photo's header.
            _, _, first, *later = copied_between_loads(records)
            assert first == LAST_BYTES and set(later) <= {0, LAST_BYTES}, (first, later)


def copied_between_loads(records):
    """How many of the watched bytes the camera copied out before each load from the SD card replaced them."""
    copied, loading = [0], False
    for record in records:
        if record['source'] == 'model-bus-write':
            if not loading:
                copied.append(0)
            loading = True
        elif record['source'] == 'cpu-read':
            copied[-1] += record['size']
            loading = False
    return copied


@photo_on_card(LARGEST)
@walkthrough('A phone asks for more than a piece at a time', role='test', feature='jpeg_max')
def large_requests(camera, guide):
    """Stock keeps a request open until the end of the range it was told is loaded, so a range that
    ends past the piece leaves the send waiting for good."""
    with Phone(camera, part=PIECE + 0x100000) as receiver:
        begin(camera, guide, receiver)
        wait(camera, 'the photo is sent', lambda: receiver.finished, 60)
        with guide.step('The phone has the photo'):
            assert receiver.error is None, receiver.error
            assert bytes(receiver.data) == photo(LARGEST), 'The phone received other bytes'


@photo_on_card(SMALL, OTHER)
@walkthrough('Lose the phone inside a piece', role='test', feature='jpeg_max')
def phone_leaves_inside_a_piece(camera, guide):
    with Phone(camera, abandon=(PIECE + 0x8000, 0x100000, 0x40000)) as receiver:
        begin(camera, guide, receiver)
        wait(camera, 'the phone leaves', lambda: receiver.finished, 60)
        assert receiver.left, receiver.error
    sends_a_small_photo(camera, guide)


@photo_on_card(SMALL, OTHER)
@walkthrough('Cancel while a piece is read from the SD card', role='test', feature='jpeg_max')
def cancelled_while_reading(camera, guide):
    with Phone(camera, hold_at=NEXT_LOAD) as receiver:
        begin(camera, guide, receiver)
        later_piece_loading(camera, receiver)
        with guide.step('Press BACK while the SD card is read'):
            press_button(camera, 'disp_back_button')
            failed(camera, receiver)
    sends_a_small_photo(camera, guide)


@photo_on_card(SMALL, OTHER)
@walkthrough('Reads of the SD card fail and are repeated during a send', role='test', feature='jpeg_max')
def read_error(camera, guide):
    """Stock's driver repeats a failed read a few times. One that keeps failing it reports as good, on every
    path, so only the SD card's absence reaches the send as a failure (sd_card_removed)."""
    with Phone(camera, hold_at=NEXT_LOAD) as receiver:
        begin(camera, guide, receiver)
        wait(camera, 'the second piece is needed', lambda: receiver.finished or receiver.holding, 60)
        camera.board.native.card_data_fault('sd', json.dumps(dict(
            direction='read', sector=None, after_sectors=8, occurrences=2)))
        receiver.go_on()
        wait(camera, 'the photo is sent', lambda: receiver.finished, 60)
        with guide.step('The phone has the photo'):
            assert receiver.error is None, receiver.error
            assert len(sd_card(camera)['fault_history']) == 2
            assert bytes(receiver.data) == photo(OTHER), 'The phone received other bytes'
        camera.board.native.card_clear_data_faults('sd')
    sends_a_small_photo(camera, guide)


@photo_on_card(OTHER)
@walkthrough('Take the SD card out during a send', role='test', feature='jpeg_max')
def sd_card_removed(camera, guide):
    with Phone(camera, hold_at=NEXT_LOAD) as receiver:
        begin(camera, guide, receiver)
        wait(camera, 'the second piece is needed', lambda: receiver.finished or receiver.holding, 60)
        with guide.step('Take the SD card out before the second piece is read'):
            camera.board.native.card_contacts('sd', False, False)
            receiver.go_on()
            failed(camera, receiver, 10)
        # Without its SD card a stock camera switches off, wherever it is.
        wait(camera, 'the camera switches off', lambda: camera.render_probe()['ui_mode'] == SWITCHING_OFF, 40)
        wait(camera, 'the camera is off', lambda: json.loads(camera.board.native.observation())['power_off'], 20)
