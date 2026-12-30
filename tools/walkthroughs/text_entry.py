"""The text keyboard (lib/text-entry): its published state, and typing on it
with the buttons or by touch, as a person would."""
import ctypes
import struct
from collections import deque

from .touch import touch_down, touch_up, touch_wait

KINDS = ('character', 'shift', 'delete', 'layer', 'space', 'return', 'caret_left', 'caret_right',
         'clear', 'reset')
LETTERS, NUMBERS, SYMBOLS = 0, 1, 2
SHIFT_OFF, SHIFT_ONCE, SHIFT_LOCKED = 0, 1, 2
CHARSET_ANY, CHARSET_UPPER_NAME, CHARSET_RATIO, CHARSET_IP = 0, 1, 2, 3
TEXT_CAPACITY = 64
AFFIX_BYTES = 16


class _Key(ctypes.LittleEndianStructure):
    """Public FM_TextEntryKey in lib/text-entry/include/fm_text_entry.h."""
    _fields_ = [(name, ctypes.c_uint8) for name in
                ('kind', 'character', 'layer', 'row', 'left', 'width')]


class _State(ctypes.LittleEndianStructure):
    """FM_TextEntryState, explicitly published for tools, not a heap layout.

    All fields are bytes in fm_text_entry.h; the linked symbol size must
    match before reading. Release images do not need compiler debug data.
    """
    _fields_ = [(name, ctypes.c_uint8) for name in
                ('opened', 'layer', 'shift', 'focus', 'focus_visible',
                 'alternative_count', 'alternative', 'length')] + [
        ('text', ctypes.c_uint8 * (TEXT_CAPACITY + 1)), ('key_count', ctypes.c_uint8),
        ('keys', _Key * 33), ('alternatives', ctypes.c_uint8 * 4),
        ('cursor', ctypes.c_uint8), ('waiting', ctypes.c_uint8),
        ('alerting', ctypes.c_uint8), ('charset', ctypes.c_uint8),
        ('prefix', ctypes.c_uint8 * AFFIX_BYTES), ('suffix', ctypes.c_uint8 * AFFIX_BYTES)]


def published_keyboard(camera):
    """The keyboard's published state, read once: for wait predicates."""
    name = 'FM_TextEntry_state'
    if camera.inventory.symbol_sizes.get(name) != ctypes.sizeof(_State):
        raise ValueError('Unsupported published FM_TextEntryState size')
    state = _State.from_buffer_copy(bytes(camera.board.read_memory(
        camera.symbols[name], ctypes.sizeof(_State), 0)))
    if (any(getattr(state, name) not in (0, 1) for name in
            ('opened', 'focus_visible', 'waiting', 'alerting'))
            or state.layer > SYMBOLS or state.shift > SHIFT_LOCKED
            or state.charset not in (CHARSET_ANY, CHARSET_UPPER_NAME, CHARSET_RATIO, CHARSET_IP)
            or not state.cursor <= state.length <= TEXT_CAPACITY
            or state.text[state.length] != 0
            or state.key_count > 33 or state.alternative_count > 4
            or state.alternative_count and state.alternative >= state.alternative_count
            or state.key_count and state.focus >= state.key_count):
        raise ValueError('Invalid published text keyboard state')
    text = bytes(state.text[:state.length])
    if any(not 32 <= byte <= 126 for byte in text):
        raise ValueError('Invalid published text keyboard text')
    affix = lambda field: bytes(field).split(b'\0')[0].decode('ascii')
    keys = []
    for key in state.keys[:state.key_count]:
        if (key.kind >= len(KINDS) or key.row >= 5 or not key.width
                or key.left + key.width > 100 or key.layer > SYMBOLS
                or key.kind == 0 and not 32 <= key.character <= 126):
            raise ValueError('Invalid published text keyboard key')
        keys.append(dict(kind=KINDS[key.kind], character=chr(key.character) if key.kind == 0 else None,
                         layer=key.layer, row=key.row, left=key.left, width=key.width))
    return dict(opened=state.opened, layer=state.layer, shift=state.shift,
                focus=state.focus, focus_visible=state.focus_visible,
                alternative_count=state.alternative_count, alternative=state.alternative,
                alternatives=bytes(state.alternatives[:state.alternative_count]).decode('ascii'),
                text=text.decode('ascii'), cursor=state.cursor, waiting=state.waiting,
                alerting=state.alerting, prefix=affix(state.prefix), suffix=affix(state.suffix), keys=keys)


