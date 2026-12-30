"""FUJIMOD SET-UP in Focalized UI through native input: every REC, SET-UP and
PLAY COLOR swatch and every BACKGROUND COLOR (GRAY, BLACK, the hues and the
muted hues), each chosen in its popup and shown on the page or the menu it
colors."""
from hashlib import sha256

from fujimod.walkthroughs import ref, walkthrough

from decomp.mods.focalized_ui.walkthroughs import menu_xp5
from emulator.testbed.guest_calls import guest_call
from tools.emulator.prepare.card import CardFiles
from tools import ota_server
from tools.focalized_ui.row_query import app_row
from tools.focalized_ui import observation
from tools.focalized_ui.drawn_text import drawn_hit_boxes, drawn_scroll_view, drawn_text_boxes, lp64
from tools.release import version
from tools.walkthroughs.applicability import needs_built, needs_capability, needs_linked
from tools.walkthroughs.fixtures import board_profile, ota_release
from tools.walkthroughs.heroes import scenario
from tools.walkthroughs.mod_text import shown_locale, shown_text
from tools.walkthroughs.waits import wait_focalized_ui_started
from tools.walkthroughs.text_entry import (accept, keyboard, observed_keyboard,
                                          shown_texts, tap_back, type_text)

PAGE = ref(menu='fujimod_setup_item')
BLACK, GRAY, HUES = -2, -1, 24
BACKUP_NONE, BACKUP_RUNNING, BACKUP_DONE = 0, 1, 2
BOOT_UNKNOWN, BOOT_MANUAL, BOOT_AUTOMATIC = 0xffffffff, 0, 1
# BOOT SETUP's questions (body/SetupBoot.c), each opening on CANCEL.
AUTOMATIC_QUESTION, MANUAL_QUESTION = 'BACK UP, THEN INSTALL?', 'RESTORE STOCK BOOT?'
BACKUP_BYTES = 128 * 1024 * 1024
# The rows of FUJIMOD SET-UP and its pages, by the labels body/menu.c declares.
MODS_ROW, WIFI_ROW, UPDATES_ROW = 'MODS', 'CONNECT WI-FI', 'CHECK FOR UPDATES'
CHANGE_ROW, BACKUP_ROW, REC_ROW = 'CHANGE', 'BACK UP INTERNAL DATA', 'REC COLOR'
SETUP_TITLE = 'FUJIMOD SET-UP'
# The labels BOOT SETUP's checks read, by their catalog keys
# (decomp/mods/locales): a camera with the language pack shows them in its
# language, the summary value (FM_SetupPage_bootText) too, as runtime text.
# The dialog title, questions and buttons are not translated and stay English.
BOOT_LABELS = dict(
    title=('lib-fujimod-setup-page/fujimod_setup.label', SETUP_TITLE),
    boot_setup=('lib-fujimod-setup-page/fujimod_setup.boot.boot_setup.label', 'BOOT SETUP'),
    change=('lib-fujimod-setup-page/fujimod_setup.boot.change.label', CHANGE_ROW),
    backup=('lib-fujimod-setup-page/fujimod_setup.backup.label', BACKUP_ROW),
    MANUAL=('lib-fujimod-setup-page/setup_boot_manual.label', 'MANUAL'),
    AUTOMATIC=('lib-fujimod-setup-page/setup_boot_automatic.label', 'AUTOMATIC'),
    manual_value=('lib-fujimod-setup-page/text.MANUAL', 'MANUAL'),
    automatic_value=('lib-fujimod-setup-page/text.AUTOMATIC', 'AUTOMATIC'),
)
BOOT_ROW, BOOT_CONFIRM_ROW = 'BOOT SETUP', 'CONFIRM BOOT SETUP'  # boot-setup's rows on X-Processor 5
# X-Processor 5's menu app, whose guides move by what it publishes (focalized-ui/walkthroughs/menu_xp5.py).
XP5_APP = 'Focalized_xp5CameraState'
# Each row's word, its default and the swatches committed through it: every
# swatch once, each row at least once.
SWATCH_ROWS = (
    ('REC COLOR', 'fujimod_setup_appearance_rec', 0, (1, 2, 3, 0)),
    ('SET-UP COLOR', 'fujimod_setup_appearance_setup', 5, (4, 6, 7, 5)),
    ('PLAY COLOR', 'fujimod_setup_appearance_play', 3, (8, 9, 10, 11)),
)
BACKGROUND = 'fujimod_setup_appearance_background'

# The update screen's buttons and FM_SetupState values from
# lib/fujimod-setup/include/fm_setup.h.
DOWNLOAD_ROW = 'DOWNLOAD'
RESTART_ROW = 'RESTART TO UPDATE'
SEARCH_AGAIN_ROW = 'SEARCH AGAIN'

NETWORK_BYTES_KEY = 'fm_setup_network_bytes'
WIFI_CONNECTED, WIFI_FAILED = 3, 4
UPDATE_AVAILABLE, UPDATE_DOWNLOADED = 3, 5


def _signed(word):
    return word - (1 << 32) if word & 0x80000000 else word


def _choose_swatch(camera, guide, label, word, current, swatch):
    camera.press('ok')
    # The grid is four swatches wide: UP and DOWN move a row, LEFT and RIGHT
    # one swatch.
    delta = swatch - current
    while delta >= 4:
        camera.press('down')
        delta -= 4
    while delta <= -4:
        camera.press('up')
        delta += 4
    for _ in range(abs(delta)):
        camera.press('right' if delta > 0 else 'left')
    with guide.step(f'Choose swatch {swatch + 1} for {label}'):
        pass
    camera.press('ok')
    camera.wait_until(lambda: camera.word(word) == swatch, f'{label} saved', seconds=5)
    with guide.step(f'{label} shows swatch {swatch + 1}'):
        assert camera.word(word) == swatch


def _xp5(camera):
    return XP5_APP in camera.symbols


def _to_setup_row_xp5(camera, seen):
    """Focus FUJIMOD SET-UP, the last row of its tab: UP from a tab's first row reaches its last."""
    for seen in menu_xp5._tabs(camera, seen):
        seen = menu_xp5._press(camera, 'right', 'focus on the rows', lambda seen: not seen.rail)
        index = seen.focused_index
        if sum(1 for status in seen.row_status[:seen.row_count] if status & observation.ROW_FOCUS) > 1:
            seen = menu_xp5._press(camera, 'up', 'the last row', lambda seen: seen.focused_index != index)
        if observation.shown_texts(seen)['focused_label'] == SETUP_TITLE:
            return seen
        menu_xp5._to_rail(camera, seen)
    raise AssertionError(f'no tab ends in {SETUP_TITLE}')


