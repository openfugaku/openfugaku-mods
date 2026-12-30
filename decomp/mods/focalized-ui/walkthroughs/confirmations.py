"""GL's confirmations ask, cancel and complete their operations by stock's routines."""
from tools.walkthroughs.applicability import needs_capability
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import card_files, earlier_photo
from tools.walkthroughs.lens import take_photo
from emulator.viewer.probe_table import ProbeTable

def _wait_dialog(camera):
    try:
        camera.wait_until(lambda: camera.focalized_ui_menu.open(camera.board)
                          and camera.menu().get('screen_kind') == 'confirmation',
                          'GL confirmation', seconds=15, track_frames=False)
    except Exception:
        _state(camera, camera.guide)
        raise


@walkthrough('Cancel and confirm FORMAT through the GL dialog')
def format_card(camera, guide):
    handoffs = _observe(camera, 'Focalized_sessionStockBeginHandoff')
    calls = []
    address = camera.symbols['fs_format_fat32']
    def observe(cpu):
        calls.append(camera.board.instructions)
    for alias in (0, 0x40000000):
        camera._probes.setdefault(address + alias, [])
        camera.__dict__.setdefault('_observation_probes', ProbeTable()).setdefault(address + alias, []).append(observe)
    for core in (0, 1):
        camera.board.native.instruction_points(core, sorted(camera._probes))
    photo = take_photo(camera)
    item = ref(menu='ui_setup_menu_node', key=0x86)
    camera.open_menu_item(item)
    _wait_dialog(camera)
    with guide.step('Cancel FORMAT'):
        assert camera.menu()['cursor'] == 1
    camera.press('ok', navigation=True, capture=False)
    _wait_menu(camera)
    assert not calls
    camera.wait_until(lambda: _jpeg_paths(camera) is not None, 'idle card', seconds=15,
                      track_frames=False)
    assert _jpeg_paths(camera) == {photo['path'].upper().removeprefix('C:')}, _jpeg_paths(camera)
    camera.open_menu_item(item)
    _wait_dialog(camera)
    camera.press('down', navigation=True)
    with guide.step('Confirm FORMAT'):
        assert camera.menu()['cursor'] == 0
    camera.press('ok', navigation=True, capture=False)
    _wait_rec(camera)
    camera.wait_until(lambda: _formatted(camera), 'the formatted SD card',
                      seconds=30, track_frames=False)
    with guide.step('Stock format erases the card'):
        assert len(calls) == 1, calls
        assert _jpeg_paths(camera) == set()
    guide.report['native_format_calls'] = calls
    assert not handoffs, handoffs


def _formatted(camera):
    """The SD card holds no photo; between stock's format writes it has no
    file system yet, as GL closes before the format ends."""
    from tools.emulator.prepare.card import InvalidFile
    try:
        return _jpeg_paths(camera) == set()
    except InvalidFile:
        return False


def _wait_rec(camera):
    """GL and stock's menu closed, as stock returns to REC after the operation."""
    camera.wait_until(lambda: camera.focalized_ui_menu.closed(camera.board) and not camera.menu_active(),
                      'REC after the operation', seconds=15, track_frames=False)


def _wait_menu(camera):
    try:
        camera.wait_until(lambda: camera.focalized_ui_menu.open(camera.board)
                          and camera.menu().get('screen_kind') != 'confirmation'
                          and camera.word('Focalized_sessionPhase') == 2,
                          'GL menu after native confirmation', seconds=15, track_frames=False)
    except Exception:
        _state(camera, camera.guide)
        raise


def _observe(camera, name, sequence=None, paths=False):
    """Record each call's R0-R2; with `sequence`, also append (name, those
    registers) to it, so calls to several routines keep their order. With
    `paths`, record the text R0 names as well, which names the file a delete
    removes."""
    from fujimod.emulator import registers
    calls = []
    address = camera.symbols[name]
    def observe(cpu):
        call = [cpu.reg_read(r) for r in (registers.R0, registers.R1, registers.R2)]
        if paths: call.append(_guest_text(camera, call[0]))
        calls.append(call)
        if sequence is not None: sequence.append((name, call))
    for alias in (0, 0x40000000):
        camera._probes.setdefault(address + alias, [])
        camera.__dict__.setdefault('_observation_probes', ProbeTable()).setdefault(address + alias, []).append(observe)
    for core in (0, 1):
        camera.board.native.instruction_points(core, sorted(camera._probes))
    return calls


