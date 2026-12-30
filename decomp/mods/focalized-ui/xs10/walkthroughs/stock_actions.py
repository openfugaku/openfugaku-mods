"""X-S10 3.11: SET UP rows whose MENU/OK runs an action of stock's, pressed in the Focal menu.

On a stock boot of the emulator (no mods, dial M, 2026-12-24):

- USER SETTING > SENSOR CLEANING opens a list: OK, WHEN SWITCHED ON, WHEN SWITCHED OFF. MENU/OK on OK closes the menu
  for the cleaning and the camera is back in the shooting screen. As a Focal page that row opened nothing.
- CONNECTION SETTING > RESET WIRELESS SETTING asks RESET WIRELESS SETTINGS TO DEFAULT?, with the cursor on CANCEL. On
  the Focal page MENU/OK on it did nothing.
- USER SETTING > AREA SETTING (2026-12-25) is a world map with DAYLIGHT SAVINGS below it. RIGHT stores the next area
  at once (the byte at AREA_BYTES + 2, 0 -> 1), LEFT the one before, DISP/BACK puts the area back and MENU/OK keeps
  it. On the Focal page the area was a list of 38 rows without a readable name, and MENU/OK on any of them was
  refused: nothing was stored.

- USER SETTING > RESET (2026-12-25): stock's row shows no value, only the arrow. Its list holds four commands, and each
  asks first, on CANCEL. The Focal row read STILL MENU RESET.
- USER SETTING > MY MENU SETTING of the movie menu (2026-12-26): ADD ITEMS stores the chosen item (the first at
  MOVIE_ITEMS, 89 -> 161 for SHOOTING MODE), and RANK ITEMS opens the list of the items. On the Focal page MENU/OK on
  RANK ITEMS did nothing once an item had been added in the same session, and REMOVE ITEMS, opened a second time,
  asked CANCEL or REMOVE without an item and removed nothing.
- The MY MENU tab (2026-12-26): after the items IMAGE SIZE and IMAGE QUALITY are added the tab lists them, and after one
  is removed it lists the other. The Focal page's tab listed the items stock's menu had held when it was last opened,
  so a removed item stayed.
- CONNECTION SETTING > PRINTER SETTING > PRINTER CONNECTION SETTING (2026-12-26) lists Wi-Fi CONNECTION and Bluetooth
  CONNECTION over a text that says which instax printers take which. Bluetooth CONNECTION opens PAIRING REGISTRATION,
  DELETE PAIRING REG. and PAIRING INFORMATION. The Focal page had no text, and MENU/OK on Bluetooth CONNECTION did
  nothing. The guide starts no pairing: the emulator has no Bluetooth hardware.

The six settings are in FOCAL_XT3_MENU_STOCK_LISTS. These guides answer no reset with OK;
`answer_reset` is for the guides of film-sims and movie-film that do."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xs10_311 import focal_nav as nav
from tools.walkthroughs.fixtures import movie_recording_inputs

from . import _handoff as handoff
from .stock_handoff import leave_stock, stock_setting, stock_shows

SENSOR_CLEANING = 0x271                 # UI_SETP_DUST_REDUCTION
RESET_CATEGORY = 0x137                  # UI_SETP_RESET_CATEGORY
AREA_SETTING = 0x118                    # UI_SETP_TIMEZONE_HOME
MOVIE_ITEMS_ADD = 0x3a4                 # the setting of stock's ADD ITEMS list for the movie MY MENU
MOVIE_MY_MENU = 0x393                   # UI_SETP_MYMENU_MOVIE
STILL_ITEMS_ADD = 0x394                 # the same two settings of the still MY MENU
STILL_MY_MENU = 0x392                   # UI_SETP_MYMENU
REMOVE_QUESTION = 0x391                 # CANCEL and REMOVE of one item
STILL_ITEMS = 0x01b60504 + 0x260        # the still MY MENU's items in stock's live settings bank, a byte each
INSTAX_CONNECTION = 0x253               # UI_SETP_INSTAX_CONNECT_SETTING
INSTAX_PAIRING = 0x262                  # UI_SETP_INSTAX_PAIRING
MOVIE_ITEMS = 0x01b60504 + 0x270        # the movie MY MENU's items in the same bank
AREA_BYTES = 0x01b60504 + 0xd94         # the home area in stock's live settings bank: what LEFT and RIGHT change
RESETS = 'STILL MENU RESET', 'MOVIE MENU RESET', 'SET-UP RESET', 'INITIALIZE'      # the rows of stock's RESET list
PROMPT_FRAME = (225, 130, 20)           # stock's frame around a question, read from its picture
PROMPT_POINTS = (74, 100), (300, 60), (665, 100)
PROMPT_LOWER_EDGES = (300, 196), (300, 240)     # a question of one line, and of two (INITIALIZE)


def _to_row(camera, group, row):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, 'SET UP'))
    nav.enter_group(camera, group)
    nav.goto_row(camera, row)


def _to_my_menu_setting(camera, which, row):
    """The focus on `row` of a MY MENU SETTING page: the still menu's (0) or the movie menu's (1)."""
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, 'SET UP'))
    nav.enter_group(camera, 'USER SETTING')
    rows = [index for index, label in enumerate(nav.row_labels(camera)) if label.endswith('MY MENU SETTING')]
    assert len(rows) == 2, nav.row_labels(camera)
    nav.goto_index(camera, rows[which])
    depth = nav.state(camera).depth
    camera.press('menu_ok', until=lambda: nav.state(camera).depth == depth + 1, description='MY MENU SETTING')
    nav.goto_row(camera, row)


def _question(camera):
    """Stock's question is on the LCD: its frame is where a stock boot draws it."""
    def framed(x, y):
        return camera.pixels((x, y, x + 1, y + 1))[0][:3] == PROMPT_FRAME
    return all(framed(*point) for point in PROMPT_POINTS) and any(framed(*point) for point in PROMPT_LOWER_EDGES)