def _open_setup_xp5(camera, guide):
    seen = menu_xp5._open(camera, guide)
    with guide.step(f'Move to {SETUP_TITLE}'):
        seen = _to_setup_row_xp5(camera, seen)
    with guide.step(f'Open {SETUP_TITLE}'):
        depth = seen.depth + 1
        seen = menu_xp5._press(camera, 'ok', SETUP_TITLE, lambda seen: seen.depth == depth)
    camera.settle(camera.ticks_per_second)
    return seen


def _open_setup(camera, guide):
    if _xp5(camera):
        _open_setup_xp5(camera, guide)
        return
    menu, display = camera.focalized_ui_menu, camera.focalized_ui_display
    if not menu.open(camera.board):
        wait_focalized_ui_started(camera)
        with guide.step('Press MENU/OK'):
            camera.press('menu', capture=False)
            camera.wait_until(lambda: menu.open(camera.board) and display.owns_display(camera.board),
                              'Focalized UI presents the menu')
    with guide.step(t'Choose {PAGE.path()}'):
        camera.select_menu_item(PAGE)
    camera.open_menu_item(PAGE)
    with guide.step('FUJIMOD SET-UP'):
        pass


def _open_page(camera, guide):
    _open_setup(camera, guide)
    _focus_row(camera, REC_ROW)


def _setup_state(camera):
    """FM_Setup_state()'s one published state, read directly after one call."""
    state = guest_call(camera.board, camera.symbols['FM_Setup_state']) & 0xffffffff
    assert state
    return state


def _installed(camera):
    """FM_NandBootloader_installed(): 1 installed, 0 stock, negative refused."""
    return guest_call(camera.board, camera.symbols['FM_NandBootloader_installed'],
                      timeout_instructions=60_000_000) & 0xffffffff


def _state_text(camera, state, member, size=13):
    raw = bytes(camera.board.read_memory(state + _member(camera, member), size, 0))
    return raw.split(b'\0')[0].decode('ascii')


def _backup_name(camera, state):
    return _state_text(camera, state, 'backup_name')


def _first_backup_name(camera, state):
    """The body's first backup name, as lib/nand-backup names it: the body's
    letters and digits, at most five, then '_' while the 8.3 stem has room."""
    stem = ''.join(c for c in _state_text(camera, state, 'body', 32).upper() if c.isalnum())[:5]
    return f"{stem}{'_' if len(stem) < 5 else ''}001.IMG"


def _card_file(camera, path):
    entries = CardFiles.for_board(camera.board).tree()['entries']
    stack = list(entries)
    while stack:
        entry = stack.pop()
        if entry['kind'] == 'directory':
            stack.extend(entry['children'])
        elif entry['path'].lstrip('/') == path:
            return entry
    raise AssertionError(f'{path} is not on the SD card')


def _text(value):
    return bytes(value).split(b'\0', 1)[0].decode('utf-8')


def _page_labels(camera):
    """The labels of the rows the page on top lists, in order."""
    page = camera.focalized_ui_menu.snapshot(camera.board)
    assert page is not None
    labels = []
    for index in range(page.item_count):
        row = app_row(camera.board, camera.symbols, index)
        assert row is not None, (index, page.item_count)
        labels.append(_text(row.label.utf8))
    return labels


def _focused_label(camera):
    """The label of the row focus is on, as the menu publishes it, or None."""
    page = camera.focalized_ui_menu.snapshot(camera.board)
    if page is None or not 0 <= page.focused < page.item_count:
        return None
    return _text(page.focused_label.utf8)


def _row_shown(camera, label):
    """The screen draws a row with this label: read from what is drawn, so a
    wait can ask it."""
    return any(text == label for text, _ in drawn_text_boxes(camera.board, camera.symbols))


def _on_setup_row(camera, label):
    """FUJIMOD SET-UP is the page on top, with focus on the row `label`."""
    if _xp5(camera):
        seen = camera.focalized_ui_menu.observed(camera.board)
        if seen is None or seen.leaving:
            return False
        texts = observation.shown_texts(seen)
        return (texts['title'], texts['focused_label']) == (SETUP_TITLE, label)
    page = camera.focalized_ui_menu.snapshot(camera.board)
    return (page is not None and _text(page.title.utf8) == SETUP_TITLE
            and _focused_label(camera) == label)


def _focus_row(camera, label):
    """Move the page cursor to the row with this label."""
    def snapshot():
        return camera.focalized_ui_menu.snapshot(camera.board)

    # A transitioning page can draw text before its navigation state is readable.
    page = camera.wait_until(snapshot, f'page ready for {label}', seconds=5, track_frames=False)
    labels = _page_labels(camera)
    assert label in labels, (label, labels)
    target = labels.index(label)
    for _ in labels:
        current = page.focused
        if current == target:
            break
        camera.press('down' if current < target else 'up', capture=False)
        page = camera.wait_until(
            lambda: seen if (seen := snapshot()) is not None and seen.focused != current else None,
            f'focus moving to {label}', seconds=5, track_frames=False)
    focused = _text(page.focused_label.utf8)
    assert page.focused == target and focused == label, (page.focused, focused, label)


def _boot_labels(camera):
    """{name: label as the camera shows it} for BOOT_LABELS."""
    locale = shown_locale(camera)
    return {name: shown_text(locale, key, english) for name, (key, english) in BOOT_LABELS.items()}


def _boot_screen_ready(camera, labels):
    """Observe BOOT SETUP's visible choices without running a row query."""
    choices = {text for text, _ in drawn_text_boxes(camera.board, camera.symbols)}
    return {labels['MANUAL'], labels['AUTOMATIC'], labels['backup']} <= choices


def _boot_summary(camera, labels, value):
    """Read the rendered boot setting on FUJIMOD SET-UP."""
    page = camera.focalized_ui_menu.snapshot(camera.board)
    if page is None or _text(page.title.utf8) != labels['title']:
        return None
    texts = [text for text, _ in drawn_text_boxes(camera.board, camera.symbols)]
    if labels['boot_setup'] in texts and value in texts:
        return dict(page=_text(page.title.utf8), setting=labels['boot_setup'], value=value)


