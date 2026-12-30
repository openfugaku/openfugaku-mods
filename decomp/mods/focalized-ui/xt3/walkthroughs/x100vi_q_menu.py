"""X-T3 5.11: Q in MENU STYLE X100VI, the shared Q page (q_menu_view.c) over the X-T3's tiles (xt3_q_content.c).

From the STOCK look, MENU STYLE > X100VI; BACK closes the menu. A short Q press opens Q on its first tile and
the focused tile's value strip lists the values its dial reaches. The d-pad moves to an enumerated tile; the rear
dial steps it to its next value, which stock holds and the strip follows, and back. Holding Q on the tiles opens
EDIT/SAVE QUICK MENU at the focused tile, and BACK returns to the tiles; a short Q press closes Q. Holding Q from
the shooting display opens Q and then the slots at the first tile; BACK returns and OK closes Q. MENU STYLE >
STOCK leaves the camera as the guide found it. Every settled screen with Q open has presented each frame it laid
out, and Focal reports no error."""
import struct

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import focal_nav as nav

from .quick_menu_edit import CLOSED, SLOTS, _edit, _hold_q, _page, _press, _q_open, _q_shown, _short_q, _shown
from .x100vi_live_values import SETUP_TITLE, _choose_live_style, _rail_to
from .x100vi_menu import SET_UP, X100VI, STOCK, _observed, _settled, _tree_up
from .x100vi_setup import _enter

COLUMNS, TILES = 4, 16
STRIP_TILE_OFFSET = 4 * (3 + 64)         # q_menu_view.c qv: struct Focalized_QValues, then strip_tile
NO_TILE = 16                             # q_menu_view.c Q_NO_TILE


def _strip(camera):
    """The shared Q page's value strip (q_menu_view.c qv): setting, count, current and the tile it is on."""
    address = nav.local_symbol(camera, 'qv')
    setting, count, current = struct.unpack('<3I', camera.read(address, 12))
    tile = struct.unpack('<I', camera.read(address + STRIP_TILE_OFFSET, 4))[0]
    return dict(setting=setting, count=count, current=current, tile=tile)


def _quick(camera):
    state = camera.quick_state()
    return dict(focus=state.focus, mask=state.enumerated_mask, applied=state.apply_count,
                refused=state.apply_refused, current=state.current,
                value=bytes(state.values[state.focus]).split(b'\0')[0].decode('utf-8', 'replace'))


def _move_to(camera, tile):
    """The d-pad from the focused tile to `tile`: RIGHT along the row, then DOWN along the column."""
    while _quick(camera)['focus'] % COLUMNS != tile % COLUMNS:
        focus = _quick(camera)['focus']
        _press(camera, 'right', lambda focus=focus: _quick(camera)['focus'] != focus, 'Q focus right')
    while _quick(camera)['focus'] != tile:
        focus = _quick(camera)['focus']
        _press(camera, 'down', lambda focus=focus: _quick(camera)['focus'] != focus, 'Q focus down')


def _step(camera, steps, description):
    """One rear dial detent on the focused tile; stock applies it and the strip shows the value stock holds.
    The screen settles with every frame it laid out presented."""
    before = _quick(camera)
    sequence = camera.frame_sequence()
    camera.turn_dial('rear_command_dial', steps, until=lambda: _quick(camera)['applied'] != before['applied'],
                     description=description)
    camera.wait_until(lambda: _strip(camera)['tile'] == before['focus'] and
                      _strip(camera)['current'] == _quick(camera)['current'], f'{description}: the strip')
    _shown(camera, sequence, description)
    after = _quick(camera)
    assert after['refused'] == before['refused'], (description, before, after)
    return after