def _native_keyboard(camera, shared):
    """Read the stock keyboard's published state and checked key tables."""
    name = 'FM_TextEntry_nativeState'
    if name not in camera.symbols:
        return None
    if camera.inventory.symbol_sizes.get(name) != 4:
        raise ValueError('Unsupported published FM_TextEntryNativeState size')
    opened, page, focus, first = bytes(camera.board.read_memory(camera.symbols[name], 4, 0))
    if opened not in (0, 1) or page >= 3 or focus >= 43 or first > 63:
        raise ValueError('Invalid published native text keyboard state')
    if not opened:
        return None
    if (not shared['opened'] or shared['keys'] or shared['waiting'] or shared['alerting']
            or not first <= shared['cursor'] < first + 24):
        raise ValueError('Native keyboard does not match its shared text/caret')
    navigation = bytes(camera.board.read_memory(camera.symbols['playback_text_key_pages'], 3*43*5, 0))
    layout = bytes(camera.board.read_memory(camera.symbols['ov48u_password_layouts'], 3*44*24, 0))
    pages, neighbors = [], []
    for layer in range(3):
        keys, links = [], []
        if struct.unpack_from('<I', layout, layer*0x420+43*24)[0] != 5:
            raise ValueError('Native keyboard lacks its bounded layout sentinel')
        for index in range(43):
            nav = navigation[layer*215+index*5:layer*215+(index+1)*5]
            if any(value >= 43 for value in nav[:4]):
                raise ValueError('Native keyboard neighbor exceeds its page')
            links.append(tuple(nav[:4]))
            offset = layer*0x420+index*24
            kind, = struct.unpack_from('<I', layout, offset)
            column, row, style = layout[offset+20:offset+23]
            if kind not in (2, 3, 4):
                raise ValueError('Unsupported native stock key kind')
            action = {39: 'caret_left', 40: 'caret_right', 41: 'delete', 42: 'return'}.get(index)
            character = chr(nav[4]) if index < 39 and 32 <= nav[4] <= 126 else None
            keys.append(dict(kind=action or ('space' if character == ' ' else 'character' if character else 'native_resource'),
                character=character, layer=layer, native_column=column, native_row=row, native_style=style))
        pages.append(keys)
        neighbors.append(links)
    return dict(shared, native=True, layer=page, focus=focus, first=first,
                keys=pages[page], native_pages=pages, native_neighbors=neighbors)


def _native_step(state, node, direction):
    """The checked native renderer's cross-page edges, plus its stock links."""
    page, key = node
    following = state['native_neighbors'][page][key][direction]
    # These edge keys cycle the layout, as they do in stock's editor.
    if direction == 2 and key in (0, 13, 26, 39):
        page = (page + 2) % 3
    elif direction == 3 and key in (12, 25, 38, 42):
        page = (page + 1) % 3
    return page, following


def _native_route(state, match, *, across_pages=False):
    """Shortest physical D-pad path over all 129 native (page, key) states."""
    start = state['layer'], state['focus']
    queue, seen = deque([(start, [])]), {start}
    while queue:
        node, path = queue.popleft()
        if (across_pages or node[0] == start[0]) and match(state['native_pages'][node[0]][node[1]]):
            return path
        for direction, button in enumerate(('up', 'down', 'left', 'right')):
            following = _native_step(state, node, direction)
            if following not in seen:
                seen.add(following)
                queue.append((following, path + [(button, following)]))
    raise AssertionError(('No matching native keyboard key', state['layer']))


