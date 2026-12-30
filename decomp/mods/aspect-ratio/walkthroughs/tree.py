"""EDIT ASPECT RATIOS as the menu tree lists it (lib/menu-tree), read on the
booted camera: the editor is the declared page its record names, listed once
on SHAPE & ASPECT, and its rows are computed: one per ratio in the catalog,
each with the check box the hand-written row shows, then ADD RATIO. A custom
ratio's row is a page whose rows are ENABLED, EDIT RATIO and DELETE."""
import ctypes
from pathlib import Path
import runpy
import struct

from fujimod.walkthroughs import walkthrough
from tools.focalized_ui.observation import MenuItem
from tools.walkthroughs import spare_scratch
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.framing.rows import RATIO_EDITOR, ratio_row
from tools.walkthroughs.target import firmware_id

from .custom_ratios import SETTINGS

NONE = 0xffffffff
KIND_PAGE, KIND_COMMAND = 0, 3
ICON_ARTWORK = 2
STATUS_ENABLED = 0
# The artwork of the hand-written rows' check box (ICO_CHECK and its
# unchecked counterpart), which the tree's rows show as their icon. The menu
# ABI header behind fm_stock_check_box.h (stock-menu/exr2/abi's generated fm_menu_abi.h)
# defines X70_MENU_CHECK_ICON / X70_MENU_UNCHECK_ICON per body from the same
# table; a body without its own IDs gets the X70's 0x3c5 and 0x665.
_ABI = Path(__file__).resolve().parents[2] / 'lib/stock-menu/exr2/abi/generate.py'


def _check_icons(firmware):
    tables = runpy.run_path(str(_ABI))
    check, uncheck = tables['CHECK_ICONS'].get(firmware, tables['X70_CHECK_ICONS'])
    return 0xff000000 | check, 0xff000000 | uncheck


CHECKED, UNCHECKED = _check_icons(firmware_id())
CUSTOM = (2, 1)


def _address(camera, name):
    value = camera.symbols[name]
    return int(value, 0) if isinstance(value, str) else int(value)


def _read_string(camera, address):
    if not address:
        return ''
    text = b''
    while True:
        chunk = camera.board.read_memory(address + len(text), 32, 0)
        end = chunk.find(b'\0')
        if end >= 0:
            return (text + chunk[:end]).decode('utf-8', 'replace')
        text += chunk


def _guest(camera, address, *arguments):
    from emulator.testbed.guest_calls import guest_call
    return guest_call(camera.board, address, *arguments) & 0xffffffff


def _record(camera, name):
    """The hand-written record's address and struct x70_menu_item."""
    address = _address(camera, name)
    return address, MenuItem.from_buffer_copy(
        camera.board.read_memory(address, ctypes.sizeof(MenuItem), 0))


def _tree_node(camera, identity, out):
    """struct FM_MenuNode, as FM_Menu_getNode fills it."""
    assert _guest(camera, camera.symbols['FM_Menu_getNode'], identity, out) == 0, hex(identity)
    data = camera.board.read_memory(out, 144, 0)
    found, kind, status, children, action, target = struct.unpack_from('<IIIiII', data)
    icon_kind, icon_value = struct.unpack_from('<iI', data, 136)
    text = lambda offset: bytes(data[offset:offset + 48]).split(b'\0', 1)[0].decode()
    return dict(id=found, kind=kind, status=status, children=children, action=action,
                target=target, label=text(36), value=text(88),
                icon=(icon_kind, icon_value))


def _children(camera, parent, out):
    count = _tree_node(camera, parent, out)['children']
    return [_guest(camera, camera.symbols['FM_Menu_getChildId'], parent, index)
            for index in range(count)]


