"""ISO AUTO SETTING > MIN. SHUTTER SPEED: AUTO through native input. AUTO is
stored as value 15 and converted to the X-T3's AUTO marker; stock values keep
their stock conversion."""
import json
import struct

from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.framing.outcomes import select_choice
from tools.walkthroughs.menu_labels import new_style, open_row
from tools.walkthroughs.navigation import select_value

COLUMNS = (28, 29, 30)      # ISO AUTO SETTING > AUTO1, AUTO2, AUTO3
MIN_SHUTTER = tuple(ref(menu='ui_isoauto_setting_menu_node', key=2,
                        via=ref(menu='ui_isoauto_columns_menu_node', key=key)) for key in COLUMNS)
AUTO = 15
AUTO_MARKER = -32768
LIMIT = 0xb4                # ui_input_settings.slow_shutter_speed_limit
RECORD_STRIDE = 0x2458      # profile_resource_records (NOTES.md)
RECORD_LIMIT = 0x32         # Tv x 100, the converted limit
RECORDS = 2
# Stock MIN. SHUTTER SPEED rows, 1/500 first; row v is INPUT code 14 - v.
STOCK = (('1/500', 900), ('1/400', 867), ('1/320', 833), ('1/250', 800), ('1/200', 767), ('1/160', 733),
         ('1/125', 700), ('1/100', 660), ('1/80', 633), ('1/60', 600), ('1/40', 533),
         ('1/30', 500), ('1/15', 400), ('1/8', 300), ('1/4', 200))
FEATURE_KEY = 340


def converted(camera):
    base = camera.symbols['profile_resource_records']
    return [struct.unpack('<h', bytes(camera.board.read_memory(base + i * RECORD_STRIDE + RECORD_LIMIT, 2, 0)))[0]
            for i in range(RECORDS)]


def open_focal_iso_row(camera, item):
    stock = camera._menu_references().stock
    parent = stock.pointer(item.menu, item.via)
    destination = stock.row(parent, item.key)['child']
    assert destination
    camera.press('ok', navigation=True, capture=False)
    camera.wait_until(lambda: camera.menu_matches(destination), 'the ISO AUTO menu destination')


def select_iso_row(camera, item):
    if not new_style(camera):
        camera.select_menu_item(item)
        return
    # The arranged root uses several rows with the same numeric key as ISO.
    # Open the linked ISO popup by label, then select native keys within it.
    with camera._focalized_ui_navigation(capture=False):
        column = item.via or item
        open_row(camera, 'SHOOTING MENU', 'ISO')
        assert camera.menu()['pointer'] == camera.symbols[column.menu]
        select_value(camera, column.key)
        if item.via is not None:
            open_focal_iso_row(camera, column)
            select_value(camera, item.key)


def open_picker(camera, guide, column=0):
    item = MIN_SHUTTER[column]
    camera.return_to_shooting()
    with guide.step(t'Choose {item.path()}'):
        camera.shooting_menu()
        select_iso_row(camera, item)
    if new_style(camera):
        open_focal_iso_row(camera, item)
    else:
        camera.open_menu_item(item)
    menu = camera.menu()
    return [row['value'] for row in menu['raw_items']], menu['selected_item']['value']


def select_iso(camera, guide, column):
    """Stock applies MIN. SHUTTER SPEED only to the ISO AUTO setting in use."""
    item = ref(menu='ui_isoauto_columns_menu_node', key=COLUMNS[column])
    camera.return_to_shooting()
    with guide.step(t'Choose {item.path()}'):
        camera.shooting_menu()
        select_iso_row(camera, item)
    camera.press('menu')
    camera.return_to_shooting()


def choose(camera, guide, value, label, column=0):
    select_iso(camera, guide, column)
    open_picker(camera, guide, column)
    with guide.step(f'Choose {label}'):
        select_choice(camera, value)
    camera.press('menu')
    camera.return_to_shooting()


def active_limit(camera):
    return camera.word(camera.symbols['ui_input_settings'] + LIMIT)


def choose_auto(camera, guide, column):
    rows, _ = open_picker(camera, guide, column)
    assert rows == list(range(AUTO + 1)), rows
    choose(camera, guide, AUTO, 'AUTO', column)
    assert active_limit(camera) == AUTO, active_limit(camera)
    assert AUTO_MARKER in converted(camera), converted(camera)


@walkthrough('Choose MIN. SHUTTER SPEED AUTO')
def auto(camera, guide):
    choose_auto(camera, guide, 0)
    _, current = open_picker(camera, guide)
    with guide.step(t'{MIN_SHUTTER[0]}', 'AUTO sets the minimum shutter speed from the focal length of the lens.'):
        assert current == AUTO
    camera.return_to_shooting()


def other_column(camera, guide, column):
    """AUTO2 and AUTO3 keep their own value; AUTO1 stays AUTO."""
    _, before = open_picker(camera, guide, column)
    assert before != AUTO, before
    choose_auto(camera, guide, column)
    assert open_picker(camera, guide, 0)[1] == AUTO
    camera.return_to_shooting()


@walkthrough('Choose MIN. SHUTTER SPEED AUTO in AUTO2', start_from=auto)
def auto2(camera, guide):
    other_column(camera, guide, 1)


@walkthrough('Choose MIN. SHUTTER SPEED AUTO in AUTO3', start_from=auto)
def auto3(camera, guide):
    other_column(camera, guide, 2)


def stock_values(camera, guide, values):
    for value in values:
        label, tv100 = STOCK[value]
        choose(camera, guide, value, label)
        assert active_limit(camera) == 14 - value, (label, active_limit(camera))
        assert tv100 in converted(camera) and AUTO_MARKER not in converted(camera), (label, converted(camera))


@walkthrough('Choose MIN. SHUTTER SPEED 1/500 to 1/250 after AUTO', start_from=auto)
def stock_1(camera, guide):
    stock_values(camera, guide, range(0, 4))


@walkthrough('Choose MIN. SHUTTER SPEED 1/200 to 1/100 after AUTO', start_from=auto)
def stock_2(camera, guide):
    stock_values(camera, guide, range(4, 8))


@walkthrough('Choose MIN. SHUTTER SPEED 1/80 to 1/30 after AUTO', start_from=auto)
def stock_3(camera, guide):
    stock_values(camera, guide, range(8, 12))


@walkthrough('Choose MIN. SHUTTER SPEED 1/15 to 1/4 after AUTO', start_from=auto)
def stock_4(camera, guide):
    stock_values(camera, guide, range(12, 15))


@card_files({'FUJIMOD/SETTINGS.JSN': json.dumps({'mods': {'hidden': [FEATURE_KEY]}}).encode('ascii')})
@walkthrough('Hidden MIN. SHUTTER SPEED AUTO leaves the stock list')
def hidden(camera, guide):
    rows, _ = open_picker(camera, guide)
    with guide.step('MIN. SHUTTER SPEED lists 1/500 to 1/4 while the feature is hidden'):
        assert rows == list(range(AUTO)), rows
    camera.return_to_shooting()