def _native_focus(camera, match, *, across_pages=False):
    state = _editing(camera)
    before = state['text'], state['cursor']
    for button, expected in _native_route(state, match, across_pages=across_pages):
        camera.press(button, navigation=True, capture=False)
        state = _editing(camera)
        assert (state['layer'], state['focus']) == expected, (button, expected, state)
        assert (state['text'], state['cursor']) == before, 'Navigation changed native keyboard text'
    assert match(state['keys'][state['focus']])
    return state


def _native_presented(camera, state):
    # UILIB rebuilds banks 1–19 per OSD update, including the title and field.
    fonts = _font_objects(camera, first_bank=1)
    titles = [item['text'] for item in fonts if item['y'] < 48]
    visible = state['text'][state['first']:state['first']+24].rstrip()
    return bool(titles) and (not visible or visible in [item['text'] for item in fonts])


def _native_frame(camera, state):
    expected = state['layer'], state['focus'], state['text'], state['cursor']
    check = camera.catalog.implementation('frame_pixels')
    def pixels(png):
        proof = check(camera, png)
        return proof is not None and proof['kind'] == 'text-entry-keyboard' and proof['passed']
    capture_count = len(camera.guide.report.get('captures', []))
    frame = camera.capture(pixels=pixels)
    receipts = camera.guide.report.get('captures', [])[capture_count:]
    assert receipts and (receipts[-1].get('frame_memory') or {}).get('completion') == 'stock-display-wait', (
        'Native keyboard needs an actual completed stock OSD frame', receipts)
    # Also reject a capture adapter's fallback to another visible plane.
    assert pixels(frame.png()), 'The completed display does not show the native keyboard'
    now = _native_keyboard(camera, published_keyboard(camera))
    assert now is not None and (now['layer'], now['focus'], now['text'], now['cursor']) == expected
    assert _native_presented(camera, now), 'Native title/text changed during completed capture'



def observed_keyboard(camera):
    """Read one keyboard publication, or None while its modal is out of date."""
    from tools.focalized_ui.model import AppSnapshot

    state = published_keyboard(camera)
    native = _native_keyboard(camera, state)
    if native is not None:
        return native if _native_presented(camera, native) else None
    if not state['opened']:
        return state
    if not state['keys']:
        raise ValueError('Invalid published text keyboard state')
    if 'xpp_focal_open' in camera.symbols:
        # The X-Processor Pro root publishes no modal, so the drawn text field is the check.
        from tools.focalized_ui.drawn_text import drawn_texts as focal_texts
        return state if state['alerting'] or state['text'] in focal_texts(camera.board, camera.symbols) else None
    presenter = camera.focalized_ui_menu
    modal = presenter.modal(camera.board) if presenter is not None else None
    if (modal is not None and modal.keyboard and modal.key == state['focus']
            and (state['alerting'] or AppSnapshot.text(modal.text) == state['text'])):
        return state
    return None


def keyboard(camera):
    """Wait for the native keyboard and its presenter to agree."""
    try:
        state = camera.wait_until(lambda: observed_keyboard(camera), 'the published text keyboard modal',
                                  seconds=5, track_frames=False)
    except RuntimeError:
        if 'FM_TextEntry_nativeState' in camera.symbols and camera.guide is not None:
            published = published_keyboard(camera)
            camera.guide.report.setdefault('text_entry_wait_diagnostics', []).append(dict(
                published={key: published[key] for key in ('opened', 'focus', 'text', 'cursor')},
                native_state=list(camera.board.read_memory(camera.symbols['FM_TextEntry_nativeState'], 4, 0)),
                fonts=_font_objects(camera, tolerate_errors=True)[:128]))
        raise
    if state.get('native'):
        _native_frame(camera, state)
    return state


def _editing(camera):
    state = keyboard(camera)
    assert state['opened'] and not state['waiting'] and not state['alerting'], state
    return state