def _choose_boot_mode(camera, labels, label, y):
    if hasattr(camera, 'touch_screen'):
        camera.touch_screen('start', 360, y)
        camera.touch_screen('end', 360, y)
    else:
        _focus_row(camera, labels[label])
        camera.press('ok', capture=False)


def _flash(camera):
    """The SHA-256 of the internal flash, read from the emulator's NAND model."""
    return sha256(camera.board.native.nand_medium('nand').to_bytes()).hexdigest()


def _boot_question(camera, guide, labels, label, y, question, flash):
    """Choose `label` on BOOT SETUP and see its question, which writes nothing
    while it waits."""
    state = _setup_state(camera)
    backup = camera.word(state + _member(camera, 'backup'))
    _choose_boot_mode(camera, labels, label, y)
    with guide.step(f'BOOT SETUP asks {question}'):
        camera.wait_until(lambda: _row_shown(camera, question), question,
                          seconds=10, track_frames=False)
        assert camera.word(state + _member(camera, 'backup')) == backup
        assert _flash(camera) == flash


def _cancel_boot(camera, guide, labels, label, y, question, flash):
    """MANUAL or AUTOMATIC, then OK on the question's default CANCEL, leaves
    the boot mode and the internal flash as they were."""
    state = _setup_state(camera)
    before = camera.word(state + _member(camera, 'boot'))
    backup = camera.word(state + _member(camera, 'backup'))
    _boot_question(camera, guide, labels, label, y, question, flash)
    camera.press('ok', capture=False)
    with guide.step(f'CANCEL leaves {label} unchosen and the internal flash unchanged'):
        camera.wait_until(lambda: not _row_shown(camera, question), 'the question gone',
                          seconds=10, track_frames=False)
        assert camera.word(state + _member(camera, 'boot')) == before
        assert camera.word(state + _member(camera, 'backup')) == backup
        assert _flash(camera) == flash


def _focus_boot_ok(camera, guide, labels, label, y, question, flash):
    """Move from CANCEL to OK without confirming the change."""
    _boot_question(camera, guide, labels, label, y, question, flash)
    with guide.step('Choose OK'):
        camera.press('up', capture=False)


@needs_linked('FM_view_SwatchGrid')
@walkthrough('Choose every REC, SET-UP and PLAY COLOR and BACKGROUND COLOR',
             feature='fujimod_setup')
def colors(camera, guide):
    _open_page(camera, guide)
    for index, (label, word, default, swatches) in enumerate(SWATCH_ROWS):
        if index:
            camera.press('down')
        assert camera.word(word) == default
        current = default
        for swatch in swatches:
            _choose_swatch(camera, guide, label, word, current, swatch)
            current = swatch

    camera.press('down')
    assert _signed(camera.word(BACKGROUND)) == GRAY
    # The grid previews each choice as it moves and keeps the one MENU/OK
    # accepts: RIGHT along the hues, DOWN to the muted hues, LEFT back along
    # them to BLACK, and UP to GRAY.
    def choose(key, value, what):
        camera.press('ok')
        camera.press(key)
        camera.press('ok')
        camera.wait_until(lambda: _signed(camera.word(BACKGROUND)) == value,
                          'BACKGROUND COLOR saved', seconds=5)
        with guide.step(f'BACKGROUND COLOR {what} tints the page'):
            assert _signed(camera.word(BACKGROUND)) == value

    for hue in range(HUES):
        choose('right', hue, f'hue {hue + 1}')
    choose('down', 2 * HUES - 1, f'muted hue {HUES}')
    for hue in reversed(range(HUES - 1)):
        choose('left', HUES + hue, f'muted hue {hue + 1}')
    choose('left', BLACK, 'BLACK')
    choose('up', GRAY, 'GRAY')

    camera.press('back')
    with guide.step('The menu tabs show REC, SET-UP and PLAY COLOR'):
        assert [camera.word(word) for _, word, _, _ in SWATCH_ROWS] == [0, 5, 11]


SWATCHES = 12
# BACKGROUND COLOR's choices: GRAY, BLACK, the hues, then the muted hues.
HUE_CHOICES = 2 + 2 * HUES


def _choices(camera, count):
    """The open popup's choice cells as screen boxes, or None: the frontmost
    layer whose hit regions are its `count` choices, after the region of the
    window they are in when it takes the taps beside them."""
    for layer in reversed(drawn_hit_boxes(camera.board, camera.symbols)):
        boxes = [box for _, box in layer]
        if len(boxes) == count + 1 and all(
                boxes[0][0] <= box[0] and boxes[0][1] <= box[1] and
                box[2] <= boxes[0][2] and box[3] <= boxes[0][3] for box in boxes[1:]):
            boxes = boxes[1:]
        if len(boxes) == count:
            return boxes
    return None


def _center(box):
    return round((box[0] + box[2]) / 2), round((box[1] + box[3]) / 2)


def _tap(camera, point):
    from tools.walkthroughs.touch import touch_down, touch_up, touch_wait
    touch_down(camera, point)
    touch_wait(camera, 0.12)
    touch_up(camera, point)


def _popup_slides_in(camera, count):
    """Open the focused row's popup with MENU/OK; its choices enter from the
    right and come to rest on screen. The resting boxes."""
    from tools.walkthroughs.touch import touch_wait
    camera.press('ok', capture=False)
    camera.wait_until(lambda: _choices(camera, count) is not None, 'the popup', seconds=5)
    lefts = [_choices(camera, count)[0][0]]
    for _ in range(40):
        touch_wait(camera, 0.05)
        boxes = _choices(camera, count)
        lefts.append(boxes[0][0])
        if lefts[-1] == lefts[-2]:
            break
    assert lefts[-1] == lefts[-2] and boxes[-1][2] <= 720, lefts
    assert lefts[0] > lefts[-1], lefts
    return boxes


def _popup_gone(camera, count, what):
    camera.wait_until(lambda: _choices(camera, count) is None, what, seconds=5)


@needs_capability('touchscreen')
@needs_linked('FM_view_SwatchGrid')
@walkthrough('Choose COLOR swatches and BACKGROUND COLOR by touch, and dismiss '
             'their popups by a tap outside and a swipe', feature='fujimod_setup')