def ask_reset(camera, name):
    """USER SETTING > RESET from the Focal menu and stock's command `name`: its question, with the cursor on CANCEL."""
    _to_row(camera, 'USER SETTING', 'RESET')
    handoff.press_ok(camera, lambda: stock_shows(camera, RESET_CATEGORY), "stock's RESET list")
    for row in range(1, RESETS.index(name) + 1):
        camera.press('down', until=lambda: camera._menu_place()[1] == row, description=f'row {row} of the RESET list')
    camera.press('menu_ok', until=lambda: _question(camera), description="stock's question")


def cancel_reset(camera):
    camera.press('menu_ok', until=lambda: not _question(camera), description='CANCEL')


def answer_reset(camera, guide, name):
    """Stock's reset `name`, its question answered with OK."""
    ask_reset(camera, name)
    camera.press('up', until=False, description='OK in place of CANCEL')
    with guide.step(f'{name}: OK in the question'):
        pass
    camera.press('menu_ok', until=lambda: not _question(camera), description='OK')


@walkthrough('Start SENSOR CLEANING from the Focal menu on the X-S10', role='test')
def sensor_cleaning(camera, guide):
    camera.set_mode_dial('M')
    _to_row(camera, 'USER SETTING', 'SENSOR CLEANING')
    handoff.press_ok(camera, lambda: stock_shows(camera, SENSOR_CLEANING), "stock's SENSOR CLEANING list")
    with guide.step("MENU/OK on SENSOR CLEANING: stock's list, on OK"):
        assert camera._menu_place()[1] == 0, camera._menu_place()
    camera.press('menu_ok', until=lambda: not camera.menu_open(), description='the menu to close for the cleaning')
    camera.wait_until(lambda: camera.mode() == camera.catalog.modes['record'], 'the shooting screen')
    with guide.step('MENU/OK on OK: the shooting screen again'):
        pass
    _to_row(camera, 'USER SETTING', 'SENSOR CLEANING')
    nav.close_page(camera)
    assert camera.focal_health().error == 0, camera.focal_health()


