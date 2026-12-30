"""FUJIMOD SET-UP as a declared page in Focalized UI's menu, read from the
menu tree's observation: the SET-UP rail reaches its row, the page opens as
its views place it, every sub-page opens, takes a move and leaves, and the
color editors preview a swatch and take it back or apply it."""
import ctypes

from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.applicability import needs

from emulator.testbed.guest_calls import guest_call

NONE = 0xffffffff
SETUP = 0x0101
TEXT = ctypes.c_char * 192


class Observation(ctypes.Structure):
    """struct Focalized_MenuObservation (focalized-ui/menu_observation.h)."""
    _fields_ = [('sequence', ctypes.c_uint32),
                ('depth', ctypes.c_uint8), ('rail', ctypes.c_uint8),
                ('picker', ctypes.c_uint8), ('truncated', ctypes.c_uint8),
                ('tab', ctypes.c_uint8), ('tab_count', ctypes.c_uint8),
                ('stack', ctypes.c_uint32 * 8), ('tabs', ctypes.c_uint32 * 16),
                ('tab_first', ctypes.c_uint16 * 16), ('tab_rows', ctypes.c_uint16 * 16),
                ('tab_vector', ctypes.c_uint32 * 16), ('tab_badge', ctypes.c_uint32 * 16),
                ('page', ctypes.c_uint32), ('focused', ctypes.c_uint32),
                ('row_count', ctypes.c_int32), ('focused_index', ctypes.c_int32),
                ('first_visible', ctypes.c_int32), ('visible_count', ctypes.c_int32),
                ('picker_node', ctypes.c_uint32), ('picker_key', ctypes.c_uint32),
                ('option_count', ctypes.c_int32), ('option_index', ctypes.c_int32),
                ('question', ctypes.c_uint8), ('question_index', ctypes.c_int32),
                ('navigation', ctypes.c_uint32), ('scroll', ctypes.c_uint32),
                ('list', ctypes.c_uint32),
                ('frames', ctypes.c_uint8), ('frame_index', ctypes.c_int32),
                ('frame_count', ctypes.c_int32),
                ('editor', ctypes.c_uint8), ('editor_definition', ctypes.c_uint32),
                ('editor_field', ctypes.c_int32), ('editor_field_count', ctypes.c_int32),
                ('editor_values', ctypes.c_int32 * 8),
                ('picker_list', ctypes.c_uint32),
                ('applied_count', ctypes.c_uint32),
                ('applied_node', ctypes.c_uint32), ('applied_key', ctypes.c_uint32),
                ('rows', ctypes.c_uint32 * 128),
                ('live_picker', ctypes.c_uint8), ('live_shift', ctypes.c_uint8),
                ('live_row', ctypes.c_uint32), ('live_count', ctypes.c_int32),
                ('live_index', ctypes.c_int32), ('live_key', ctypes.c_uint32),
                ('live_current', ctypes.c_int32),
                ('live_first', ctypes.c_int32), ('live_visible', ctypes.c_int32),
                ('live_values', ctypes.c_int32 * 2),
                ('live_title', TEXT), ('live_name', TEXT), ('live_axis', TEXT * 2),
                ('live_left', ctypes.c_float), ('live_width', ctypes.c_float),
                ('live_top', ctypes.c_float), ('live_scroll', ctypes.c_float)]


def _seen(camera):
    """The published observation, or None while a part of it is being written."""
    address = camera.symbols['Focalized_observedMenuTree']
    seen = Observation.from_buffer_copy(
        camera.board.read_memory(address, ctypes.sizeof(Observation), 0))
    return None if seen.sequence & 1 or camera.word(address) != seen.sequence else seen


def _wait(camera, predicate, description):
    found = {}

    def ready():
        found['seen'] = _seen(camera)
        return found['seen'] is not None and predicate(found['seen'])

    try:
        camera.wait_until(ready, description, seconds=15, track_frames=False)
    except TimeoutError as error:
        seen = found.get('seen')
        state = {name: camera.word(name) for name in
                 ('Focalized_sessionPhase', 'Focalized_sessionAppChoice', 'session_error')
                 if name in camera.symbols}
        if seen is not None:
            state.update(depth=seen.depth, rail=seen.rail, picker=seen.picker,
                         tabs=seen.tab_count, page=hex(seen.page),
                         focused=hex(seen.focused), rows=seen.row_count,
                         index=seen.focused_index)
        raise AssertionError(f'{description}: {state}') from error
    return found['seen']


def _press(camera, key, predicate, description):
    camera.press(key, capture=False)
    seen = _wait(camera, predicate, description)
    # The tree observation is live; the old menu's description is written
    # after the frame. A step's screenshot reads the description, so wait
    # until it shows the same screen as the observation.
    def shown():
        current, description = _seen(camera), camera.focalized_ui_menu.describe(camera.board)
        return (current is not None and description is not None
                and bool(description.popup) == bool(current.picker)
                and camera.focalized_ui_menu.laid_out(camera.board))
    camera.wait_until(shown, 'the menu shown as the tree reports it', seconds=15,
                      track_frames=False)
    return seen


