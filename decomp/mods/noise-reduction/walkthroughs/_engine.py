"""NOISE REDUCTION rows and the still-engine words each saved photograph received."""
import struct

from tools.focalized_ui.drawn_text import drawn_text_boxes
from tools.focalized_ui.row_query import app_row
from tools.walkthroughs.menu_frames import gl_menu_style

STILL = 0xfff44000
SETTING = 'noise_reduction_menu'
QUICK_SETTING = 'noise_reduction_quick'


def nr_field(camera):
    """ui_input_settings.noise_reduction, per body (X70 +0x4a0, X100T +0x48c)."""
    from tools.bringup.input_settings_layout import fields
    return fields(camera.catalog.firmware_id)['noise_reduction'][0]
# Menu key, compiled option index and label for every row in SHOOTING MENU order.
ROWS = ((4, 0, '+2'), (3, 1, '+1'), (2, 2, '0'), (1, 3, '-1'), (0, 4, '-2'),
        (6, 5, 'LUMA NR OFF'), (7, 6, 'COLOR NR LOW'), (8, 7, 'SPECKLE NR ONLY'), (9, 8, 'NR OFF'))
LEVELS = {6: 'LUMA NR OFF', 7: 'COLOR NR LOW', 8: 'SPECKLE NR ONLY', 9: 'NR OFF'}
LUMA_OFF, COLOR_LOW, SPECKLE, OFF = 6, 7, 8, 9
MODE20, MODE19, MODE13 = 0x1, 0x10, 0x70000000   # FFF44500 chroma modes
WEAKEST_FIELDS = 0x3f3f3f3f       # FFF44634 fields 0-3 at 63
# The value a row shows beside its HIGH ISO NR label (lib/menu-stock-choices/noise/exr2/rows.c).
ROW_VALUES = {LUMA_OFF: 'LNR', COLOR_LOW: 'CNR', SPECKLE: 'SNR', OFF: 'OFF'}


def still_words(camera):
    """Nonzero still-engine registers the emulator received for the latest shot."""
    return camera.guide.report['capture_still_registers'][-1][0]


def still_word(words, offset):
    return words.get(hex(STILL + offset), 0)


def stock_dither(camera):
    """The luma/chroma dither enables stock leaves at this exposure: stock -2 on
    both X-E2 bodies writes 0x101 to FFF44300 and 0x1000001 to FFF4462C."""
    return (0, 1) if camera.catalog.firmware_id in ('xe2-411', 'xe2s-111') else (1, 1)


def assert_still_engine(camera, key, label, *, expected_dither=None):
    if expected_dither is None:
        expected_dither = stock_dither(camera)
    words = still_words(camera)
    word = lambda offset: still_word(words, offset)
    for offset in (0x01c, 0x020, 0x024, 0x028, 0x228):
        assert word(offset) == 0, (label, hex(STILL + offset), word(offset))
    fields = word(0x634) & WEAKEST_FIELDS
    if key == COLOR_LOW:
        assert fields == WEAKEST_FIELDS, (label, hex(STILL + 0x634), hex(fields))
    else:
        assert fields not in (0, WEAKEST_FIELDS), (label, 'stock wide fields', hex(fields))
    actual_dither = word(0x300) >> 16 & 1, word(0x62c) >> 24 & 1
    assert actual_dither == expected_dither, (label, 'luma/chroma dither', actual_dither, expected_dither)
    first_wide, second_wide, modes = word(0x62c) & 1, word(0x638) & 1, word(0x500)
    assert first_wide == (key in (LUMA_OFF, COLOR_LOW)), (label, 'first wide pass', first_wide)
    if key != LUMA_OFF:
        assert second_wide == 0, (label, 'second wide pass', second_wide)
    expected = {LUMA_OFF: (MODE20, MODE19, MODE13), COLOR_LOW: (MODE20, MODE19, MODE13),
                SPECKLE: (MODE19,), OFF: ()}[key]
    on = tuple(mode for mode in (MODE20, MODE19, MODE13) if modes & mode)
    assert on == expected, (label, hex(STILL + 0x500), hex(modes))
    return dict(words={hex(STILL + offset): word(offset) for offset in (0x01c, 0x020, 0x024, 0x028, 0x228, 0x300, 0x500, 0x62c, 0x634, 0x638)})


def assert_mod_level(camera, key, label):
    assert camera.word(camera.symbols['ui_input_settings'] + nr_field(camera)) == 0, (label, 'stock NR')
    assert camera.word(camera.symbols['noise_reduction_enabled']) == 1, label
    assert camera.word(camera.symbols['noise_reduction_value']) == key, (label, key)


LINES = 'noise_reduction_lines_text'
LINE_BYTES = 96
# Stage states each row's option-list lines must name (DESIGN.md "Stage lines").
LINE_STATES = {
    'stock': ('DEMOSAIC SMOOTH', 'SPECKLE ON', 'BLUR ON'),
    LUMA_OFF: ('TEXTURE OFF', 'DEMOSAIC DETAILED', 'SPECKLE ON', 'BLUR ON'),
    COLOR_LOW: ('TEXTURE OFF', 'DEMOSAIC DETAILED', 'KEEP BLOTCH 63', 'SPECKLE ON', 'BLUR ON'),
    SPECKLE: ('TEXTURE OFF', 'DEMOSAIC DETAILED', 'KEEP BLOTCH ALL', 'SPECKLE ON', 'BLUR OFF'),
    OFF: ('TEXTURE OFF', 'DEMOSAIC DETAILED', 'KEEP BLOTCH ALL', 'SPECKLE OFF', 'BLUR OFF'),
}


