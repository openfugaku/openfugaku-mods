"""TONE CURVE, TONE STEPS and D RANGE PRIORITY on one X-T20 2.11 card (graph board).

The module-scoped `camera` (tone_board.py) boots the three mods' card once; the tests run in
order and share the stills they take:

- With everything unused, the still is the stock card's still apart from the capture time.
- TONE CURVE's row takes the hidden HIGHLIGHT TONE slot on the I.Q. page, shows "H0 S0" and then
  "H+1 S0", and a value changed in its popup reaches the stock setting (input_settings +0x4d0,
  the byte setp_apply_row stores) and the still.
- TONE STEPS' H +0.5 keeps the stock key toward zero (4) and blends the merge's two neighbour
  curves; the still's highlight mean luma lies between the two whole steps' stills.
- D RANGE PRIORITY STRONG sets stock DR 400 and the soft tone (0) through the stock apply, and
  OFF restores the user's values.
- The card's FUJIMOD/SETTINGS.JSN holds the half step; a fresh boot of the same card restores it.
"""
import json
import re
import struct
from io import BytesIO

import pytest
from PIL import Image

from decomp.mods.tone_curve.xpp.tests import tone_board as board

pytestmark = pytest.mark.skipif(board.available() is not None, reason='needs xt20-211 and Arm GNU 13.2.Rel1')

# What the run observed, written to the card's directory for the report.
EVIDENCE = {}


# ---- helpers -----------------------------------------------------------------------------------
def mask_time(data):
    """The JPEG with every EXIF-style date and time replaced, so two cards' stills compare."""
    data = re.sub(rb'\d{4}:\d{2}:\d{2} \d{2}:\d{2}:\d{2}', b'@' * 19, data)
    return re.sub(rb'\d{4}:\d{2}:\d{2}', b'@' * 10, data)


def luma(data):
    with Image.open(BytesIO(data)) as image:
        return list(image.convert('L').getdata())


def still(camera, tag):
    camera.stills = getattr(camera, 'stills', {})
    camera.stills[tag] = board.shoot(camera)
    return camera.stills[tag]


def press_key(camera, key, hold=9_000_000, after=150_000_000):
    """A press whose effect is not a menu-state change (a popup's cursor or value)."""
    camera.press(key, hold=hold, after=after)


def read(camera, symbol, size):
    return bytes(camera.board.read_physical(camera.symbols[symbol], size))


def test_the_three_mods_start_unused(camera):
    assert board.ivalue(camera, 'tone_curve') == 0                 # .open
    assert read(camera, 'tone_steps', 8) == b'\0' * 8              # .word[0..1]: no half step
    assert board.ivalue(camera, 'd_range_priority') == 0           # .mode
    assert board.word(camera, 'xpp_menu_status') == 0
    assert board.byte(camera, board.DR_KEY) <= 3                    # a stock DR key (the card boots DR100)
    assert board.byte(camera, board.HIGHLIGHT_KEY) == 4 and board.byte(camera, board.SHADOW_KEY) == 4
    still(camera, 'stock')


def difference(ours, theirs):
    """The masked JPEGs' differing byte ranges, for a readable assertion message."""
    ranges, start = [], None
    for index in range(max(len(ours), len(theirs))):
        same = index < len(ours) and index < len(theirs) and ours[index] == theirs[index]
        if not same and start is None:
            start = index
        elif same and start is not None:
            ranges.append((start, index))
            start = None
    if start is not None:
        ranges.append((start, min(len(ours), len(theirs))))
    return ranges


def same_still(camera, ours, theirs, tag):
    """The two stills are the same picture: identical decoded pixels, and every differing byte
    before the entropy-coded scan (the header's capture time and the body's capture counters)."""
    (camera.root / 'stills').mkdir(exist_ok=True)
    (camera.root / 'stills' / f'{tag}-mod.jpg').write_bytes(ours)
    (camera.root / 'stills' / f'{tag}-reference.jpg').write_bytes(theirs)
    assert luma(ours) == luma(theirs), f'{tag}: the decoded pictures differ'
    scan = ours.index(b'\xff\xda')
    assert scan == theirs.index(b'\xff\xda') and len(ours) == len(theirs), tag
    ranges = difference(ours, theirs)
    outside = [pair for pair in ranges if pair[1] > scan]
    masked = difference(mask_time(ours), mask_time(theirs))
    assert not outside, (f'{tag}: the image data differs in {outside[:8]}; header ranges {ranges[:8]}, '
                         f'after masking the capture time {masked[:8]}')


