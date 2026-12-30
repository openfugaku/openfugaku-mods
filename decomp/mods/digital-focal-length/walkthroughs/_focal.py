"""Shared DIGITAL FOCAL LENGTH navigation, state and saved-file checks."""
import struct

from tools.walkthroughs.fixtures import card_files
from fujimod.walkthroughs import ref
from tools.walkthroughs.framing.outcomes import select_choice
from tools.walkthroughs import saved_settings

FOCAL_LENGTHS = ('28mm', '35mm', '50mm')
ROW_LABEL = 'DIGITAL FOCAL LENGTH'
FOCAL_LENGTH = ref(menu='ui_shooting_menu_node', key=0x6b)
QUALITY = ref(menu='ui_shooting_menu_node', key=0x3d)
QUALITIES = {0: 'FINE', 2: 'FINE+RAW'}
# ui_input_settings fields.
ZOOM_STEP, ZOOM_ON, CCD_RAW, CONT_MODE = 0x688, 0x67c, 0x6c, 0x10
# Current profile image byte of UI_SETP_SUPER_RESOLUTION_ZOOM_STEP;
# it lies in the profile
# tail that stock resets from defaults at boot.
PROFILE_ZOOM_STEP = 0x168c
RECORD_MODE = 0x00ca6cf0
ADVANCED = 0x00a95664
SINGLE_FRAME = 0x26a
SETTINGS = 'FUJIMOD/SETTINGS.JSN'

# Persistence guides opt in; normal boots retain both false defaults.
remember_zoom = card_files({SETTINGS: b'{"teleconverter":{"remember_zoom":true}}'})


def word(camera, offset):
    return camera.word(camera.symbols['ui_input_settings'] + offset)


def applied(camera, step):
    return word(camera, ZOOM_STEP) == step and word(camera, ZOOM_ON) == int(step != 0)


def saved(camera):
    return camera.board.read_memory(camera.symbols['g_00c9bef0'] + PROFILE_ZOOM_STEP, 1)[0]


def card_choice(camera):
    document = saved_settings.saved(camera)
    if not isinstance(document, dict):
        return None
    return document.get('teleconverter', {}).get('focal_length', '28mm')


def wait_saved(camera, step):
    camera.wait_until(lambda: card_choice(camera) == FOCAL_LENGTHS[step],
                      f'save {FOCAL_LENGTHS[step]} to {SETTINGS}', seconds=10)


def choose(camera, guide, item, index, label):
    camera.return_to_shooting()
    with guide.step(choose_title(item)):
        camera.select_menu_item(item)
    camera.open_menu_item(item)
    with guide.step(f'Choose {label}'):
        select_choice(camera, index)
    camera.press('menu')
    camera.return_to_shooting()


def choose_title(item):
    # The stock catalog still names the row DIGITAL TELE-CONV.; the menu
    # shows the mod's label.
    if item is FOCAL_LENGTH:
        return f'Choose SHOOTING MENU > {ROW_LABEL}'
    return t'Choose {item.path()}'


def text_objects(camera):
    """Rendered stock text objects (ov48b_state.h ov48b_resource_object)."""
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


def drive_menu(camera):
    from emulator.viewer.stock_menu import descriptor
    camera.return_to_shooting()
    camera.press('drive', navigation=True)
    menu = camera.menu()
    drive = menu['parent_pointer'] or menu['pointer']
    layout = camera.catalog.menu_layout
    roots = camera.catalog.data['menus']['root_count']
    rows = descriptor(camera.board.read_memory, drive, layout, root_count=roots)['raw_items']
    children = [descriptor(camera.board.read_memory, row['child_pointer'], layout, root_count=roots)
                for row in rows if row['child_pointer']]
    assert any(child['setting_id'] == SINGLE_FRAME for child in children), (drive, children)
    if menu['parent_pointer']:
        camera.press('left', navigation=True)
    menu = camera.menu()
    # DRIVE publishes its selected child's node even while UP/DOWN move
    # between the root's rows. The live parent identifies that root.
    assert (menu['parent_pointer'] or menu['pointer']) == drive, menu


def single_frame(camera, guide):
    drive_menu(camera)
    with guide.step('Return to single-frame shooting'):
        camera.until('down', lambda menu: menu['setting_id'] == SINGLE_FRAME, 16)
    camera.press('menu')
    camera.return_to_shooting()


def power_cycle(camera, guide, step):
    with guide.fixture('Turn POWER off, then cold boot with the same SD and NAND media'):
        camera.power_cycle()
    camera.wait_until(lambda: applied(camera, step) and saved(camera) == step
                      and card_choice(camera) == FOCAL_LENGTHS[step]
                      and camera.word(camera.symbols['focal_length_loaded']) == 1
                      and camera.word(camera.symbols['focal_length_pending']) == 0,
                      f'restore {FOCAL_LENGTHS[step]}', seconds=20)