def _guest_text(camera, address, capacity=128):
    """The NUL-terminated text at `address`, or '' when it cannot be read."""
    try:
        raw = bytes(camera.board.read_memory(address, capacity, 0))
    except Exception:
        return ''
    return raw.split(b'\0', 1)[0].decode('utf-8', 'replace')


class _PhotoDeletes:
    """A live view of delete calls that name a path under the card's DCIM tree.

    The SD boot runtime confirms the boot release once the camera has
    started, and replacing its own FUJIMOD/SYSTEM state file deletes
    STATE.JSN and STATE.JS~; in these walks that lands while playback opens.
    Those calls remove no photograph."""

    def __init__(self, calls):
        self.calls = calls

    @staticmethod
    def _photo(call):
        path = call[3].replace('\\', '/').upper()
        if len(path) > 1 and path[1] == ':': path = path[2:]
        return path.lstrip('/').startswith('DCIM/')

    def __iter__(self):
        return (call for call in self.calls if self._photo(call))

    def __len__(self):
        return sum(1 for _ in self)

    def __getitem__(self, index):
        return list(self)[index]

    def __bool__(self):
        return len(self) != 0

    def __repr__(self):
        return repr(list(self))


def _open_playback(camera, key, option=None):
    from tools.walkthroughs.navigation import select_value
    from .hero import _move_to_row
    if not camera.focalized_ui_menu.open(camera.board): camera.press('menu', navigation=True)
    from .hero import _published_snapshot
    if _published_snapshot(camera).popup_open: camera.press('back', navigation=True)
    _move_to_row(camera, 'PLAYBACK MENU', {0xb3:'ERASE', 0xb7:'PROTECT', 0xb4:'RED EYE REMOVAL'}[key])
    camera.press('ok', navigation=True)

    if option is not None:
        select_value(camera, option)
        camera.press('ok', navigation=True, capture=False)
    _wait_dialog(camera)


def _jpeg_paths(camera):
    from tools.emulator.prepare.card import CardFiles
    result = set()
    def visit(entries):
        for entry in entries:
            if entry['kind'] == 'directory': visit(entry['children'])
            elif entry['path'].upper().endswith('.JPG'): result.add(entry['path'].upper())
    card = CardFiles.for_board(camera.board)
    if card.state()['busy']: return None
    visit(card.tree()['entries'])
    return result


# Stock's own ERASE ALL FRAMES and PROTECT SET ALL / RESET ALL
# (tests/test_stock_confirmations_direct.py) end in the playback display with
# stock's menu closed, the playback controller (machine 55) in state 1 and
# machines 15, 58, 64 and 87 in state 0; ERASE ALL leaves no files, SET ALL
# marks every photo read-only and RESET ALL clears every flag.
def _machines(camera, *machines):
    import struct
    states = camera.symbols['record_transition_state']
    return {machine: struct.unpack('<H', bytes(camera.board.read_memory(
        states + 2 * machine, 2, 0)))[0] for machine in machines}


def _read_only(camera):
    from tools.emulator.prepare.card import CardFiles
    from tools.photo_files import read_only_photos
    card = CardFiles.for_board(camera.board)
    if card.state()['busy']: return None
    return {path.upper().removeprefix('C:') for path in read_only_photos(card.medium())}