def _find(state, match):
    return next((index for index, key in enumerate(state['keys']) if match(key)), None)


def focus_key(camera, match):
    """Move the focus with the D-pad to the shown key `match` accepts."""
    if _editing(camera).get('native'):
        return _native_focus(camera, match)
    for _ in range(48):
        state = _editing(camera)
        keys, focus = state['keys'], state['focus']
        goal = _find(state, match)
        assert goal is not None, ('no such key on the shown layer', state['layer'])
        if focus == goal:
            return state
        row, goal_row = keys[focus]['row'], keys[goal]['row']
        if row != goal_row:
            rows = max(key['row'] for key in keys) + 1
            down = (goal_row - row) % rows
            button = 'down' if down <= rows - down else 'up'
        else:
            same = [index for index, key in enumerate(keys) if key['row'] == row]
            right = (same.index(goal) - same.index(focus)) % len(same)
            button = 'right' if right <= len(same) - right else 'left'
        camera.press(button, navigation=True, capture=False)
    raise AssertionError('the D-pad did not reach the key')


def _key_boxes(camera):
    """The keyboard's key hit regions under its title (which holds the back
    button), in key order, or None while it is not on screen."""
    from tools.focalized_ui.drawn_text import drawn_hit_boxes
    state = observed_keyboard(camera)
    if state is None or not state['opened']:
        return None
    if state.get('native'):
        raise ValueError('The native stock keyboard has no touch input backend')
    count = len(state['keys'])
    for layer in reversed(drawn_hit_boxes(camera.board, camera.symbols)):
        keys = [hit[1] for hit in layer if hit[1][1] >= TITLE_HEIGHT]
        if len(keys) == count:
            return keys
    return None


def key_box(camera, index):
    """Key `index`'s box on screen, once the keyboard has slid fully onto the
    screen."""
    def resting():
        keys = _key_boxes(camera)
        if keys is not None and all(x1 <= SCREEN[0] and y1 <= SCREEN[1] for _, _, x1, y1 in keys):
            return keys
        return None
    boxes = camera.wait_until(resting, 'the keyboard on screen', seconds=5, track_frames=False)
    return boxes[index]


def _tap(camera, index):
    x0, y0, x1, y1 = key_box(camera, index)
    point = (round((x0 + x1) / 2), round((y0 + y1) / 2))
    touch_down(camera, point)
    touch_wait(camera, 0.06)
    touch_up(camera, point)
    touch_wait(camera, 0.06)


def press_key(camera, match, *, touch=False):
    """Press the shown key `match` accepts: by touch, or focus it and press OK."""
    state = _editing(camera)
    if state.get('native'):
        if touch:
            raise ValueError('The native stock keyboard has no touch input backend')
        _native_focus(camera, match)
        camera.press('menu', navigation=True, capture=False)
        if _native_keyboard(camera, published_keyboard(camera)) is not None:
            keyboard(camera)
        else:
            camera.capture()  # completed native card on accept/cancel
        return
    if touch:
        state = _editing(camera)
        index = _find(state, match)
        assert index is not None, ('no such key on the shown layer', state['layer'])
        _tap(camera, index)
    else:
        focus_key(camera, match)
        camera.press('ok', navigation=True, capture=False)