def _call(camera, name, *arguments):
    return guest_call(camera.board, camera.symbols[name], *arguments) & 0xffffffff


def _node(camera, identity):
    """struct FM_MenuNode, as FM_Menu_getNode fills it."""
    import struct
    out = camera.symbols['TreeFixture_node']
    assert _call(camera, 'FM_Menu_getNode', identity, out) == 0, hex(identity)
    data = camera.board.read_memory(out, 144, 0)
    found, kind, status, children, action, target = struct.unpack_from('<IIIiII', data)
    text = lambda offset: bytes(data[offset:offset + 48]).split(b'\0', 1)[0].decode()
    return dict(id=found, kind=kind, status=status, children=children, action=action,
                target=target, label=text(36), value=text(88))


def _children(camera, parent):
    count = _node(camera, parent)['children']
    return [_call(camera, 'FM_Menu_getChildId', parent, index) for index in range(count)]


GROUP, HIDDEN = 1, 2


def _rows(camera, parent):
    """The rows a page lists: its children that are not hidden, with a group's
    heading, when it has a label, and its children in the group's place."""
    rows = []
    for identity in _children(camera, parent):
        node = _node(camera, identity)
        if node['status'] == HIDDEN:
            continue
        if node['kind'] == GROUP:
            if node['label']:
                rows.append(identity)
            rows.extend(_rows(camera, identity))
        else:
            rows.append(identity)
    return rows


def _labelled(camera, parent, label):
    for identity in _rows(camera, parent):
        if _node(camera, identity)['label'] == label:
            return identity
    return NONE


def _focus(camera, child, description):
    """DOWN until the page focuses `child`."""
    seen = _seen(camera)
    for _ in range(32):
        if seen.focused == child:
            return seen
        before = seen.focused
        seen = _press(camera, 'down', lambda s: s.focused != before, description)
    raise AssertionError(f'{description}: {hex(seen.focused)}')


def _enter(camera, guide, page, child, depth, within=()):
    """Open a page `page` lists, move once inside it, enter each of the pages
    named `within` that it lists in turn, and leave."""
    seen = _focus(camera, child, 'focus on ' + _node(camera, child)['label'])
    label = _node(camera, child)['label']
    seen = _press(camera, 'ok', lambda s: s.depth == depth and s.page == child,
                  label + ' opens')
    with guide.step(label + ' opens as its own page'):
        assert seen.page == child and seen.depth == depth
        assert _node(camera, seen.page)['id'] == child
        inside = _rows(camera, child)
        if inside:
            assert seen.focused == NONE or seen.focused in inside, (
                hex(seen.focused), [hex(item) for item in inside])
    first = seen.focused
    seen = _press(camera, 'down',
                  lambda s: s.page == child and (s.focused != first or len(inside) < 2),
                  label + ' moves')
    for inner in within:
        deeper = _labelled(camera, child, inner)
        if deeper != NONE:
            _enter(camera, guide, child, deeper, depth + 1)
    seen = _press(camera, 'back', lambda s: s.depth == depth - 1 and s.page == page,
                  'BACK leaves ' + label)
    with guide.step('BACK returns from ' + label + ' to ' + _node(camera, page)['label']):
        assert seen.focused == child, hex(seen.focused)


# The tree is read into the fixture mod's buffers, so the image needs it.
@needs(ref(menu='tree_fixture_page_item'))
@walkthrough('FUJIMOD SET-UP and its sub-pages in the menu tree', role='test',
             feature='fujimod_setup')