def _wait_playback(camera, files, read_only):
    """GL closed over the playback display, as stock's own path ends."""
    def state():
        return dict(focalized_ui_closed=camera.focalized_ui_menu.closed(camera.board), menu_active=camera.menu_active(),
                    machines=_machines(camera, 15, 55, 58, 64, 76, 87))
    expected = dict(focalized_ui_closed=True, menu_active=False,
                    machines={15: 0, 55: 1, 58: 0, 64: 0, 76: 0, 87: 0})
    try:
        camera.wait_until(lambda: state() == expected, 'the playback display after the operation',
                          seconds=15, track_frames=False)
    except Exception:
        camera.guide.report.setdefault('playback_returns', []).append(dict(
            state=state(), expected=expected,
            words={name: camera.word(name) for name in ('Focalized_sessionPhase', 'session_error')}))
        raise
    camera.wait_until(lambda: (files is None or _jpeg_paths(camera) == files) and _read_only(camera) == read_only,
                      'the operation on the card', seconds=5, track_frames=False)


def _confirm_all(camera, guide, key, option, title, effects):
    """Cancel, then confirm, option `option` of PLAYBACK MENU row `key`;
    `effects` are the calls of the routine that performs it."""
    _open_playback(camera, key, option)
    with guide.step('Cancel ' + title):
        assert camera.menu()['cursor'] == 1
    before = len(effects)
    camera.press('ok', navigation=True, capture=False)
    _wait_menu(camera)
    assert len(effects) == before, effects[before:]
    camera.press('back', navigation=True)
    _open_playback(camera, key, option)
    camera.press('up', navigation=True)
    with guide.step('Confirm ' + title):
        assert camera.menu()['cursor'] == 0
    camera.press('ok', navigation=True, capture=False)


# ERASE ALL FRAMES hands over to stock's own dialog, whose OK handler runs
# stock's checks before UI_EXE_PLAY_DELETE_ALL and shows its progress screen.
# The X-E2S refused GL's bare request: its question closed and nothing was
# erased.
_ERASE_ALL_PHOTOS = ('C:/DCIM/100_FUJI/DSCF0001.JPG', 'C:/DCIM/101_FUJI/DSCF0002.JPG')


@card_files({path.removeprefix('C:/'): earlier_photo() for path in _ERASE_ALL_PHOTOS})
@walkthrough('Cancel and confirm ERASE ALL FRAMES on stock dialog')
def erase_all(camera, guide):
    from tools.walkthroughs.navigation import select_value
    from tools.walkthroughs.photos import saved_photos
    from .hero import _move_to_row
    handoffs = _observe(camera, 'Focalized_sessionStockHandoff')
    camera.wait_until(lambda: _ERASE_ALL_PHOTOS[-1] in saved_photos(camera.board),
                      'the photos on the SD card', seconds=15, track_frames=False)
    camera.enter_playback(saved_photos(camera.board, strict=True)[_ERASE_ALL_PHOTOS[-1]])
    initial = _jpeg_paths(camera)
    assert initial == {path.removeprefix('C:') for path in _ERASE_ALL_PHOTOS}, initial
    playback = None
    for confirm in (False, True):
        camera.press('menu', navigation=True)
        _move_to_row(camera, 'PLAYBACK MENU', 'ERASE')
        camera.press('ok', navigation=True)
        select_value(camera, 3)
        menu = camera.render_probe()['current_page']
        camera.press('ok', navigation=True, capture=False)
        camera.wait_until(lambda: camera.render_probe()['current_page'] != menu
                          and len(handoffs) == 1 + confirm
                          and camera.focalized_ui_menu.closed(camera.board)
                          and not camera.focalized_ui_display.owns_display(camera.board),
                          "stock's ERASE ALL FRAMES dialog", seconds=15, track_frames=False)
        dialog = camera.render_probe()['current_page']
        with guide.step(('Confirm' if confirm else 'Cancel') + ' ERASE ALL FRAMES'):
            assert _jpeg_paths(camera) == initial
            if confirm: camera.press('up', navigation=False, capture=False)
        camera.press('ok', navigation=False, capture=False)
        files = set() if confirm else initial
        # CANCEL returns to stock's playback display; ERASE ALL ends on the same
        # display, with no GL surface left over the picture.
        def displayed(page):
            return page == playback if playback else page != dialog
        camera.wait_until(lambda: displayed(camera.render_probe()['current_page'])
                          and camera.focalized_ui_menu.closed(camera.board)
                          and not camera.focalized_ui_display.owns_display(camera.board)
                          and not camera.menu_active() and _jpeg_paths(camera) == files,
                          'the playback display after ERASE ALL FRAMES', seconds=30, track_frames=False)
        playback = camera.render_probe()['current_page']
        camera.capture()
    with guide.step('Every frame is erased, in the playback display'):
        assert _jpeg_paths(camera) == set()
        assert not camera.focalized_ui_display.owns_display(camera.board)
    guide.report['erased'] = sorted(initial)