def colors_touch(camera, guide):
    _open_page(camera, guide)
    (label, word, default, _), setup, play = SWATCH_ROWS
    with guide.step('MENU/OK slides the REC COLOR swatches in'):
        boxes = _popup_slides_in(camera, SWATCHES)
    with guide.step('A tap on swatch 7 chooses it for REC COLOR'):
        _tap(camera, _center(boxes[6]))
        camera.wait_until(lambda: camera.word(word) == 6, f'{label} saved', seconds=5)
        _popup_gone(camera, SWATCHES, 'the swatches gone')
    with guide.step('A tap on swatch 1 restores REC COLOR'):
        boxes = _popup_slides_in(camera, SWATCHES)
        _tap(camera, _center(boxes[default]))
        camera.wait_until(lambda: camera.word(word) == default, f'{label} saved', seconds=5)
        _popup_gone(camera, SWATCHES, 'the swatches gone')

    camera.press('down')
    label, word, default, _ = setup
    boxes = _popup_slides_in(camera, SWATCHES)
    with guide.step('A tap beside the SET-UP COLOR swatches closes them unchanged'):
        # Beside the swatches: to their left when the screen has room there.
        left, right = round(boxes[0][0]) - 120, round(boxes[-1][2]) + 120
        _tap(camera, (left if left >= 0 else right, round(boxes[0][1])))
        _popup_gone(camera, SWATCHES, 'the swatches gone')
        assert camera.word(word) == default

    camera.press('down')
    label, word, default, _ = play
    boxes = _popup_slides_in(camera, SWATCHES)
    with guide.step('Swiping the PLAY COLOR swatches right closes them unchanged'):
        start = _center(boxes[5])
        _touch_scroll(camera, start, (715, start[1]), steps=8)
        _popup_gone(camera, SWATCHES, 'the swatches gone')
        assert camera.word(word) == default

    camera.press('down')
    assert _signed(camera.word(BACKGROUND)) == GRAY
    with guide.step('MENU/OK slides the BACKGROUND COLOR hues in'):
        boxes = _popup_slides_in(camera, HUE_CHOICES)
    for index, value, what in ((2 + 8, 8, 'hue 9'), (2 + HUES + 15, HUES + 15, 'muted hue 16'),
                               (1, BLACK, 'BLACK'), (0, GRAY, 'GRAY')):
        with guide.step(f'A tap on {what} sets BACKGROUND COLOR'):
            if index != 2 + 8:
                boxes = _popup_slides_in(camera, HUE_CHOICES)
            _tap(camera, _center(boxes[index]))
            camera.wait_until(lambda: _signed(camera.word(BACKGROUND)) == value,
                              'BACKGROUND COLOR saved', seconds=5)
            _popup_gone(camera, HUE_CHOICES, 'the grid gone')


@needs_linked('FM_view_SetupBackup')
@walkthrough('Back up internal data to the SD card', feature='fujimod_setup')
def backup(camera, guide):
    _open_setup(camera, guide)
    state = _setup_state(camera)
    backup = _member(camera, 'backup')
    if 'FM_NandBootloader_installed' in camera.symbols:
        # BOOT SETUP reads the stage-1 blocks through the same block buffer.
        boot = _member(camera, 'boot')
        camera.wait_until(lambda: camera.word(state + boot) != BOOT_UNKNOWN,
                          'BOOT SETUP ready', seconds=20, track_frames=False)
    first = _first_backup_name(camera, state)
    with guide.step('Choose BACK UP INTERNAL DATA'):
        _focus_row(camera, BACKUP_ROW)
    camera.press('ok', capture=False)
    listed = _member(camera, 'backups_listed')
    count = _member(camera, 'backup_count')
    with guide.step(f'BACK UP INTERNAL DATA names the next backup {first} and waits for BACK UP'):
        assert _state_text(camera, state, 'backup_next') == first
        camera.wait_until(lambda: camera.word(state + listed) & 0xff,
                          'SD card backups listed', seconds=20, track_frames=False)
        assert camera.word(state + count) & 0xffff == 0
        assert camera.word(state + backup) == BACKUP_NONE
        assert _state_text(camera, state, 'backup_next') == first
    # The backup's timer task can keep the UI task from going idle until it
    # ends, so BACK UP is consumed once the backup runs.
    camera.press_and_wait('ok', lambda: camera.word(state + backup) != BACKUP_NONE,
                          'BACK UP starts the backup')
    with guide.step('BACK UP INTERNAL DATA finishes'):
        camera.wait_until(lambda: camera.word(state + backup) == BACKUP_DONE,
                          'FM_Setup backup DONE', seconds=120, track_frames=False)
        assert camera.word(state + backup) == BACKUP_DONE
        assert _backup_name(camera, state) == first
    with guide.step(f'The SD card holds BACKUP/{first} at 128 MiB'):
        entry = _card_file(camera, f'BACKUP/{first}')
        assert entry['bytes'] == BACKUP_BYTES, entry
    with guide.step(f'BACK UP INTERNAL DATA lists {first}'):
        camera.wait_until(lambda: camera.word(state + count) & 0xffff == 1,
                          'the new backup listed', seconds=20, track_frames=False)
        backups = _member(camera, 'backups')
        raw = bytes(camera.board.read_memory(state + backups, 13, 0))
        assert raw.split(b'\0')[0].decode('ascii') == first


