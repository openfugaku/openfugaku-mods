"""SHOOTING MENU rows in the X100VI order: the live row table follows order.c,
RECIPES sits directly under FILM SIMULATION, every tab is shown, and the moved
image rows still open their choices."""
import struct

from emulator.viewer.menu_rows import row_statuses
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.per_theme import for_each_theme, in_stock_style
from tools.walkthroughs.target import stock_setting_row

NOISE_REDUCTION = stock_setting_row('ui_shooting_menu_node', 'UI_SETP_NR').key


def mod_keys(camera):
    """SHOOTING MENU rows that this build's mods own or replace; the stock-row
    resolver names them by item, not by stock key."""
    node = camera.symbols['ui_shooting_menu_node']
    return {item['key'] for item in camera.inventory.items.values() if item.get('parent') == node}


FUJIMOD = 'fujimod_page_item'
# The former top-level keys of MF SNAP FOCUS, FILM EDITOR and SHAPE & ASPECT,
# which now open from the FUJIMOD page.
PAGE_TOOLS = {0x100, 0x110, 0x160}
# The FILM EFFECTS page's rows, by record. They are children of the page,
# never rows of the SHOOTING MENU.
EFFECT_ROWS = ('halation_item', 'light_leaks_item', 'borders_item', 'negative_item', 'date_stamp_item')
COLOR_CHROME = 'color_chrome_item'
CHROME_ROWS = ('color_chrome_effect_item', 'color_chrome_blue_item')   # COLOR CHROME EFFECT, FX BLUE
GRAIN_EFFECT = 'film_grain_effect_item'
# RECIPES takes EDIT/SAVE CUSTOM SETTING's slot and hides SELECT CUSTOM SETTING.
FILM_SIMULATION, RECIPES = 0x16, 0x69
# order.c's rows under FILM SIMULATION, before RECIPES.
FILM_ROWS = ('monochromatic_color_item', 'film_editor_item')


def inventory(camera):
    return {item['name']: item for item in camera.inventory.items.values()}


def record_key(camera, name):
    """A declared row's key on the SHOOTING MENU, or None in a build without it."""
    item = inventory(camera).get(name)
    return item['key'] if item else None


def declared_order(camera):
    # Read the linked declaration, after its selected compile-time branches.
    # Parsing source text counts both MORE and LONG NR conditional entries.
    image = camera.inventory
    count = image.word(camera.symbols['x70_menu_shooting_order_count'])
    assert 0 < count <= 512, ('Invalid linked shooting order count', count)
    values = list(struct.unpack('<' + 'i' * count, image.read(
        camera.symbols['x70_menu_shooting_order'], count * 4)))
    assert len(set(values)) == count, ('Duplicate linked shooting order key', values)
    return values


def expected(camera, keys):
    listed = [key for key in declared_order(camera) if key in keys]
    return listed + [key for key in keys if key not in listed]


@in_stock_style
@walkthrough('SHOOTING MENU in the X100VI order', role='test')
def shooting_order(camera, guide):
    nr = ref(menu='ui_shooting_menu_node', key=NOISE_REDUCTION)
    camera.select_menu_item(nr)
    menu = camera.menu()
    keys = [row['value'] for row in menu['raw_items']]
    guide.report['shooting_rows'] = [hex(key) for key in keys]
    assert keys == expected(camera, keys), ('Row order differs from order.c',
                                    [hex(k) for k in keys], [hex(k) for k in expected(camera, keys)])
    owned = mod_keys(camera)
    recipes = RECIPES in owned
    statuses = row_statuses(menu)
    # Row status is stock availability: 0 shown, 2 shown greyed, 3 hidden
    # (the hidden EDIT/SAVE, AE/AF-LOCK BUTTON and SCENE POSITION slots).
    visible = [key for key in keys if statuses[key] != 3]
    guide.report['row_statuses'] = {hex(key): statuses[key] for key in keys}
    if recipes:
        page1 = [key for key in (0x3b, record_key(camera, 'shape_item'), 0x3d, record_key(camera, 'matte_item'),
                                 FILM_SIMULATION, *(record_key(camera, name) for name in FILM_ROWS), RECIPES,
                                 record_key(camera, GRAIN_EFFECT), record_key(camera, 'film_effects_item'),
                                 record_key(camera, FUJIMOD)) if key in visible]
        assert visible[:len(page1)] == page1, ('Page 1 is IMAGE SIZE, SHAPE & ASPECT, IMAGE QUALITY, MATTE, '
                                               'FILM SIMULATION, MONOCHROMATIC COLOR, FILM EDITOR, RECIPES, '
                                               'GRAIN EFFECT, FILM EFFECTS, FUJIMOD', [hex(k) for k in visible])
    node = camera.symbols['ui_shooting_menu_node']
    rows = inventory(camera)
    chrome = [rows[name]['key'] for name in CHROME_ROWS if rows.get(name, {}).get('parent') == node]
    if chrome:
        # FM_COLOR_CHROME_ROWS: the X100VI's two rows right after GRAIN EFFECT.
        at = keys.index(record_key(camera, GRAIN_EFFECT))
        assert keys[at + 1:at + 3] == chrome, 'COLOR CHROME EFFECT and FX BLUE follow GRAIN EFFECT'
    if COLOR_CHROME in rows and 0x180 in keys:
        page = rows[COLOR_CHROME]['key']
        assert keys.index(page) == keys.index(0x180) + 1, 'COLOR CHROME follows D RANGE PRIORITY'
        assert keys.index(0x1d) == keys.index(page) + 1, 'TONE CURVE follows COLOR CHROME'
    per = menu['rows_per_page']
    guide.report['mod_rows'] = sorted(hex(key) for key in owned)
    guide.report['visible_rows'] = len(visible)
    assert not PAGE_TOOLS & set(keys), 'FUJIMOD page tools remain SHOOTING MENU rows'
    rows = inventory(camera)
    assert not any(rows[name].get('parent') == camera.symbols['ui_shooting_menu_node']
                   for name in EFFECT_ROWS if name in rows), 'FILM EFFECTS page rows remain SHOOTING MENU rows'
    if recipes:
        between = [record_key(camera, name) for name in FILM_ROWS if record_key(camera, name) in visible]
        at = visible.index(FILM_SIMULATION) + 1
        assert visible[at:visible.index(RECIPES)] == between, \
            'RECIPES is not the row under FILM SIMULATION and its film rows'
    for start in range(0, len(visible), per):
        # Greyed rows (status 2) are shown but cannot be selected.
        stock = [key for key in visible[start:start + per] if key not in owned and statuses[key] < 2]
        if not stock:
            continue
        with guide.step(f'SHOOTING MENU tab {start // per + 1}'):
            camera.select_menu_item(ref(menu='ui_shooting_menu_node', key=stock[0]))
    # The moved stock image rows keep their own choices.
    for key in (0x3b, 0x3d, 0x16, 0x1f, 0x18):
        if key not in visible:
            continue
        row = ref(menu='ui_shooting_menu_node', key=key)
        with guide.step(t'Open {row.path()}'):
            camera.select_menu_item(row)
            camera.open_menu_item(row)
            assert camera.menu_is_open()
        camera.press('menu')


for_each_theme(shooting_order)