@walkthrough('Cancel and confirm PROTECT SET ALL and RESET ALL')
def protect_all(camera, guide):
    handoffs = _observe(camera, 'Focalized_sessionStockBeginHandoff')
    flags = _observe(camera, 'fs_set_path_readonly')
    photos = [take_photo(camera), take_photo(camera)]
    camera.enter_playback(photos[-1])
    paths = {photo['path'].upper().removeprefix('C:') for photo in photos}
    camera.press('menu', navigation=True)
    _confirm_all(camera, guide, 0xb7, 1, 'PROTECT SET ALL', flags)
    _wait_playback(camera, paths, paths)
    with guide.step('Every photo is protected, in the playback display'):
        assert {call[1] for call in flags} == {1}, flags
    set_calls = len(flags)
    camera.press('menu', navigation=True)
    _confirm_all(camera, guide, 0xb7, 2, 'PROTECT RESET ALL', flags)
    _wait_playback(camera, paths, set())
    with guide.step('No photo is protected, in the playback display'):
        assert set_calls and {call[1] for call in flags[set_calls:]} == {0}, flags
    guide.report['native_protect_calls'] = flags
    assert not handoffs, handoffs


# GL's frame screens (frames.h) over stock's playback display. Stock's own
# ERASE FRAME and PROTECT FRAME (tests/test_stock_confirmations_direct.py)
# erase or protect the frame shown; its SELECTED FRAMES erases the marked ones.
# Each walkthrough checks the card's files and read-only flags against what
# those paths leave, and that no row hands the display to stock.
def _open_frames(camera, key, option):
    from tools.walkthroughs.navigation import select_value
    from .hero import _move_to_row, _published_snapshot
    if not camera.focalized_ui_menu.open(camera.board): camera.press('menu', navigation=True)
    if _published_snapshot(camera).popup_open: camera.press('back', navigation=True)
    _move_to_row(camera, 'PLAYBACK MENU', {0xb3: 'ERASE', 0xb7: 'PROTECT'}[key])
    camera.press('ok', navigation=True)
    select_value(camera, option)
    camera.press('ok', navigation=True, capture=False)


def _wait_frame(camera, index, description):
    """The frame screen showing frame `index` (from 0), stock idle."""
    camera.wait_until(lambda: camera.focalized_ui_menu.open(camera.board)
                      and camera.menu().get('screen_kind') == 'frames'
                      and camera.menu()['cursor'] == index
                      and not _machines(camera, 76)[76],
                      description, seconds=15, track_frames=False)


def _swipe(camera, left):
    from tools.walkthroughs.touch import touch_down, touch_move, touch_up, touch_wait
    start, end = (560, 240), (160, 240)
    if not left: start, end = end, start
    touch_down(camera, start)
    touch_wait(camera, .03)
    for fraction in (.33, .66, 1):
        touch_move(camera, (round(start[0] + (end[0] - start[0]) * fraction), start[1]))
        touch_wait(camera, .03)
    touch_up(camera, end)


# The two frames these walks erase, protect and browse are setup, not the
# shutter path under test: declare them on the card so each walk spends its
# budget on the frame screen instead of two full still pipelines.
TWO_PHOTOS = ('C:/DCIM/100_FUJI/DSCF0001.JPG', 'C:/DCIM/100_FUJI/DSCF0002.JPG')


def two_photos():
    return {path.removeprefix('C:/'): earlier_photo() for path in TWO_PHOTOS}


