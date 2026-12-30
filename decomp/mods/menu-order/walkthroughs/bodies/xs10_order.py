"""X-S10 3.11: the I.Q. list in the X100VI's IMAGE QUALITY order, on the Focal page.

menu-order/xpp order.c gives lib/menu's I.Q. list its stock rows in the X100VI order, with their resource records,
through lib/menu's stock order hook (`xpp_menu_stock_order`). The X-S10 has one custom settings row, EDIT/SAVE
CUSTOM SETTING (`custom_menu_table`, UI_SETP_CUSTOM_MENU; the mode dial selects C1..C4). It moves under FILM
SIMULATION and its MONOCHROMATIC COLOR row, where the X100VI has RECIPES. Every other stock row keeps the row it
follows.

With focalized-ui linked, MENU/OK opens the Focal page. Its I.Q. tab lists the table that the stock key list names
for the tab's key (0x5e). That is the list lib/menu builds, so the tab shows menu-order's order, with the mods' rows
among the stock ones. The guide reads that table's rows from RAM and checks:
- the stock rows' order;
- that each stock row kept its child table and caption record;
- that the page lists every row of the table;
- the caption the page draws at each stock row's place, for every row it walks past.

It then opens EDIT/SAVE CUSTOM SETTING, which moved, and MOUNT ADAPTOR SETTING, which followed it in stock and stays
last. For each, it checks the row's place and that MENU/OK opens the row's own page table. A table whose setting the
target hands to stock (FOCAL_XT3_STOCK_CUSTOM_MENU_PROPERTY, FOCAL_XT3_MENU_STOCK_LISTS) opens as stock's own page:
stock's menu shows that table, and BACK opens the page again on the same row. Any other opens as a Focal group: it
lists the table's rows by their captions, and BACK returns to the same row of the page.
"""
import struct

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xs10_311 import focal_nav as nav
from emulator.viewer.xt4_212.stock_menu import StockMenu

# Stock I.Q. rows (recmenu_image_rows 0x0153d770: key, child table), in the order menu-order gives them.
IMAGE_SIZE, CUSTOM_SETTING, MOUNT_ADAPTOR = 0x64, 0x89, 0x11
EXPECTED = (
    (IMAGE_SIZE, 'IMAGE SIZE'), (0x66, 'IMAGE QUALITY'), (0x116, 'RAW RECORDING'), (0x24, 'FILM SIMULATION'),
    (0x26, 'MONOCHROMATIC COLOR'), (CUSTOM_SETTING, 'EDIT/SAVE CUSTOM SETTING'), (0x117, 'GRAIN EFFECT'),
    (0x118, 'COLOR CHROME EFFECT'), (0x119, 'COLOR CHROME FX BLUE'), (0x35, 'WHITE BALANCE'),
    (0x28, 'DYNAMIC RANGE'), (0x2a, 'D RANGE PRIORITY'), (0x2f, 'TONE CURVE'), (0x4, 'COLOR'), (0x2d, 'SHARPNESS'),
    (0x37, 'HIGH ISO NR'), (0x39, 'CLARITY'), (0x86, 'LONG EXPOSURE NR'), (0x87, 'LENS MODULATION OPTIMIZER'),
    (0x85, 'COLOR SPACE'), (0x11b, 'PIXEL MAPPING'), (MOUNT_ADAPTOR, 'MOUNT ADAPTOR SETTING'),
)
CAPTIONS = dict(EXPECTED)
# The row menu-order moves (EDIT/SAVE CUSTOM SETTING, target symbol custom_menu_table: five actions) and the row that
# followed it in stock and stays last (MOUNT ADAPTOR SETTING: six lens slots): page table, row keys, captions.
PAGES = ((CUSTOM_SETTING, 0x01537d10, [0, 1, 2, 3, 4],
          ['SAVE CURRENT SETTINGS', 'EDIT/CHECK SETTING', 'AUTO UPDATE SETTING', 'EDIT CUSTOM NAME', 'RESET']),
         (MOUNT_ADAPTOR, 0x0178f158, [0, 1, 2, 3, 4, 5], [f'LENS {n}' for n in range(1, 7)]))
RECMENU_IMAGE_ROWS, RECMENU_IMAGE_RESOURCES = 0x0153d770, 0x0153d828
# The I.Q. tab's table key (FOCALIZED_XT3_FIRST_TAB_KEY on the X-S10).
IQ_TABLE_KEY = 0x5e
# Stock rows another mod of the release hides (lib/menu XPP_MENU_ROW_HIDE): tone-curve shows its own TONE CURVE row
# in place of the stock one. A hidden row is left out of the order;
# every other stock row must be listed.
HIDDEN = {0x2f: 'tone-curve'}
ROW_END = 0x7ffffffe
PRIVATE_USE = ''.join(chr(c) for c in range(0xe000, 0xf900))


def _stock_rows(camera):
    """{key: (child, resource words)} of the firmware's own I.Q. rows, read from the stock tables."""
    rows = {}
    for index in range(64):
        key, child = camera.u32(RECMENU_IMAGE_ROWS + 8 * index), camera.u32(RECMENU_IMAGE_ROWS + 8 * index + 4)
        if key == ROW_END:
            return rows
        words = [camera.u32(RECMENU_IMAGE_RESOURCES + 0x30 * index + 4 * word) for word in range(12)]
        rows[key] = (child, words)
    raise ValueError('recmenu_image_rows has no end row')