@needs_linked('FM_view_SetupBoot')
@walkthrough('Install the bootloader for automatic boot', feature='fujimod_setup')
def boot_setup(camera, guide):
    _open_setup(camera, guide)
    state = _setup_state(camera)
    backup = _member(camera, 'backup')
    boot = _member(camera, 'boot')
    camera.wait_until(lambda: camera.word(state + boot) != BOOT_UNKNOWN,
                      'BOOT SETUP ready', seconds=20, track_frames=False)
    labels = _boot_labels(camera)
    with guide.step('Choose CHANGE'):
        _focus_row(camera, labels['change'])
        manual = camera.wait_until(lambda: _boot_summary(camera, labels, labels['manual_value']),
                                   'BOOT SETUP shows MANUAL', seconds=10, track_frames=False)
        assert camera.word(state + boot) == BOOT_MANUAL
    with guide.step('Open BOOT SETUP'):
        camera.press('ok', capture=False)
    with guide.step('BOOT SETUP shows MANUAL selected'):
        camera.wait_until(lambda: _boot_screen_ready(camera, labels),
                          'BOOT SETUP screen', seconds=20, track_frames=False)
        stock = _flash(camera)
    # The page handles a tap on a choice as OK on it. The boot screen's
    # directional steps stay on MANUAL, so choose AUTOMATIC by touch.
    _cancel_boot(camera, guide, labels, 'AUTOMATIC', 198, AUTOMATIC_QUESTION, stock)
    assert camera.word(state + backup) == BACKUP_NONE
    # On the X-E2, the UI can stay busy throughout the backup. Its start
    # confirms that OK was consumed while the internal flash is still stock.
    _focus_boot_ok(camera, guide, labels, 'AUTOMATIC', 198, AUTOMATIC_QUESTION, stock)
    camera.press_and_wait('ok', lambda: camera.word(state + backup) == BACKUP_RUNNING,
                          'internal data backup', seconds=20)
    with guide.step('AUTOMATIC backs up internal data, then installs the bootloader'):
        with camera.pause_menu_probes(observe_heap=False):
            assert camera.word(state + backup) == BACKUP_RUNNING
            assert _flash(camera) == stock
            camera.wait_until(lambda: camera.word(state + backup) == BACKUP_DONE and
                              camera.word(state + boot) == BOOT_AUTOMATIC,
                              'bootloader backup and install', seconds=120,
                              track_frames=False)
        assert camera.word(state + boot) == BOOT_AUTOMATIC
        assert _installed(camera) == 1
        assert _flash(camera) != stock
        name = _backup_name(camera, state)
        assert _card_file(camera, f'BACKUP/{name}')['bytes'] == BACKUP_BYTES
    with guide.step('FUJIMOD SET-UP shows AUTOMATIC'):
        camera.press('back', capture=False)
        automatic = camera.wait_until(lambda: _boot_summary(camera, labels, labels['automatic_value']),
                                      'BOOT SETUP shows AUTOMATIC', seconds=10, track_frames=False)
    guide.report['boot_setup'] = dict(before=manual, after=automatic, flash_installed=True,
                                      canceled_without_write=True, backup=name)


@needs_linked('FM_view_SetupBoot')
@walkthrough('Return to manual boot', feature='fujimod_setup', start_from=boot_setup)
def boot_setup_manual(camera, guide):
    state = _setup_state(camera)
    boot = _member(camera, 'boot')
    labels = _boot_labels(camera)
    _focus_row(camera, labels['change'])
    camera.press('ok', capture=False)
    with guide.step('Choose MANUAL'):
        camera.wait_until(lambda: _boot_screen_ready(camera, labels),
                          'BOOT SETUP screen', seconds=20, track_frames=False)
        installed = _flash(camera)
    _cancel_boot(camera, guide, labels, 'MANUAL', 90, MANUAL_QUESTION, installed)
    assert _installed(camera) == 1
    _focus_boot_ok(camera, guide, labels, 'MANUAL', 90, MANUAL_QUESTION, installed)
    camera.press('ok', capture=False)
    with guide.step('BOOT SETUP shows MANUAL after removing the bootloader'):
        camera.wait_until(lambda: camera.word(state + boot) == BOOT_MANUAL,
                          'boot setup MANUAL', seconds=20, track_frames=False)
        assert camera.word(state + boot) == BOOT_MANUAL
        assert _installed(camera) == 0
        assert _flash(camera) != installed


def _member(camera, member):
    """A member offset compiled into the release image, without DWARF."""
    return camera.inventory.constant(f'fm_setup_state_{member}_offset')


def _network_count(camera, state):
    return camera.board.read_memory(state + _member(camera, 'network_count'), 1, 0)[0]


def _scan_has_network(camera, state):
    if camera.word(state + _member(camera, 'wifi')) == WIFI_FAILED:
        error = state + _member(camera, 'wifi_error')
        code = error + camera.inventory.constant('fm_setup_error_code_offset')
        text = error + camera.inventory.constant('fm_setup_error_text_offset')
        number = int.from_bytes(camera.board.read_memory(code, 4, 0), 'little', signed=True)
        message = _text(camera.board.read_memory(text, camera.inventory.constant('fm_setup_error_text_bytes'), 0))
        raise RuntimeError(f'Native Wi-Fi scan failed ({number}). {message}')
    return _network_count(camera, state) > 0


def _title_shows(camera, title):
    titles = shown_texts(camera, title=True)
    assert title.upper() in [text.upper() for text in titles], (title, titles)
    return True


def _wait_keyboard(camera, field, value, description, *, seconds=10):
    camera.wait_until(lambda: (state := observed_keyboard(camera)) is not None and state[field] == value,
                      description, seconds=seconds, track_frames=False)


def _network_index(camera, state):
    count = _network_count(camera, state)
    ssid_bytes = camera.inventory.constant('fm_setup_ssid_bytes')
    for index in range(count):
        address = (state + _member(camera, 'networks') + index *
                   camera.inventory.constant(NETWORK_BYTES_KEY))
        if _text(camera.board.read_memory(address, ssid_bytes, 0)) == ota_server.SSID:
            return index
    raise AssertionError((ota_server.SSID, count))


def _release_version(camera, state):
    text = camera.inventory.constant('fm_setup_text_bytes')
    return _text(camera.board.read_memory(state + _member(camera, 'release'), text, 0))


def _slot_versions(camera, state):
    """Versions refreshed from the SD card's committed manifests by the native job."""
    start = _member(camera, 'slot')
    size = camera.inventory.constant('fm_setup_version_bytes')
    text = camera.inventory.constant('fm_setup_text_bytes')
    assert size >= text, (size, text)
    return tuple(_text(camera.board.read_memory(state + start + index * size, text, 0))
                 for index in range(2))


@needs_built('ota-update')
@board_profile('x70-110-rec', ['x70-110-browser-camera'])
@ota_release()
@needs_capability('touchscreen')
@walkthrough('Join the OTA network and download the next FujiMod release',
             role='hero', feature='fujimod_setup', hero=PAGE)