def drawn_lines(camera):
    raw = bytes(camera.board.read_memory(camera.symbols[LINES], 2 * LINE_BYTES, 0))
    return [raw[i:i + LINE_BYTES].split(b'\0', 1)[0].decode() for i in (0, LINE_BYTES)]


def assert_lines(camera, key, label):
    """The highlighted row's two lines name every stage with its state."""
    if gl_menu_style(camera):
        texts = drawn_text_boxes(camera.board, camera.symbols)
        boxes = {box for text, box in texts if text.startswith(('LUMA NR:', 'CHROMA NR:'))}
        description = ' '.join(text for text, box in texts if box in boxes)
        luma, separator, chroma = description.partition('CHROMA NR:')
        assert separator, (label, description)
        chroma = separator + chroma
    else:
        luma, chroma = drawn_lines(camera)
    assert luma.startswith('LUMA NR: TEXTURE ') and chroma.startswith('CHROMA NR: KEEP BLOTCH '), (label, luma, chroma)
    for state in LINE_STATES[key if key in LEVELS else 'stock']:
        assert state in luma + ' · ' + chroma, (label, state, luma, chroma)
    if key not in LEVELS:
        texture = luma.removeprefix('LUMA NR: TEXTURE ').split(' ', 1)[0]
        assert all(part.isdigit() for part in texture.split('-')), (label, luma)
        assert 'KEEP BLOTCH ALL' not in chroma and 'KEEP BLOTCH 63' not in chroma, (label, chroma)
    return luma, chroma


def _text_objects(camera):
    """Rendered stock text objects (ov48b_state.h ov48b_resource_object):
    text, x, y and width after rasterization, in the stock pane's units."""
    out = []
    for bank in range(20):
        node = camera.word(camera.symbols['ov48b_object_lists'] + bank * 8)
        for _ in range(128):
            if not node:
                break
            raw = bytes(camera.board.read_memory(node, 0x34, 0))
            next_node, _, _, text, _, kind = struct.unpack_from('<6I', raw)
            width, = struct.unpack_from('<H', raw, 0x2a)
            x, y = struct.unpack_from('<hh', raw, 0x30)
            if kind == 1 and text:
                units = struct.unpack('<64H', bytes(camera.board.read_memory(text, 128, 0)))
                value = ''.join(chr(c - 0xe100 if 0xe120 <= c <= 0xe17e else c)
                                for c in units[:units.index(0) if 0 in units else 64])
                out.append(dict(text=value, x=x, y=y, width=width))
            node = next_node
        else:
            raise AssertionError('Unbounded stock resource object list')
    return out


def assert_row_value(camera, key, label, *, row_label='HIGH ISO NR'):
    """The selected NR row shows its value right of the label, never over
    it; a new level shows its short value."""
    if gl_menu_style(camera):
        index = camera.menu()['selected_item']['listed_index']
        row = app_row(camera.board, camera.symbols, index)
        assert row is not None and (row.icon_role or row.icon_glyph or row.icon_vector), label
        assert row.label.utf8.decode() == row_label, label
        value_text = row.value.utf8.decode()
        assert value_text and (key not in ROW_VALUES or value_text == ROW_VALUES[key]), (label, value_text)
        texts = drawn_text_boxes(camera.board, camera.symbols, text_bounds=True)
        row_box, = (box for text, box in texts if text == row_label)
        value_box, = (box for text, box in texts if text == value_text
                      and box[1] < row_box[3] and row_box[1] < box[3])
        assert row_box[2] <= value_box[0], ('value overlaps the label', label, row_box, value_box)
        return dict(label=row_label, value=value_text, label_box=row_box, value_box=value_box)
    objects = _text_objects(camera)
    rows = [o for o in objects if o['text'].endswith(row_label)]
    assert len(rows) == 1, (label, objects)
    row = rows[0]
    values = [o for o in objects if o['y'] == row['y'] and o is not row]
    assert len(values) == 1, (label, row, values)
    value = values[0]
    assert value['width'] and row['width'], (label, row, value)
    assert value['x'] >= row['x'] + row['width'], ('value overlaps the label', label, row, value)
    if key in ROW_VALUES:
        assert value['text'] == ROW_VALUES[key], (label, value)
    return dict(label=row, value=value)


def assert_popup_title(camera, label):
    """The choice popup uses the renamed parent-row title."""
    if gl_menu_style(camera):
        ui = camera.focalized_ui_menu
        assert ui.open(camera.board) and ui.popup_state(camera.board) == 'open', label
        texts = drawn_text_boxes(camera.board, camera.symbols)
        titles = [box for text, box in texts if text == 'HIGH ISO NR' and box[1] < 48]
        assert titles, (label, texts)
        return titles
    objects = _text_objects(camera)
    titles = [o for o in objects if o['text'].endswith('HIGH ISO NR')]
    assert titles, (label, objects)
    return titles