def test_the_stock_card_dr_reference(stock):
    """What stock itself does with DR400 and HIGHLIGHT +1 through the stock rows."""
    board.open_image_list(stock)
    try:
        board.go_to(stock, board.IMAGE_LIST, board.DR_ROW - 1)      # stock: DYNAMIC RANGE is row 5
        board.step(stock, 'RIGHT')
        for _ in range(2):                                         # DR100 -> DR200 -> DR400
            press_key(stock, 'DOWN')
        stock.run(300_000_000)
        stock.dr_stock = (board.byte(stock, board.DR_KEY), board.byte(stock, board.HIGHLIGHT_KEY),
                          board.byte(stock, board.SHADOW_KEY))
        EVIDENCE['stock_dr400'] = stock.dr_stock
        for _ in range(3):                                         # back to DR100
            press_key(stock, 'UP')
        stock.run(300_000_000)
        board.step(stock, 'EXE_M')
        board.go_to(stock, board.IMAGE_LIST, 7)                    # HIGHLIGHT TONE, the stock row
        board.step(stock, 'RIGHT')
        press_key(stock, 'UP')                                     # 0 -> +1
        stock.run(300_000_000)
        board.step(stock, 'EXE_M')
    finally:
        board.leave_menu(stock)
    assert board.byte(stock, board.HIGHLIGHT_KEY) == board.key_for(1), board.byte(stock, board.HIGHLIGHT_KEY)
    still(stock, 'stock+1')


def test_the_still_of_an_unused_card_is_the_stock_card_still(camera, stock):
    same_still(camera, camera.stills['stock'], stock.stills['stock'], 'unused')


def test_the_menu_layout_and_the_row_summary(camera):
    board.open_image_list(camera)
    try:
        assert camera.word(board.NODE) == board.IMAGE_LIST
        keys = board.image_rows(camera)
        assert camera.word(board.NODE + 0x10) == len(keys) == 18, keys
        assert 0x1d not in keys and 0x1e not in keys, keys        # HIGHLIGHT/SHADOW TONE are hidden
        assert keys[5] == 0x19 and keys[6] > 0x1000, keys          # d-range-priority after DYNAMIC RANGE
        assert keys[7] == 0x1f and keys[8] > 0x1000 and keys[9] == 0x03, keys   # tone-curve where 0x1d was
        assert keys[6] != keys[8], keys
        EVIDENCE['image_rows'] = keys
        # The row's value: the summary of both stock values.
        text = read(camera, 'tone_curve_text', 32).split(b'\0')[0]
        assert text == b'H0 S0', text
    finally:
        board.leave_menu(camera)


def test_tone_curve_reaches_the_stock_setting(camera, stock):
    board.open_image_list(camera)
    try:
        board.go_to(camera, board.IMAGE_LIST, board.TONE_ROW)
        board.step(camera, 'RIGHT')                                # opens the item's option popup
        assert board.ivalue(camera, 'tone_curve')                  # .open
        press_key(camera, 'RIGHT')                                 # HIGHLIGHT +0.5
        press_key(camera, 'RIGHT')                                 # HIGHLIGHT +1.0
        camera.run(400_000_000)                                    # the `ui` task's batch
        assert board.byte(camera, board.HIGHLIGHT_KEY) == board.key_for(1)
        assert board.byte(camera, board.SHADOW_KEY) == 4
        board.step(camera, 'EXE_M')                                # keeps the value, closes the popup
        camera.run(400_000_000)
    finally:
        board.leave_menu(camera)
    text = read(camera, 'tone_curve_text', 32).split(b'\0')[0]
    assert text == b'H+1 S0', text
    EVIDENCE['summary'] = text.decode()
    EVIDENCE['highlight_key_after_tone_curve'] = board.byte(camera, board.HIGHLIGHT_KEY)
    still(camera, 'curve+1')
    same_still(camera, camera.stills['curve+1'], stock.stills['stock+1'], 'tone-curve')