def wifi_updates(camera, guide):
    _open_setup(camera, guide)
    state = _setup_state(camera)
    # The version the camera's release server offers: a run may pass midnight.
    [release] = [fixture['release_version'] for fixture in camera.fixtures if 'release_version' in fixture]
    with guide.step('Open CHECK FOR UPDATES'):
        camera.wait_until(lambda: _row_shown(camera, UPDATES_ROW),
                          'CHECK FOR UPDATES row', seconds=10, track_frames=False)
        _focus_row(camera, UPDATES_ROW)
        camera.press('ok', capture=False)
    with guide.step('CHECK FOR UPDATES shows CONNECT WI-FI'):
        camera.wait_until(lambda: _row_shown(camera, WIFI_ROW),
                          'CONNECT WI-FI row', seconds=10, track_frames=False)
        _focus_row(camera, WIFI_ROW)
        camera.press('ok', capture=False)
    with guide.step('CONNECT WI-FI lists the OTA network'):
        camera.wait_until(lambda: _scan_has_network(camera, state),
                          'the scanned OTA network', seconds=30, track_frames=False)
        camera.wait_until(lambda: _row_shown(camera, ota_server.SSID),
                          'the scanned network rows', seconds=10, track_frames=False)
    with guide.step('SEARCH AGAIN searches again'):
        camera.wait_until(lambda: _row_shown(camera, SEARCH_AGAIN_ROW),
                          'SEARCH AGAIN', seconds=30, track_frames=False)
        _focus_row(camera, SEARCH_AGAIN_ROW)
        camera.press('ok', capture=False)
        camera.wait_until(lambda: _row_shown(camera, SEARCH_AGAIN_ROW) and
                          _scan_has_network(camera, state),
                          'the search again', seconds=30, track_frames=False)
    # The network's row is labelled with its name.
    _network_index(camera, state)
    with guide.step('The title\'s back button closes the password keyboard'):
        _focus_row(camera, ota_server.SSID)
        camera.press('ok', capture=False)
        _wait_keyboard(camera, 'opened', True, 'the passphrase keyboard')
        tap_back(camera)
        _wait_keyboard(camera, 'opened', False, 'the keyboard closed')
    with guide.step('A wrong passphrase waits under JOINING'):
        _focus_row(camera, ota_server.SSID)
        camera.press('ok', capture=False)
        _wait_keyboard(camera, 'opened', True, 'the passphrase keyboard')
        assert keyboard(camera)['text'] == ''
        assert _title_shows(camera, f'JOIN "{ota_server.SSID}"')
        type_text(camera, 'fujimod-tes', touch=True)
        accept(camera, touch=True)
        assert keyboard(camera)['waiting']
        assert _title_shows(camera, f'JOINING "{ota_server.SSID}"')
    with guide.step('Incorrect password is an alert over the keyboard'):
        # The access point deauthenticates during the handshake, and the
        # join ends then, as a phone's does, not at its 60 s deadline.
        _wait_keyboard(camera, 'alerting', True, 'the refused passphrase', seconds=5)
        camera.wait_until(lambda: (modal := camera.focalized_ui_menu.modal(camera.board))
                          is not None and modal.dialog,
                          'the alert', seconds=10, track_frames=False)
        alert = f'Incorrect password for "{ota_server.SSID}".'
        assert alert in shown_texts(camera), shown_texts(camera)
    with guide.step('OK returns to the passphrase as typed'):
        camera.press('ok', capture=False)
        _wait_keyboard(camera, 'alerting', False, 'the alert acknowledged')
        state_now = keyboard(camera)
        assert state_now['opened'] and not state_now['waiting']
        assert state_now['text'] == 'fujimod-tes', state_now
    with scenario(guide, 'wifi-joins-and-update-downloads'):
        with guide.step('Type the WPA2 passphrase'):
            type_text(camera, 't', touch=True)
            assert keyboard(camera)['text'] == 'fujimod-test'
            accept(camera, touch=True)
        with guide.step('CONNECT WI-FI joins the OTA network'):
            camera.wait_until(lambda: camera.word(state + _member(camera, 'wifi')) == WIFI_CONNECTED,
                              'the OTA network joined', seconds=30, track_frames=False)
            assert _text(camera.board.read_memory(
                state + _member(camera, 'ssid'),
                camera.inventory.constant('fm_setup_ssid_bytes'), 0)) == ota_server.SSID
            _wait_keyboard(camera, 'opened', False, 'the keyboard closed on joining', seconds=5)
            camera.wait_until(lambda: _row_shown(camera, SEARCH_AGAIN_ROW),
                              'CONNECT WI-FI under the keyboard', seconds=5, track_frames=False)
        with guide.step('CHECK FOR UPDATES finds the next release'):
            camera.press('back', capture=False)
            camera.wait_until(lambda: camera.word(state + _member(camera, 'update')) == UPDATE_AVAILABLE,
                              'the next FujiMod release', seconds=90, track_frames=False)
            camera.wait_until(lambda: _row_shown(camera, DOWNLOAD_ROW),
                              'DOWNLOAD', seconds=10, track_frames=False)
            assert _release_version(camera, state) == release
            assert any(text == release
                       for text, _ in drawn_text_boxes(camera.board, camera.symbols))
        slots_before = _slot_versions(camera, state)
        assert release not in slots_before, slots_before
        active = state + _member(camera, 'active')
        active_before = bytes(camera.board.read_memory(active, 1, 0))
        with scenario(guide, 'update-staged-for-restart'):
            with guide.step(f'Download {release}'):
                _focus_row(camera, DOWNLOAD_ROW)
                camera.press('ok', capture=False)
                camera.wait_until(lambda: camera.word(state + _member(camera, 'update')) == UPDATE_DOWNLOADED,
                                  'the release download', seconds=45, track_frames=False)
            with guide.step('RESTART TO UPDATE is shown'):
                camera.wait_until(lambda: _row_shown(camera, RESTART_ROW),
                                  'RESTART TO UPDATE', seconds=10, track_frames=False)
                assert 'RESTART TO UPDATE' in _page_labels(camera)
                assert camera.word(state + _member(camera, 'update')) == UPDATE_DOWNLOADED
                assert _release_version(camera, state) == release
                slots_after = _slot_versions(camera, state)
                assert slots_after.count(release) == 1, slots_after
                assert set(slots_before) - {''} <= set(slots_after), (slots_before, slots_after)
                assert bytes(camera.board.read_memory(active, 1, 0)) == active_before


def _mod_name_at(camera, address):
    return bytes(camera.board.read_memory(address, 64, 0)).split(b'\0', 1)[0].decode()