@walkthrough("RESET WIRELESS SETTING in the Focal menu asks stock's question on the X-S10", role='test')
def reset_wireless(camera, guide):
    camera.set_mode_dial('M')
    _to_row(camera, 'CONNECTION SETTING', 'RESET WIRELESS SETTING')
    handoff.press_ok(camera, lambda: not nav.page_open(camera) and not handoff.active(camera) and _question(camera),
                     "stock's RESET WIRELESS SETTINGS TO DEFAULT?")
    with guide.step('MENU/OK on RESET WIRELESS SETTING: RESET WIRELESS SETTINGS TO DEFAULT?'):
        pass
    camera.press('menu_ok', until=lambda: not _question(camera), description='CANCEL')
    leave_stock(camera)


@walkthrough('Set the home area from the Focal menu on the X-S10', role='test')
def area_setting(camera, guide):
    def area():
        return camera.read(AREA_BYTES, 3)

    def open_map():
        nav.open_page(camera)
        nav.rail_to(camera, nav.tab_index(camera, 'SET UP'))
        nav.enter_group(camera, 'USER SETTING')
        rows = [label for label in nav.row_labels(camera) if label.endswith('AREA SETTING')]
        assert len(rows) == 1, nav.row_labels(camera)
        nav.goto_row(camera, rows[0])
        handoff.press_ok(camera, lambda: stock_shows(camera, AREA_SETTING), "stock's AREA SETTING map")

    camera.set_mode_dial('M')
    opening = area()
    open_map()
    with guide.step("MENU/OK on AREA SETTING: stock's world map"):
        assert area() == opening, (opening, area())
    camera.press('right', until=lambda: area() != opening, description='the next area to be stored')
    east = area()
    with guide.step('RIGHT: the next area'):
        assert east == opening[:2] + bytes([opening[2] + 1]), (opening, east)
    camera.press('back', until=lambda: area() == opening, description='the opening area again')
    leave_stock(camera)
    open_map()
    camera.press('right', until=lambda: area() == east, description='the next area to be stored')
    camera.press('menu_ok', until=lambda: stock_setting(camera) != AREA_SETTING, description='the map to close')
    leave_stock(camera)
    with guide.step('MENU/OK keeps the area'):
        assert area() == east, (east, area())
    open_map()
    camera.press('left', until=lambda: area() == opening, description='the opening area')
    camera.press('menu_ok', until=lambda: stock_setting(camera) != AREA_SETTING, description='the map to close')
    leave_stock(camera)
    assert area() == opening, (opening, area())


@walkthrough("RESET in the Focal menu: a row without a value and stock's question on the X-S10", role='test')
def reset(camera, guide):
    camera.set_mode_dial('M')
    _to_row(camera, 'USER SETTING', 'RESET')
    values = nav.row_values(camera, ['SOUND & FLASH', 'RESET'])
    with guide.step('USER SETTING > RESET: no value, as in the stock menu'):
        assert values == {'SOUND & FLASH': 'ON', 'RESET': ''}, values
    handoff.press_ok(camera, lambda: stock_shows(camera, RESET_CATEGORY), "stock's RESET list")
    camera.press('menu_ok', until=lambda: _question(camera), description="stock's question")
    with guide.step('MENU/OK on STILL MENU RESET: RESET STILL MENU OK?'):
        pass
    camera.press('menu_ok', until=lambda: not _question(camera), description='CANCEL')
    leave_stock(camera)


@walkthrough('Rank and remove the items of the movie MY MENU from the Focal menu on the X-S10', role='test')
def movie_my_menu(camera, guide):
    camera.set_mode_dial('M')
    none = camera.read(MOVIE_ITEMS, 1)
    _to_my_menu_setting(camera, 1, 'ADD ITEMS')
    handoff.press_ok(camera, lambda: stock_shows(camera, MOVIE_ITEMS_ADD), "stock's ADD ITEMS list")
    camera.press('menu_ok', until=lambda: stock_setting(camera) == MOVIE_MY_MENU, description='SELECT ITEM LOCATION')
    camera.press('menu_ok', until=lambda: camera.read(MOVIE_ITEMS, 1) != none, description='the item to be stored')
    leave_stock(camera)
    for row in ('RANK ITEMS', 'REMOVE ITEMS', 'REMOVE ITEMS'):      # stock names the rows at the first draw of a list
        _to_my_menu_setting(camera, 1, row)
        handoff.press_ok(camera, lambda: stock_shows(camera, MOVIE_MY_MENU), "stock's list of the items")
        with guide.step(f"MENU/OK on {row}: stock's list of the items"):
            pass
        leave_stock(camera)