def setup_page(camera, guide):
    seen = _press(camera, 'menu', lambda s: s.depth == 1 and s.row_count > 0,
                  'the menu on its first page')
    seen = _press(camera, 'left', lambda s: s.rail, 'focus on the tab rail')
    for _ in range(seen.tab_count):
        if seen.page == SETUP:
            break
        tab = seen.tab
        seen = _press(camera, 'down', lambda s: s.tab != tab and s.page == s.tabs[s.tab],
                      'the next tab')
    with guide.step('The SET-UP rail lists FUJIMOD SET-UP'):
        assert seen.page == SETUP, hex(seen.page)
        rows = list(seen.rows[:seen.row_count])
        page = _labelled(camera, SETUP, 'FUJIMOD SET-UP')
        assert page != NONE and page in rows, [hex(item) for item in rows]

    seen = _press(camera, 'right', lambda s: not s.rail and s.focused != NONE,
                  'focus back in the rows')
    seen = _focus(camera, page, 'focus on FUJIMOD SET-UP')
    seen = _press(camera, 'ok', lambda s: s.depth == 2 and s.page == page,
                  'FUJIMOD SET-UP opens')

    with guide.step('FUJIMOD SET-UP opens as a page its view places'):
        assert seen.depth == 2 and seen.page == page
        assert _node(camera, page)['label'] == 'FUJIMOD SET-UP'
        children = _rows(camera, page)
        assert seen.focused in children, hex(seen.focused)
        assert _node(camera, seen.focused)['label'] == 'MODS'
        # The view places a slot for each row the page lists: its groups'
        # rows are among them, and the rows this build has no job for are not.
        assert list(seen.rows[:seen.row_count]) == children, (
            [hex(item) for item in seen.rows[:seen.row_count]],
            [hex(item) for item in children])

    # Each page the build's jobs give the setup page. CONNECT WI-FI is a page
    # of CHECK FOR UPDATES.
    mods = _labelled(camera, page, 'MODS')
    assert mods != NONE
    _enter(camera, guide, page, mods, 3)
    for label, within in (('CHECK FOR UPDATES', ('CONNECT WI-FI',)), ('CHANGE', ()),
                          ('BACK UP INTERNAL DATA', ())):
        child = _labelled(camera, page, label)
        if child != NONE:
            _enter(camera, guide, page, child, 3, within)

    # A color setting's editor is a window over its row: moving previews the
    # swatch, and BACK puts the setting back.
    rec = _labelled(camera, page, 'REC COLOR')
    seen = _focus(camera, rec, 'focus on REC COLOR')
    held = camera.word('fujimod_setup_appearance_rec')
    seen = _press(camera, 'ok', lambda s: s.depth == 3 and s.page == page and s.focused == rec,
                  'the REC COLOR window')
    with guide.step('OK on REC COLOR presents its swatches over the row'):
        assert seen.depth == 3 and seen.page == page and seen.focused == rec
        assert not seen.picker and not seen.editor
    seen = _press(camera, 'right', lambda s: camera.word('fujimod_setup_appearance_rec') != held,
                  'a swatch previewed')
    with guide.step('RIGHT previews the next swatch without saving it'):
        assert seen.depth == 3 and camera.word('fujimod_setup_appearance_rec') != held
    seen = _press(camera, 'back', lambda s: s.depth == 2 and s.page == page,
                  'BACK leaves the window')
    with guide.step('BACK takes the preview back'):
        assert seen.focused == rec
        assert camera.word('fujimod_setup_appearance_rec') == held

    # Applying keeps the previewed swatch and saves the setting.
    seen = _press(camera, 'ok', lambda s: s.depth == 3 and s.focused == rec,
                  'the REC COLOR window again')
    seen = _press(camera, 'right', lambda s: camera.word('fujimod_setup_appearance_rec') != held,
                  'a swatch previewed again')
    applied = camera.word('fujimod_setup_appearance_rec')
    seen = _press(camera, 'ok', lambda s: s.depth == 2 and s.page == page,
                  'OK applies the swatch and leaves')
    with guide.step('OK applies the swatch it previewed'):
        assert camera.word('fujimod_setup_appearance_rec') == applied != held
        assert seen.focused == rec

    for label in ('SET-UP COLOR', 'PLAY COLOR'):
        child = _labelled(camera, page, label)
        seen = _focus(camera, child, 'focus on ' + label)
        held = camera.word('fujimod_setup_appearance_setup' if label == 'SET-UP COLOR'
                           else 'fujimod_setup_appearance_play')
        _press(camera, 'ok', lambda s: s.depth == 3 and s.focused == child, label + ' window')
        _press(camera, 'right',
               lambda s: camera.word('fujimod_setup_appearance_setup' if label == 'SET-UP COLOR'
                                     else 'fujimod_setup_appearance_play') != held,
               label + ' previews')
        seen = _press(camera, 'back', lambda s: s.depth == 2 and s.page == page,
                      'BACK leaves ' + label)
        with guide.step(label + ' previews and BACK takes it back'):
            assert seen.focused == child
            assert camera.word('fujimod_setup_appearance_setup' if label == 'SET-UP COLOR'
                               else 'fujimod_setup_appearance_play') == held

    background = _labelled(camera, page, 'BACKGROUND COLOR')
    seen = _focus(camera, background, 'focus on BACKGROUND COLOR')
    held = camera.word('fujimod_setup_appearance_background')
    _press(camera, 'ok', lambda s: s.depth == 3 and s.focused == background,
           'the BACKGROUND COLOR window')
    _press(camera, 'right',
           lambda s: camera.word('fujimod_setup_appearance_background') != held,
           'a background hue previewed')
    previewed = camera.word('fujimod_setup_appearance_background')
    seen = _press(camera, 'ok', lambda s: s.depth == 2 and s.page == page,
                  'OK applies the hue and leaves')
    with guide.step('BACKGROUND COLOR applies the hue it previewed'):
        assert camera.word('fujimod_setup_appearance_background') == previewed != held
        assert seen.focused == background

    _press(camera, 'back', lambda s: s.depth == 1 and s.page == SETUP,
           'BACK leaves FUJIMOD SET-UP')
    with guide.step('BACK returns from FUJIMOD SET-UP to SET-UP'):
        assert _seen(camera).depth == 1 and _seen(camera).page == SETUP