def type_character(camera, character, *, touch=False):
    """Type one character at the caret, changing layer and shift as a person
    would."""
    state = _editing(camera)
    before, cursor = state['text'], state['cursor']
    if state.get('native'):
        if touch:
            raise ValueError('The native stock keyboard has no touch input backend')
        _native_focus(camera, lambda key: key['character'] == character, across_pages=True)
        camera.press('menu', navigation=True, capture=False)
        result = _editing(camera)
        assert result['text'] == before[:cursor] + character + before[cursor:], result
        assert result['cursor'] == cursor + 1, result
        return
    for _ in range(4):
        state = keyboard(camera)
        if character == ' ':
            press_key(camera, lambda key: key['kind'] == 'space', touch=touch)
            break
        if character.isalpha():
            if state['layer'] != LETTERS:
                press_key(camera, lambda key: key['kind'] == 'layer' and key['layer'] == LETTERS,
                          touch=touch)
                continue
            if character.isupper() != (state['shift'] != SHIFT_OFF):
                press_key(camera, lambda key: key['kind'] == 'shift', touch=touch)
                continue
            press_key(camera, lambda key: key['character'] == character, touch=touch)
            break
        if _find(state, lambda key: key['character'] == character) is not None:
            press_key(camera, lambda key: key['character'] == character, touch=touch)
            break
        # Letters lead to numbers; numbers and symbols lead to each other.
        target = NUMBERS if state['layer'] != NUMBERS else SYMBOLS
        press_key(camera, lambda key: key['kind'] == 'layer' and key['layer'] == target, touch=touch)
    after = keyboard(camera)['text']
    assert after == before[:cursor] + character + before[cursor:], (before, cursor, character, after)


def type_text(camera, text, *, touch=False):
    for character in text:
        type_character(camera, character, touch=touch)


def hold_key(camera, match):
    """Put a finger on the shown key `match` accepts and hold it there past
    the long press. Returns the point; `lift` ends the touch."""
    state = keyboard(camera)
    if state.get('native'):
        raise ValueError('The native stock keyboard has no long-press touch backend')
    index = _find(state, match)
    assert index is not None, ('no such key on the shown layer', state['layer'])
    x0, y0, x1, y1 = key_box(camera, index)
    point = (round((x0 + x1) / 2), round((y0 + y1) / 2))
    touch_down(camera, point)
    touch_wait(camera, 0.7)
    return point


def lift(camera, point, choice=None):
    """Lift the held finger. With `choice`, first slide up onto the choices
    the hold opened and along them to that character."""
    from .touch import touch_move
    if choice is not None:
        alternatives = keyboard(camera)['alternatives']
        assert choice in alternatives, (choice, alternatives)
        goal = alternatives.index(choice)
        x0, y0, x1, y1 = key_box(camera, keyboard(camera)['focus'])
        x, y = point[0], round(y0 - (y1 - y0) / 2)
        for _ in range(64):
            touch_move(camera, (x, y))
            touch_wait(camera, 0.04)
            current = keyboard(camera)['alternative']
            if current == goal:
                break
            x += 4 if current < goal else -4
        else:
            raise AssertionError('the finger did not reach the choice')
        point = (x, y)
    touch_up(camera, point)
    touch_wait(camera, 0.06)


# TextKeyboard (lib/focal/components) draws the text's first line under the
# 48-line title: 10 lines down, 42 tall. Its left edge is the start of the text.
TITLE_HEIGHT = 48
SCREEN = (720, 480)
FIRST_LINE_Y = TITLE_HEIGHT + 10 + 21
TEXT_START = (4, FIRST_LINE_Y)
TEXT_END = (716, FIRST_LINE_Y)


# The title's ‹, at the start of its band.
BACK_BUTTON = (24, 24)


def tap_back(camera):
    """Touch the title's back button and lift."""
    tap_text(camera, BACK_BUTTON)


def tap_text(camera, point):
    """Touch the text at `point` and lift."""
    touch_down(camera, point)
    touch_wait(camera, 0.06)
    touch_up(camera, point)
    touch_wait(camera, 0.06)