def test_tone_steps_keeps_the_whole_value_and_blends(camera):
    assert board.byte(camera, board.HIGHLIGHT_KEY) == board.key_for(1)      # from the previous test
    board.open_image_list(camera)
    try:
        board.go_to(camera, board.IMAGE_LIST, board.TONE_ROW)
        board.step(camera, 'RIGHT')
        press_key(camera, 'LEFT')                                  # +1.0 -> +0.5
        camera.run(400_000_000)
        assert board.byte(camera, board.HIGHLIGHT_KEY) == 4         # the stock value toward zero
        assert read(camera, 'tone_steps', 4) == b'\x01\x05\x00\x00'  # word[0]: under key 4, half step +1
        EVIDENCE['tone_steps_word'] = read(camera, 'tone_steps', 4).hex()
        board.step(camera, 'EXE_M')
        camera.run(400_000_000)
    finally:
        board.leave_menu(camera)
    blends = _tone_steps_field(camera, 'blends')
    still(camera, 'steps+0.5')
    assert _tone_steps_field(camera, 'blends') > blends, 'the merge hook blended the curve'
    baseline, half, whole = (luma(camera.stills[tag]) for tag in ('stock', 'steps+0.5', 'curve+1'))
    bright = sorted(range(len(baseline)), key=lambda index: baseline[index])[-len(baseline) // 4:]
    measure = lambda pixels: sum(pixels[index] for index in bright) / len(bright)
    low, middle, high = measure(baseline), measure(half), measure(whole)
    EVIDENCE['highlight_mean_luma'] = dict(step0=round(low, 3), step_half=round(middle, 3), step1=round(high, 3))
    assert low < middle < high, (low, middle, high)


def _tone_steps_field(camera, name):
    """A struct tone_steps_xpp counter (word[2] first, then blends, stale, selects, ...)."""
    fields = ('blends', 'stale', 'selects', 'clears', 'restores', 'dropped', 'saves', 'polls', 'refused',
              'last_family', 'last_shadow', 'last_highlight', 'last_cls')
    return struct.unpack('<i', read(camera, 'tone_steps', 8 + 4 * (fields.index(name) + 1))[-4:])[0]


def test_d_range_priority_sets_and_restores(camera, stock):
    saved = (board.byte(camera, board.DR_KEY), board.byte(camera, board.HIGHLIGHT_KEY),
             board.byte(camera, board.SHADOW_KEY))
    board.open_image_list(camera)
    try:
        board.go_to(camera, board.IMAGE_LIST, board.DR_ROW)
        board.step(camera, 'RIGHT')
        for _ in range(3):                                         # OFF -> AUTO -> WEAK -> STRONG
            press_key(camera, 'DOWN')
        camera.run(400_000_000)
        assert board.ivalue(camera, 'd_range_priority') == 3        # STRONG
        # What stock accepts for DR400 on this body: the mod's apply is the stock one, so the
        # stock card's own DR400 result is the reference (a camera at base ISO may keep DR100).
        assert (board.byte(camera, board.DR_KEY), board.byte(camera, board.HIGHLIGHT_KEY),
                board.byte(camera, board.SHADOW_KEY)) == stock.dr_stock, (stock.dr_stock,
                board.byte(camera, board.DR_KEY))
        EVIDENCE['strong'] = (3, board.byte(camera, board.DR_KEY), board.byte(camera, board.HIGHLIGHT_KEY),
                              board.byte(camera, board.SHADOW_KEY))
        EVIDENCE['saved_before'] = saved
        for _ in range(4):                                         # back to OFF
            if board.ivalue(camera, 'd_range_priority') == 0:
                break
            press_key(camera, 'UP')
        camera.run(400_000_000)
        assert board.ivalue(camera, 'd_range_priority') == 0
        assert (board.byte(camera, board.DR_KEY), board.byte(camera, board.HIGHLIGHT_KEY),
                board.byte(camera, board.SHADOW_KEY)) == saved
        board.step(camera, 'EXE_M')
    finally:
        board.leave_menu(camera)


def test_the_card_keeps_the_half_step_and_a_fresh_boot_restores_it(camera, tmp_path_factory):
    for _ in range(30):                                            # lib/settings' 300 ms timer and the write
        if any('SETTINGS.JSN' in path.upper() for path in camera.files()):
            break
        camera.run(100_000_000)
    paths = camera.files()
    settings = [path for path in paths if 'SETTINGS.JSN' in path.upper()]
    assert settings, paths
    document = bytes(camera.board.native.card_read('sd', settings[0].lstrip('/')))
    assert b'tone-steps' in document and b'highlight_tenths' in document, document
    assert b'd_range_priority' in document, document
    EVIDENCE['settings_document'] = document.decode('ascii', 'replace')
    EVIDENCE['restored_word'] = read(camera, 'tone_steps', 4).hex()
    files = board.card_files(camera)
    fresh = board.boot_mod_card(tmp_path_factory.mktemp('tone-again'), files)
    try:
        board.settle(fresh)
        for _ in range(20):                                        # the restore is posted on the ui task
            if read(fresh, 'tone_steps', 4) == b'\x01\x05\x00\x00':
                break
            fresh.run(100_000_000)
        assert read(fresh, 'tone_steps', 4) == b'\x01\x05\x00\x00'
        assert board.ivalue(fresh, 'd_range_priority') == 0
        assert board.byte(fresh, board.HIGHLIGHT_KEY) == 4
        EVIDENCE['fresh_boot_word'] = read(fresh, 'tone_steps', 4).hex()
    finally:
        fresh.board.close()
        (camera.root / 'evidence.json').write_text(json.dumps(EVIDENCE, indent=1, default=str))