@walkthrough('Use Q in the X100VI look on the X-T3', role='test', feature='focalized_ui')
def x100vi_q_menu(camera, guide):
    assert nav.local_int(camera, 'xt3_style') == STOCK

    # STOCK look: SET UP > FUJIMOD SET-UP > MENU STYLE > X100VI; BACK closes the menu.
    nav.open_page(camera)
    nav.rail_to(camera, SET_UP)
    nav.enter_group(camera, 'FUJIMOD SET-UP')
    nav.open_picker(camera, 'MENU STYLE')
    nav.move_choice(camera, X100VI)
    with guide.step('Choose MENU STYLE > X100VI'):
        camera.press('menu_ok', until=lambda: _tree_up(camera), description='the X100VI menu')
        _settled(camera, 'the X100VI menu')
    while _observed(camera).depth > 1:
        depth = _observed(camera).depth
        camera.press('back', until=lambda depth=depth: _observed(camera).depth < depth, description='BACK')
    camera.press('back', until=lambda: not nav.page_open(camera), description='the menu to close')

    # A short Q press opens the shared Q page on its first tile.
    _short_q(camera, lambda: _q_shown(camera), 'Q to open')
    with guide.step('Q opens on the shared Q page'):
        quick = _quick(camera)
        assert _page(camera) == CLOSED and quick['focus'] == 0 and quick['mask'], quick
        assert nav.local_int(camera, 'xt3_style') == X100VI

    # The rear dial steps an enumerated tile; its strip lists the values the dial reaches.
    mask = _quick(camera)['mask']
    tile = next(t for t in range(1, TILES) if mask >> t & 1 and t % COLUMNS and t < 12)
    _move_to(camera, tile)
    camera.wait_until(lambda: _strip(camera)['tile'] == tile, 'the strip on the focused tile')
    strip = _strip(camera)
    with guide.step('The focused tile shows its value strip'):
        assert strip['count'] > 1 and strip['current'] < strip['count'], strip
    original = _quick(camera)
    with guide.step('The rear dial steps the tile to its next value'):
        stepped = _step(camera, 1, 'the rear dial a step right')
        assert stepped['value'] != original['value'] or stepped['current'] != original['current'], (original, stepped)
    with guide.step('The rear dial steps the tile back'):
        back = _step(camera, -1, 'the rear dial a step left')
        assert back['current'] == original['current'] and back['value'] == original['value'], (original, back)

    # Holding Q on the tiles opens the slots at the focused tile; BACK returns; a short press closes Q.
    _hold_q(camera, 'Q held on Q')
    with guide.step('Hold Q on Q: EDIT/SAVE QUICK MENU at the focused tile'):
        edit = _edit(camera)
        assert _q_open(camera) and edit['page'] == SLOTS and edit['slot'] == tile, edit
        assert edit['held_ms'] >= 1500, edit
    _press(camera, 'back', lambda: _page(camera) == CLOSED, 'BACK to Q\'s tiles')
    with guide.step('BACK returns to Q\'s tiles'):
        assert _q_open(camera) and _quick(camera)['focus'] == tile
    _short_q(camera, lambda: not _q_open(camera), 'a short Q press to close Q')
    with guide.step('A short Q press closes Q'):
        assert _page(camera) == CLOSED

    # Holding Q from the shooting display opens Q, then the slots at the first tile.
    _hold_q(camera, 'Q held from the shooting display')
    with guide.step('Hold Q from the shooting display: EDIT/SAVE QUICK MENU at A1'):
        edit = _edit(camera)
        assert _q_open(camera) and edit['page'] == SLOTS and edit['slot'] == 0, edit
    _press(camera, 'back', lambda: _page(camera) == CLOSED, 'BACK to Q\'s tiles')
    _press(camera, 'menu_ok', lambda: not _q_open(camera), 'OK to close Q')
    assert camera.focal_health().error == 0

    # MENU STYLE > STOCK.
    camera.press('menu_ok', until=lambda: _tree_up(camera), description='the X100VI menu')
    _settled(camera, 'the X100VI menu')
    _rail_to(camera, SETUP_TITLE)
    _enter(camera, 'FUJIMOD SET-UP')
    _choose_live_style(camera, guide)
    nav.close_page(camera)