@card_files({SETTINGS: b'{"screen":{"custom_aspect_ratios":[{"width":2,"height":1}]}}'})
# The tree is ready only once a menu provider publishes it (FM_MenuBody_publish,
# linked with focalized-ui or recipe-editor). Without one no menu shows the page.
@needs_linked('FM_Menu_getNode', 'FM_MenuBody_publish')
@walkthrough('The aspect ratio editor is the declared page with its computed rows', role='test')
def editor(camera, guide):
    camera.prepare_still_capture()   # a body with an interchangeable lens shows no scene without the fixture
    scratch = spare_scratch.reserve(camera, 144)
    assert scratch, 'the tree read has no scratch memory'
    _, record = _record(camera, RATIO_EDITOR)
    page = record.tree_node

    with guide.step('The record names the declared page, listed once on SHAPE & ASPECT'):
        assert page != NONE and page & 0xffff >= 0x3000, hex(page)
        node = _tree_node(camera, page, scratch)
        assert (node['kind'], node['label']) == (KIND_PAGE, 'EDIT ASPECT RATIOS'), node
        parent = _guest(camera, camera.symbols['FM_Menu_getParentId'], page)
        assert parent != NONE, hex(parent)
        shape = _tree_node(camera, parent, scratch)
        assert (shape['kind'], shape['label']) == (KIND_PAGE, 'SHAPE & ASPECT'), shape
        assert _children(camera, parent, scratch).count(page) == 1

    places = _guest(camera, camera.symbols['shape_aspect_ratio_count'], 0)
    with guide.step('Its rows are the ratios, each with its check, then ADD RATIO'):
        rows = _children(camera, page, scratch)
        assert len(rows) == places + 1, (len(rows), places)
        custom = NONE
        for place, identity in enumerate(rows[:-1]):
            node = _tree_node(camera, identity, scratch)
            # shape_aspect_ratio_preset_at answers -1 for a custom ratio, which
            # a guest call's 32-bit return shows as NONE.
            preset = _guest(camera, camera.symbols['shape_aspect_ratio_preset_at'], place, 0) != NONE
            address, record = _record(camera, ratio_row(camera, place, custom=not preset))
            check = _guest(camera, record.icon_resource_fn, address)
            record_label = _read_string(camera, _guest(camera, record.label_text, address))
            assert check in (CHECKED, UNCHECKED), hex(check)
            assert node['label'] == record_label, (place, node['label'], record_label)
            assert node['status'] == STATUS_ENABLED, node
            assert node['icon'] == (ICON_ARTWORK, check), (hex(identity), node['icon'], hex(check))
            if preset:
                assert node['kind'] == KIND_COMMAND and node['action'] != NONE, node
            else:
                assert node['kind'] == KIND_PAGE, node
                custom = identity
        add = _tree_node(camera, rows[-1], scratch)
        assert (add['kind'], add['label'], add['status']) == (
            KIND_COMMAND, 'ADD RATIO', STATUS_ENABLED), add
        assert add['action'] != NONE, add

    with guide.step("A custom ratio's page lists ENABLED, EDIT RATIO and DELETE"):
        assert custom != NONE, 'the catalog holds no custom ratio'
        ratio = _tree_node(camera, custom, scratch)
        assert (ratio['kind'], ratio['label']) == (KIND_PAGE, '2:1'), ratio
        assert _guest(camera, camera.symbols['FM_Menu_getParentId'], custom) == page
        actions = _children(camera, custom, scratch)
        assert [(_tree_node(camera, row, scratch)['kind'],
                 _tree_node(camera, row, scratch)['label']) for row in actions] == [
            (KIND_COMMAND, 'ENABLED'), (KIND_COMMAND, 'EDIT RATIO'),
            (KIND_COMMAND, 'DELETE')], actions
        for row in actions:
            assert _tree_node(camera, row, scratch)['action'] != NONE, hex(row)
        assert _guest(camera, camera.symbols['FM_Menu_getParentId'], actions[0]) == custom
        enabled = _tree_node(camera, actions[0], scratch)
        check = CHECKED if _guest(camera, camera.symbols['shape_aspect_ratio_enabled'],
                                  CUSTOM[0] | CUSTOM[1] << 16) else UNCHECKED
        assert enabled['icon'] == (ICON_ARTWORK, check), enabled['icon']