def _tab_follows_items(camera, guide, which, first_item, add_items, my_menu, names):
    """Add two items to a MY MENU, remove the first, and read the Focal menu's MY MENU tab after each.

    `which`, `first_item`, `add_items` and `my_menu` name the still or the movie menu's page, stored items and settings;
    `names` are the first two rows of stock's ADD ITEMS list there."""
    def shows(expected, text):
        nav.open_page(camera)
        nav.rail_to(camera, nav.tab_index(camera, 'MY MENU'))
        assert nav.row_labels(camera) == expected, nav.row_labels(camera)
        with guide.step(text):
            pass
        nav.close_page(camera)

    def items():
        return camera.read(first_item, 3)

    empty = items()[0]
    _to_my_menu_setting(camera, which, 'ADD ITEMS')
    handoff.press_ok(camera, lambda: stock_shows(camera, add_items), "stock's ADD ITEMS list")
    for index in range(2):
        if index:
            camera.press('down', until=False, description='the next item')
        camera.press('menu_ok', until=lambda: stock_setting(camera) == my_menu, description='SELECT ITEM LOCATION')
        camera.press('menu_ok', until=lambda: items()[index] != empty, description='the item to be stored')
        camera.wait_until(lambda: stock_setting(camera) == add_items, "stock's ADD ITEMS list again")
    leave_stock(camera)
    second = items()[1]
    shows(list(names), 'The MY MENU tab lists the two items just added')
    _to_my_menu_setting(camera, which, 'REMOVE ITEMS')
    handoff.press_ok(camera, lambda: stock_shows(camera, my_menu), "stock's list of the items")
    camera.press('menu_ok', until=lambda: stock_setting(camera) == REMOVE_QUESTION, description=names[0])
    camera.press('down', until=False, description='REMOVE')
    camera.press('menu_ok', until=lambda: items() == bytes((second, empty, empty)), description='the item to be removed')
    leave_stock(camera)
    shows([names[1]], 'The MY MENU tab without the removed item')


@walkthrough('See the MY MENU tab follow its items in the Focal menu on the X-S10', role='test')
def my_menu_tab(camera, guide):
    camera.set_mode_dial('M')
    _tab_follows_items(camera, guide, 0, STILL_ITEMS, STILL_ITEMS_ADD, STILL_MY_MENU, ('IMAGE SIZE', 'IMAGE QUALITY'))


@movie_recording_inputs
@walkthrough("See the movie menu's MY MENU tab follow its items in the Focal menu on the X-S10", role='test')
def movie_my_menu_tab(camera, guide):
    camera.set_mode_dial('F')
    _tab_follows_items(camera, guide, 1, MOVIE_ITEMS, MOVIE_ITEMS_ADD, MOVIE_MY_MENU, ('SHOOTING MODE', 'MOVIE MODE'))


@walkthrough("Open the instax printer's Bluetooth page from the Focal menu on the X-S10", role='test')
def instax_bluetooth(camera, guide):
    camera.set_mode_dial('M')
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, 'SET UP'))
    nav.enter_group(camera, 'CONNECTION SETTING')
    nav.enter_group(camera, 'PRINTER SETTING')
    rows = [label for label in nav.row_labels(camera) if label.endswith('PRINTER CONNECTION SETTING')]   # after an icon
    assert len(rows) == 1, nav.row_labels(camera)
    nav.goto_row(camera, rows[0])
    handoff.press_ok(camera, lambda: stock_shows(camera, INSTAX_CONNECTION), "stock's PRINTER CONNECTION SETTING")
    with guide.step("MENU/OK on PRINTER CONNECTION SETTING: stock's page, with its text on the printers"):
        pass
    camera.press('down', until=False, description='Bluetooth CONNECTION')
    camera.press('menu_ok', until=lambda: stock_setting(camera) == INSTAX_PAIRING, description='Bluetooth CONNECTION')
    with guide.step('MENU/OK on Bluetooth CONNECTION: the pairing page'):
        pass
    leave_stock(camera)