def _image_mods(camera):
    count = int.from_bytes(
        camera.board.read_memory(camera.symbols['fujimod_mod_count'], 2, 0), 'little')
    # struct FM_SetupMod: a pointer to the name, then whether the build links it.
    pointer = 8 if lp64(camera.symbols) else 4
    raw = bytes(camera.board.read_memory(camera.symbols['fujimod_mods'], count * 2 * pointer, 0))
    labels = []
    for index in range(count):
        address = int.from_bytes(raw[index * 2 * pointer:][:pointer], 'little')
        labels.append(_mod_name_at(camera, address))
    return labels


def _shown_mod_boxes(camera):
    state = _setup_scroll_view(camera)
    return state['boxes'] if state is not None else {}


def _build_facts(camera):
    """What FUJIMOD SET-UP says of the build, from the build's own words
    (lib/fujimod-setup/build.c)."""
    def word(name):
        return _mod_name_at(camera, camera.symbols[name])

    def count(name):
        return int.from_bytes(camera.board.read_memory(camera.symbols[name], 2, 0), 'little')
    return dict(version=word('fujimod_version'),
                FIRMWARE=f"{word('fujimod_body')} {word('fujimod_firmware_version')}",
                MODS=f"{count('fujimod_mods_available')}/{count('fujimod_mod_count')}",
                BUILT=word('fujimod_build_date'),
                COMMIT=word('fujimod_full_version').rpartition('-')[2])


def _facts_shown(camera, facts):
    """Every fact's name and value is drawn."""
    texts = {text for text, _ in drawn_text_boxes(camera.board, camera.symbols)}
    return {*facts.values(), *(name for name in facts if name != 'version')} <= texts


def _focus_mods_row(camera):
    if _xp5(camera):
        menu_xp5._to_label(camera, camera.focalized_ui_menu.observed(camera.board), MODS_ROW)
        return
    camera.select_menu_item(ref(menu='fujimod_setup__build__mods_item'))
    assert _on_setup_row(camera, MODS_ROW), _focused_label(camera)


def _setup_scroll_view(camera):
    """The MODS content's actual public compositor geometry, without DWARF."""
    return drawn_scroll_view(camera.board, camera.symbols, _image_mods(camera))


def _scroll_state(camera):
    state = _setup_scroll_view(camera)
    assert state is not None, 'the drawn MODS scroll content'
    return state


def _settle(camera):
    """Require unchanged drawn text/scroll geometry over 150 ms of execution."""
    previous, since = None, camera.board.virtual_ticks
    rest = 0.15 * getattr(camera, 'ticks_per_second', 12_000_000)
    def settled():
        nonlocal previous, since
        state = _scroll_state(camera)
        now = camera.board.virtual_ticks
        if not state['boxes'] or state != previous:
            previous, since = state, now
            return False
        return now - since >= rest
    camera.wait_until(settled, 'the MODS list geometry at rest', seconds=5, track_frames=False)


def _retain_mods_diagnostic(camera, guide, expected, error):
    """Keep passive timeout evidence in the ordinary failed guide report."""
    from tools.focalized_ui.drawn_text import scroll_view_diagnostic
    diagnostic = dict(error=str(error), virtual_ticks=camera.board.virtual_ticks)
    guide.report['mods_observer_diagnostic'] = diagnostic
    try:
        diagnostic.update(scroll_view_diagnostic(camera.board, camera.symbols, expected))
        diagnostic['native_menu'] = camera.menu()
        diagnostic['observed_scroll_view'] = _setup_scroll_view(camera)
    except Exception as diagnostic_error:
        diagnostic['diagnostic_error'] = repr(diagnostic_error)