def _two_photos(camera):
    from tools.walkthroughs.photos import saved_photos
    photos = saved_photos(camera.board, strict=True)
    ordered = [photos[path] for path in TWO_PHOTOS]
    camera.enter_playback(ordered[-1])
    camera.press('menu', navigation=True)
    return [photo['path'].upper().removeprefix('C:') for photo in ordered]


def _wait_frames_closed(camera, description):
    """Stock's playback display, after a frame screen leaves: as from stock's
    own frame screens, the menu closes."""
    camera.wait_until(lambda: camera.focalized_ui_menu.closed(camera.board),
                      description, seconds=15, track_frames=False)


@card_files(two_photos())
@walkthrough('Mark and erase a frame from GL ERASE FRAME; a protected frame cannot be marked')
def erase_frame(camera, guide):
    handoffs = _observe(camera, 'Focalized_sessionStockBeginHandoff')
    deletes = _PhotoDeletes(_observe(camera, 'fs_delete_file_path', paths=True))
    paths = _two_photos(camera)
    _open_frames(camera, 0xb7, 0)
    _wait_frame(camera, 1, 'PROTECT FRAME on the second photo')
    camera.press('ok', navigation=True)
    camera.wait_until(lambda: _read_only(camera) == {paths[1]}, 'the protected second frame', seconds=15,
                      track_frames=False)
    _wait_frame(camera, 1, 'the protected frame, still shown')
    camera.press('back', navigation=True)
    _wait_frames_closed(camera, 'playback after PROTECT FRAME')
    _open_frames(camera, 0xb3, 1)
    _wait_frame(camera, 1, 'ERASE FRAME on the protected second photo')
    with guide.step('ERASE FRAME shows the protected frame with its key'):
        assert camera.menu()['cursor'] == 1
    camera.press('ok', navigation=True)
    camera.press('back', navigation=True)
    # Nothing was marked, so BACK leaves without asking.
    _wait_frames_closed(camera, 'playback after BACK with no marks')
    assert not deletes
    _open_frames(camera, 0xb3, 1)
    _wait_frame(camera, 1, 'ERASE FRAME again')
    camera.press('left', navigation=True)
    _wait_frame(camera, 0, 'the first frame')
    camera.press('ok', navigation=True)
    with guide.step('Mark the first frame'):
        assert camera.menu()['cursor'] == 0
    camera.press('back', navigation=True)
    _wait_dialog(camera)
    with guide.step('Cancel ERASE 1 FRAME'):
        assert camera.menu()['cursor'] == 1
    camera.press('ok', navigation=True, capture=False)
    _wait_frame(camera, 0, 'the frame screen after canceling')
    assert not deletes and _jpeg_paths(camera) == set(paths)
    camera.press('back', navigation=True)
    _wait_dialog(camera)
    camera.press('up', navigation=True)
    with guide.step('Confirm ERASE 1 FRAME'):
        assert camera.menu()['cursor'] == 0
    camera.press('ok', navigation=True, capture=False)
    camera.wait_until(lambda: _jpeg_paths(camera) == {paths[1]}, 'the erased frame', seconds=15,
                      track_frames=False)
    _wait_frames_closed(camera, 'playback after erasing')
    with guide.step('The marked frame is erased; the protected one remains protected'):
        assert len(deletes) == 1, deletes
        assert _jpeg_paths(camera) == {paths[1]} and _read_only(camera) == {paths[1]}
    assert not handoffs, handoffs