def slide_space(camera, distance):
    """Hold space until the keys turn into a trackpad, slide `distance`
    pixels sideways and lift."""
    from .touch import touch_move
    point = hold_key(camera, lambda key: key['kind'] == 'space')
    x, y = point
    step = 4 if distance > 0 else -4
    for _ in range(abs(distance) // 4):
        x += step
        touch_move(camera, (x, y))
        touch_wait(camera, 0.02)
    touch_up(camera, (x, y))
    touch_wait(camera, 0.06)


def hint_shown(camera):
    """The texts the keyboard draws: its keys, its text and the Q hint."""
    state = keyboard(camera)
    if state.get('native'):
        return drawn_texts(camera)
    from tools.focalized_ui.drawn_text import drawn_texts as focal_texts
    return focal_texts(camera.board, camera.symbols)


def accept(camera, *, touch=False):
    """Press the return key."""
    press_key(camera, lambda key: key['kind'] == 'return', touch=touch)


# Bodies whose dynamic-text font objects (identifier 0xfe000000) keep the
# rendered glyphs at object+0x6e. X-E2 4.11: its creator and encoder (see
# below). X-E2S 1.11: the same creator (add r1,r4,#0x6e; bl 0x1b590d8 at
# 0x1b5ace0) and a byte-identical encoder at the same overlay48 addresses.
# X100T 1.11: the stock keyboard's text field read there exactly the
# entered text, terminated, while its transient text pointer read empty.
DYNAMIC_TEXT_SNAPSHOTS = {'xe2-411', 'xe2s-111', 'x100t-111'}


def _font_objects(camera, *, first_bank=0, title_only=False, tolerate_errors=False):
    """Read bounded stock font objects without requesting a redraw."""
    objects = []
    snapshots = getattr(getattr(camera, 'catalog', None), 'firmware_id', None) in DYNAMIC_TEXT_SNAPSHOTS
    for bank in range(first_bank, 20):
        node = camera.word(camera.symbols['ov48b_object_lists'] + bank * 8)
        for _ in range(128):
            if not node:
                break
            raw = bytes(camera.board.read_memory(node, 56, 0))
            next_node, handle, identifier, text, _, kind = struct.unpack_from('<6I', raw)
            x, y = struct.unpack_from('<2h', raw, 48)
            if handle and kind == 1 and text and (not title_only or y < 48):
                record = dict(bank=bank, address=hex(node), handle=handle,
                              identifier=hex(identifier), x=x, y=y)
                try:
                    # The dynamic-text pointer is transient. Stock snapshots
                    # the rendered glyphs at object+0x6e (0xd4-byte object).
                    # X-E2 creator 0x1b5ace0/4 and encoder 0x1b590d8 verify
                    # this bounded 0x66-byte field, including its terminator.
                    dynamic = snapshots and identifier == 0xfe000000
                    address, count = (node + 0x6e, 51) if dynamic else (text, 128)
                    record['glyph_address'] = hex(address)
                    units = struct.unpack(f'<{count}H', bytes(camera.board.read_memory(address, count * 2, 0)))
                    if dynamic and 0 not in units:
                        raise ValueError('Unterminated stock font text')
                    if 0xf000 <= units[0] <= 0xfaff:
                        units = units[1:]
                    value = ''
                    for code in units:
                        if not code:
                            break
                        value += chr(code - 0xe100 if 0xe120 <= code <= 0xe17e else code)
                    record['text'] = value.rstrip()
                except (ValueError, RuntimeError) as error:
                    if not tolerate_errors:
                        raise
                    record['text_error'] = type(error).__name__
                objects.append(record)
            node = next_node
        else:
            raise AssertionError('Unbounded stock resource object list')
    return objects


def drawn_texts(camera, *, title=False):
    # ov48b_state.h: next/handle/id/UTF-16 text at +0/+4/+8/+12,
    # kind at +20 and x/y at +48. List membership and a live handle
    # identify submitted objects.
    return [item['text'] for item in _font_objects(camera, title_only=title)]


def shown_texts(camera, *, title=False):
    """The texts on the display: Focalized UI's (menu_frames.gl_shown) while it is
    the menu, and stock's drawn font objects (stock still draws Q, Fn and
    their reviews)."""
    from .menu_frames import gl_menu_style, gl_shown
    texts = gl_shown(camera, title=title) if gl_menu_style(camera) else []
    return texts + drawn_texts(camera, title=title)