@walkthrough('List the build’s mods', feature='fujimod_setup')
def mods(camera, guide):
    expected = set(_image_mods(camera))
    assert expected
    _open_setup(camera, guide)
    facts = _build_facts(camera)
    with guide.step(f"FUJIMOD SET-UP shows FujiMod {facts['version']} for {facts['FIRMWARE']}"):
        camera.wait_until(lambda: _facts_shown(camera, facts), f'the build {facts}',
                          seconds=5, track_frames=False)
    with guide.step('Press RIGHT to open MODS'):
        _focus_mods_row(camera)
        camera.press('right', capture=False)
        try:
            camera.wait_until(lambda: bool(set(_shown_mod_boxes(camera)) & expected),
                              'the MODS list', seconds=10, track_frames=False)
            _settle(camera)
        except TimeoutError as error:
            _retain_mods_diagnostic(camera, guide, expected, error)
            raise
    before = _scroll_state(camera)
    seen = set(before['boxes']) & expected
    overflows = before['content'] > before['viewport'] + 0.5
    count = len(expected)
    with guide.step(f'MODS overflows: DOWN scrolls through all {count} names' if overflows
                    else f'MODS fits one screen: all {count} names visible'):
        if not overflows:
            shown = _shown_mod_boxes(camera)
            assert expected <= set(shown), (sorted(expected - set(shown)), expected)
            boxes = {name: shown[name] for name in expected}
            camera.press('down', capture=False)
            _settle(camera)
            after = _scroll_state(camera)
            assert after['offset'] == before['offset'], (before, after)
            assert {name: _shown_mod_boxes(camera).get(name)
                    for name in expected} == boxes
        else:
            first = _scroll_state(camera)['offset']
            camera.press('down', capture=False)
            _settle(camera)
            after = _scroll_state(camera)
            assert after['offset'] > first and after['boxes'] != before['boxes'], \
                'DOWN scrolls an overflowing MODS list'
            row = after['offset'] - first
            assert row < after['viewport'] / 2, ('DOWN scrolls one row', first, after)
            # A screenful of presses less one row keeps every name whole on
            # some screen, with one settle per screen.
            presses = max(1, int(after['viewport'] // row) - 1)
            for _ in range(count + 4):
                seen |= set(_shown_mod_boxes(camera)) & expected
                if seen == expected:
                    break
                offset = _scroll_state(camera)['offset']
                for _ in range(presses):
                    camera.press('down', capture=False)
                _settle(camera)
                seen |= set(_shown_mod_boxes(camera)) & expected
                if _scroll_state(camera)['offset'] == offset:
                    break
            else:
                seen |= set(_shown_mod_boxes(camera)) & expected
            assert seen == expected, (sorted(expected - seen), expected)
    with guide.step('BACK returns to FUJIMOD SET-UP with MODS focused'):
        camera.press('back', capture=False)
        camera.wait_until(
            lambda: _on_setup_row(camera, MODS_ROW),
            'FUJIMOD SET-UP with MODS focused', seconds=10, track_frames=False)
    if _xp5(camera):
        menu_xp5._close(camera, guide)


@needs_linked(XP5_APP, 'boot_setup_confirmations')
@walkthrough('Choose AUTOMATIC and MANUAL for BOOT SETUP on FUJIMOD SET-UP', feature='fujimod_setup')
def boot_setup_rows(camera, guide):
    """The rows of the boot-setup mod on this page. Choosing a mode only selects it: CONFIRM BOOT SETUP, which
    backs up and then refuses the install, is boot-setup's own guide (boot-setup/walkthroughs/xe5_menu.py)."""
    def rows(seen):
        texts = [text for text, _ in drawn_text_boxes(camera.board, camera.symbols)]
        assert BOOT_CONFIRM_ROW in texts, texts
        return seen.row_status[seen.focused_index + 1] & observation.ROW_STATUS

    seen = _open_setup_xp5(camera, guide)
    seen = menu_xp5._to_label(camera, seen, BOOT_ROW)
    asked = camera.word(camera.symbols['boot_setup_confirmations'])
    assert observation.shown_texts(seen)['focused_value'] == 'MANUAL'
    assert rows(seen) == observation.STATUS_DISABLED
    for value, key, confirm in (('AUTOMATIC', 'down', observation.STATUS_ENABLED),
                                ('MANUAL', 'up', observation.STATUS_DISABLED)):
        with guide.step(f'Choose {value}'):
            assert observation.shown_texts(menu_xp5._step_option(camera, key))['popup_focused_label'] == value
            seen = menu_xp5._press(
                camera, 'ok', f'{value} on the row', lambda seen: not seen.picker
                and observation.shown_texts(seen)['focused_value'] == value
                and seen.row_status[seen.focused_index + 1] & observation.ROW_STATUS == confirm)
            camera.settle(camera.ticks_per_second)
            assert rows(seen) == confirm
    assert camera.word(camera.symbols['boot_setup_confirmations']) == asked
    menu_xp5._close(camera, guide)


def _touch_scroll(camera, start, end, *, steps=6, interval=1 / 60):
    """One finger from ``start`` to ``end`` in even reports, lifted moving."""
    from tools.walkthroughs.touch import touch_drag, touch_up
    points = [(round(start[0] + (end[0] - start[0]) * i / steps),
               round(start[1] + (end[1] - start[1]) * i / steps))
              for i in range(1, steps + 1)]
    touch_drag(camera, start, points, interval=interval)
    touch_up(camera, points[-1])


@needs_capability('touchscreen')
@needs_built('lib-focal/ui/gestures')
@walkthrough('Scroll the build’s mods by touch', feature='fujimod_setup')
def mods_touch(camera, guide):
    expected = set(_image_mods(camera))
    assert expected
    _open_setup(camera, guide)
    with guide.step('Open MODS'):
        _focus_mods_row(camera)
        camera.press('ok', capture=False)
        camera.wait_until(lambda: bool(set(_shown_mod_boxes(camera)) & expected),
                          'the MODS list', seconds=10, track_frames=False)
    state = _scroll_state(camera)
    limit = max(state['content'] - state['viewport'], 0.0)

    def rests(at, what):
        _settle(camera)
        offset = _scroll_state(camera)['offset']
        assert abs(offset - at) <= 0.5, (what, offset, at)
        assert set(_shown_mod_boxes(camera)) & expected, what

    with guide.step('Flinging up reaches the last mod'):
        for _ in range(12):
            _touch_scroll(camera, (360, 400), (360, 120))
        rests(limit, 'the end of MODS after flinging up')
    with guide.step('Dragging past the end springs back to the last mod'):
        _touch_scroll(camera, (360, 400), (360, 100), steps=12)
        rests(limit, 'the end of MODS after an overscroll')
    with guide.step('Flinging down reaches the first mod'):
        for _ in range(12):
            _touch_scroll(camera, (360, 140), (360, 420))
        rests(0.0, 'the start of MODS after flinging down')
    with guide.step('Dragging past the start springs back to the first mod'):
        _touch_scroll(camera, (360, 140), (360, 440), steps=12)
        rests(0.0, 'the start of MODS after an overscroll')
    with guide.step('Short drags in both directions keep the list in bounds'):
        for index in range(24):
            _touch_scroll(camera, (360, 260), (360, 140 if index % 3 else 400), steps=3)
        _settle(camera)
        offset = _scroll_state(camera)['offset']
        assert -0.5 <= offset <= limit + 0.5, (offset, limit)
    with guide.step('LEFT returns to FUJIMOD SET-UP with MODS focused'):
        camera.press('left', capture=False)
        camera.wait_until(
            lambda: _on_setup_row(camera, MODS_ROW),
            'FUJIMOD SET-UP with MODS focused', seconds=10, track_frames=False)


def _focused_row_shown(camera):
    """The focused row's label is drawn whole inside the page's scroll view,
    under the page's own title."""
    label = _focused_label(camera)
    view = drawn_scroll_view(camera.board, camera.symbols, {label})
    return (view is not None and label in view['boxes']
            and _row_shown(camera, SETUP_TITLE))


def _scrolled_to_end(camera, label, bottom):
    view = drawn_scroll_view(camera.board, camera.symbols, {label})
    end = view['content'] - view['viewport'] if bottom else 0
    return abs(view['offset'] - end) < 0.5


@needs_linked('FM_view_SwatchGrid')
@walkthrough('Keep the focused row on screen while moving through FUJIMOD SET-UP',
             feature='fujimod_setup')
def focus_stays_shown(camera, guide):
    _open_setup(camera, guide)
    labels, first = _page_labels(camera), _focused_label(camera)
    for key, end in (('down', labels[-1]), ('up', first)):
        for _ in labels:
            if _focused_label(camera) == end:
                break
            before = _focused_label(camera)
            camera.press(key, capture=False)
            camera.wait_until(
                lambda: _focused_label(camera) != before and _focused_row_shown(camera),
                f'{key.upper()} from {before} showing the row it focuses', seconds=5)
        # The ends of the page come with its first and last rows.
        camera.wait_until(lambda: _scrolled_to_end(camera, end, key == 'down'),
                          f'FUJIMOD SET-UP scrolled to its {"end" if key == "down" else "top"}',
                          seconds=3)
        with guide.step(f'{end} is shown, focused, under FUJIMOD SET-UP'):
            assert _focused_label(camera) == end and _focused_row_shown(camera)