@card_files(two_photos())
@needs_capability('touchscreen')
@walkthrough('Mark and erase selected frames from the GL frame screen')
def erase_selected(camera, guide):
    handoffs = _observe(camera, 'Focalized_sessionStockBeginHandoff')
    deletes = _PhotoDeletes(_observe(camera, 'fs_delete_file_path', paths=True))
    paths = _two_photos(camera)
    _open_frames(camera, 0xb3, 2)
    _wait_frame(camera, 1, 'SELECTED FRAMES on the second photo')
    camera.press('ok', navigation=True)
    with guide.step('Mark the second frame'):
        assert camera.menu().get('screen_kind') == 'frames'
    camera.press('left', navigation=True)
    _wait_frame(camera, 0, 'the first frame')
    camera.press('ok', navigation=True)
    with guide.step('Mark the first frame'):
        assert camera.menu()['cursor'] == 0
    camera.press('ok', navigation=True)
    with guide.step('Unmark the first frame'):
        assert camera.menu()['cursor'] == 0
    _swipe(camera, left=True)
    _wait_frame(camera, 1, 'the second frame after a swipe')
    with guide.step('A swipe shows the marked second frame'):
        assert camera.menu()['cursor'] == 1
    camera.press('back', navigation=True)
    _wait_dialog(camera)
    with guide.step('Cancel erasing the marked frame'):
        assert camera.menu()['cursor'] == 1
    camera.press('ok', navigation=True, capture=False)
    _wait_frame(camera, 1, 'the frame screen after canceling')
    assert not deletes
    camera.press('back', navigation=True)
    _wait_dialog(camera)
    camera.press('up', navigation=True)
    with guide.step('Confirm erasing the marked frame'):
        assert camera.menu()['cursor'] == 0
    camera.press('ok', navigation=True, capture=False)
    camera.wait_until(lambda: _jpeg_paths(camera) == {paths[0]}, 'the erased frame', seconds=15,
                      track_frames=False)
    _wait_frames_closed(camera, 'playback after erasing')
    with guide.step('Only the marked frame is erased'):
        assert len(deletes) == 1, deletes
        assert _jpeg_paths(camera) == {paths[0]} and _read_only(camera) == set()
    assert not handoffs, handoffs


@card_files(two_photos())
@walkthrough('Protect and unprotect the shown frame from the GL frame screen')
def protect(camera, guide):
    handoffs = _observe(camera, 'Focalized_sessionStockBeginHandoff')
    flags = _observe(camera, 'fs_set_path_readonly')
    paths = _two_photos(camera)
    _open_frames(camera, 0xb7, 0)
    _wait_frame(camera, 1, 'PROTECT FRAME on the second photo')
    camera.press('ok', navigation=True)
    camera.wait_until(lambda: _read_only(camera) == {paths[1]}, 'the protected frame', seconds=15,
                      track_frames=False)
    _wait_frame(camera, 1, 'the protected frame, still shown')
    with guide.step('OK protects the shown frame and stays on it'):
        assert [call[1] for call in flags] == [1], flags
    camera.press('ok', navigation=True)
    camera.wait_until(lambda: _read_only(camera) == set(), 'the unprotected frame', seconds=15,
                      track_frames=False)
    _wait_frame(camera, 1, 'the unprotected frame, still shown')
    with guide.step('OK again unprotects it'):
        assert [call[1] for call in flags] == [1, 0], flags
        assert _jpeg_paths(camera) == set(paths)
    camera.press('back', navigation=True)
    _wait_frames_closed(camera, 'playback after PROTECT FRAME')
    assert not handoffs, handoffs



@walkthrough('Cancel and confirm RESET WIRELESS SETTINGS')
def wireless_reset(camera, guide):
    handoffs = _observe(camera, 'Focalized_sessionStockBeginHandoff')
    resets = _observe(camera, 'ui_clear_location_and_wifi_backup_settings')
    item = ref(menu=0x61, key=1)
    for accepted in (False, True):
        camera.open_menu_item(item)
        _wait_dialog(camera)
        if accepted: camera.press('up', navigation=True)
        with guide.step('Confirm wireless reset' if accepted else 'Cancel wireless reset'):
            assert camera.menu()['cursor'] == (0 if accepted else 1)
        camera.press('ok', navigation=True, capture=False)
        try:
            if accepted: _wait_rec(camera)
            else: _wait_menu(camera)
        finally:
            _state(camera, guide)
        assert len(resets) == int(accepted), resets
    assert not handoffs, handoffs


def _state(camera, guide):
    guide.report.setdefault('native_returns', []).append(dict(
        probe=camera.render_probe(),
        words={name: camera.word(name) for name in ('Focalized_sessionPhase', 'session_error')}))
