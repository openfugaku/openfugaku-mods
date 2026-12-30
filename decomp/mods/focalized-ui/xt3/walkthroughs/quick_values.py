"""X-T3 5.11: MENU/OK on a Q tile opens the tile's values in Focal's Q, on every tile the camera starts with.

Two kinds of tile have no stock menu row to list their values: HIGHLIGHT TONE and SHADOW TONE, whose rows
tone-curve hides, and FLASH FUNCTION SETTING, which without a flash unit also holds a value its list lacks. Their
values are the Q popup's own keys (lib/focal/xpp-menu-model/xt3_quick_model.c). BACK closes the values and changes
no setting."""
import ctypes

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511.focalized_ui_menu import OPEN_QUICK

TILES = 16
BANK, BANK_BYTES = 0x0181c3a0, 0x1000   # settings bank 0


class ValuesState(ctypes.Structure):
    """struct Focalized_Xt3QuickAssignState (decomp/mods/focalized-ui/xt3_look.h)."""
    _fields_ = [(name, ctypes.c_uint32) for name in 'open slot row top count apply_count'.split()]


def _values(camera):
    address = camera.mod_address('Focalized_xt3QuickAssignState')
    return ValuesState.from_buffer_copy(camera.read(address, ctypes.sizeof(ValuesState)))


def _quick_open(camera):
    return camera.focalized_ui_menu.state(camera.board).open_page == OPEN_QUICK


def _focus(camera, tile):
    for key, step in (('down', 4), ('right', 1)):
        while (camera.quick_state().focus // step) % 4 != (tile // step) % 4:
            focus = camera.quick_state().focus
            camera.press(key, until=lambda focus=focus: camera.quick_state().focus != focus,
                         description=f'the Q focus toward tile {tile + 1}')


@walkthrough('Open the values of every Q tile on the X-T3', role='test')
def quick_values(camera, guide):
    start = camera.read(BANK, BANK_BYTES)
    camera.press('quick', until=lambda: _quick_open(camera), description='Q to open')
    state = camera.quick_state()
    titles = [bytes(title).split(b'\0')[0].decode() for title in state.titles]
    assert len(titles) == TILES and all(titles), titles
    for tile, title in enumerate(titles):
        _focus(camera, tile)
        camera.press('menu_ok', until=lambda: _values(camera).open, description=f'the values of {title}')
        shown = _values(camera)
        with guide.step(f'{title} opens its values'):
            assert shown.slot == tile and shown.count > 1 and shown.row < shown.count, (
                title, shown.slot, shown.count, shown.row)
        camera.press('back', until=lambda: not _values(camera).open, description=f'BACK from the values of {title}')
        assert _quick_open(camera), title
    camera.press('back', until=lambda: not _quick_open(camera), description='BACK to close Q')
    with guide.step('No setting changed'):
        after = camera.read(BANK, BANK_BYTES)
        assert after == start, [(hex(i), start[i], after[i]) for i in range(BANK_BYTES) if start[i] != after[i]]