def _key_table(camera, key):
    """The table the stock key list names for `key` (the target's menu_layout key list: u16 key, table pointer)."""
    layout = camera.target['menu_layout']['key_list']
    address, stride = int(layout['address'], 16), layout['stride']
    for index in range(512):
        entry, table = struct.unpack('<HxxI', camera.read(address + stride * index, 8))
        if not table:
            break
        if entry == key:
            return table
    raise AssertionError(f'the stock key list names no table for key {key:#x}')


def _stock_runs(camera, table):
    """Whether the target names the setting of the page table `table` as one whose list stock runs itself."""
    defines = camera.target['defines']
    named = [defines.get('FOCAL_XT3_STOCK_CUSTOM_MENU_PROPERTY', '0'), *defines.get('FOCAL_XT3_MENU_STOCK_LISTS', [])]
    return struct.unpack('<H', camera.read(table + 4, 2))[0] in {int(value, 16) for value in named}


def _stock_page(camera, guide, title, table, row):
    """MENU/OK on the focused row opens stock's own page `table`; BACK returns to row `row` of the Focal page."""
    menu = StockMenu(camera)
    with guide.step(f"MENU/OK opens stock's own page of {title}"):
        camera.press('menu_ok', until=lambda: not nav.page_open(camera) and camera.menu_open()
                     and menu.node() == table, description=f"stock's own page of {title}")
    camera.press('back', until=lambda: nav.page_open(camera), description="Fujimod's menu again")
    assert (nav.state(camera).row, nav.focused(camera)[0]) == (row, title), (nav.state(camera).row, nav.focused(camera))


def _open_iq(camera):
    nav.open_page(camera)
    if nav.state(camera).tab:
        nav.rail_to(camera, 0)              # I.Q. is the first tab


def _title(camera):
    """The page title without its leading icon glyphs."""
    text = bytes(nav.state(camera).title).split(b'\0')[0].decode('utf-8', 'replace')
    return text.lstrip(PRIVATE_USE).strip()


def _check_window(camera, keys, seen):
    """Every stock row the page lists in its window shows the stock caption at that row's place in the table."""
    current = nav.state(camera)
    for offset, (caption, _) in enumerate(nav.window(camera)):
        index = current.top + offset
        if index < len(keys) and keys[index] in CAPTIONS:
            assert caption == CAPTIONS[keys[index]], (index, hex(keys[index]), caption)
            seen.add(keys[index])


def _walk_to(camera, index, keys, seen):
    """Move the focus one row at a time to row `index`, checking the stock captions of every window on the way."""
    _check_window(camera, keys, seen)
    while nav.state(camera).row != index:
        nav.goto_index(camera, nav.state(camera).row + (1 if index > nav.state(camera).row else -1))
        _check_window(camera, keys, seen)


@walkthrough('I.Q. rows in the X100VI order on the X-S10', role='test')
def image_quality_order(camera, guide):
    stock = _stock_rows(camera)
    assert set(stock) == set(CAPTIONS), sorted(stock)
    assert camera.mod_value('menu_order_applied') == len(EXPECTED), camera.mod_value('menu_order_applied')
    _open_iq(camera)
    seen = set()
    with guide.step('Open the I.Q. list'):
        assert _title(camera) == 'IMAGE QUALITY SETTING', _title(camera)
        rows = camera.menu_table(_key_table(camera, IQ_TABLE_KEY))
        keys = [row['key'] for row in rows]
        assert nav.state(camera).rows == len(rows), (nav.state(camera).rows, len(rows))
        order = [key for key in keys if key in stock]
        missing = set(CAPTIONS) - set(order)
        assert missing <= set(HIDDEN), [hex(key) for key in sorted(missing)]
        expected = [key for key, _ in EXPECTED if key in order]
        assert order == expected, ([hex(key) for key in order], [CAPTIONS[key] for key in expected])
        for row in rows:
            if row['key'] in stock:
                child, words = stock[row['key']]
                assert (row['child'], row['words']) == (child, words), (hex(row['key']), 'kept its child and caption')
        _check_window(camera, keys, seen)
    for key, table, page_keys, captions in PAGES:
        title, index = CAPTIONS[key], keys.index(key)
        with guide.step(f'Move to {title}'):
            _walk_to(camera, index, keys, seen)
            assert nav.focused(camera)[0] == title, (title, nav.focused(camera))
            assert rows[index]['child'] == table, (title, hex(rows[index]['child']))
            assert [row['key'] for row in camera.menu_table(table)] == page_keys, title
        if _stock_runs(camera, table):
            _stock_page(camera, guide, title, table, index)
            continue
        with guide.step(f'MENU/OK opens the group {title}'):
            nav.enter_group(camera, title)
            assert _title(camera) == title, (title, _title(camera))
            assert nav.state(camera).rows == len(page_keys), (title, nav.state(camera).rows)
            assert [caption for caption, _ in nav.window(camera)] == captions, (title, nav.window(camera))
            nav.leave_group(camera)
            assert nav.state(camera).row == index, (title, nav.state(camera).row, index)
    # Rows the walk passed: every listed stock row from IMAGE SIZE to MOUNT ADAPTOR SETTING showed its caption.
    assert seen == set(order), sorted(hex(key) for key in set(order) - seen)
    nav.close_page(camera)
    assert camera.focal_health().error == 0
