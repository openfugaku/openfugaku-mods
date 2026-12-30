"""Change the X-T3 5.11 shooting settings through the stock menus, with keys and the rear command dial.

`python -m tools.sd_boot.xp4_settings_watch record-stock` runs this on unmodified firmware and records each byte
the firmware stores in its settings. Rows are found in the table the menu has open and the cursor is read back
after every key, because it skips rows that are grayed out. Only guest reads: nothing here writes a value."""
import struct

ROW_END = (0x7ffffffe, 0x7fffffff)
PROPERTY, ROWS, CURSOR = 4, 0x14, 8          # struct menu_table's property and rows; the menu node's cursor row
MOST_ROWS = 80

# Properties that rows of the IMAGE QUALITY SETTING tab and of a CUSTOM page open, and two row keys.
WHITE_BALANCE, EDIT_CUSTOM, COLOR_CHROME = 0x28e, 0x2e, 0x32
DYNAMIC_RANGE, NOISE_REDUCTION = 0x30d, 0x292
KELVIN_KEY, SAVE_CURRENT_KEY = 4, 0

# SET UP: two rows of the tab, and properties their pages' rows open.
SCREEN_SET_UP, SAVE_DATA = 2, 5
KEYBOARD_TOP_KEYS = 5
FRAMING_GUIDELINE, COPYRIGHT, AUTHOR = 0x1b1, 0x36b, 0x36f

# White balance rows and the presses on their shift grid.
SHIFTS = ((0, (('left', 3), ('right', 9), ('down', 9))),
          (5, (('left', 3), ('right', 7), ('up', 1), ('down', 6))),
          (7, (('left', 4), ('up', 7))))

# Tab positions: UP on a tab's first row opens the previous tab on its last row, and SET UP is the last tab.
BUTTON_DIAL_ROW = 3                           # the row of SET UP's first page that opens BUTTON/DIAL SETTING
SMALL_PICKER = 8                              # pickers up to this many choices are walked completely
MOST_DEPTH = 2                                # pages of pickers below a page that exercise_page opens (FLASH's pages
                                              # list one another)
SHOOTING_TABS_BACK = 4                        # SET UP, MOVIE, FLASH, SHOOTING
FLASH_TABS_BACK = 3                           # tabs from I.Q. back to FLASH: SET UP, MOVIE, FLASH
MOVIE_TABS_BACK = 2
MOST_IGNORED_KEYS = 4                         # presses in a row the firmware may ignore; two were seen

QUICK_COLUMNS = 4
# Q menu tiles (row, column) and the dial steps that pass all their values.
QUICK_TILES = (('DYNAMIC RANGE', 0, 2, 4), ('NOISE REDUCTION', 1, 0, 9), ('IMAGE SIZE', 1, 1, 3),
               ('IMAGE QUALITY', 1, 2, 5), ('FILM SIMULATION', 1, 3, 17), ('HIGHLIGHT TONE', 2, 0, 7),
               ('SHADOW TONE', 2, 1, 7), ('COLOR', 2, 2, 9), ('SHARPNESS', 2, 3, 9))


class StockMenu:
    def __init__(self, camera):
        self.camera = camera
        self.shooting = camera.stock_state()
        self.node = camera.stock_address('menu_node')

    def _table(self):
        table = self.camera.u32(self.node)
        assert table, 'no stock menu is open'
        return table

    def cursor(self):
        return self.camera.u32(self.node + CURSOR)

    def rows(self):
        """(row key, property of the page the row opens or None) of the open table."""
        address, found = self.camera.u32(self._table() + ROWS), []
        for index in range(MOST_ROWS):
            key, child = struct.unpack('<II', self.camera.read(address + 8 * index, 8))
            if key in ROW_END:
                return found
            found.append((key, struct.unpack('<H', self.camera.read(child + PROPERTY, 2))[0] if child else None))
        raise AssertionError('the open menu table has no end')

    def press(self, *controls):
        for control in controls:
            self.camera.press(control, until=False)

    def to_index(self, index):
        """Move the cursor to row `index`. From the first row UP opens the previous tab, so it never wraps."""
        for _ in range(MOST_ROWS):
            ahead = index - self.cursor()
            if not ahead:
                return
            self.press('down' if ahead > 0 else 'up')
        raise AssertionError(f'the cursor did not reach row {index}')

    def open_row(self, *, opens=None, key=None):
        """OK on the row that opens property `opens`, or that has the row key `key`."""
        column, wanted = (0, key) if opens is None else (1, opens)
        self.to_index([row[column] for row in self.rows()].index(wanted))
        self.press('menu_ok')

    def leave_custom(self):
        """BACK from an edited CUSTOM page and OK: its question SET OK? starts on CANCEL."""
        page = self._table()
        self.press('back', 'up', 'menu_ok')
        assert self._table() != page, self.camera.state()

    def leave(self):
        """BACK until the menu closes. Assigned buttons and dials change what the shooting screen shows."""
        for _ in range(8):
            if not self.camera.menu_open():
                return
            self.press('back')
        raise AssertionError(self.camera.state())

    def close(self):
        """BACK to the shooting screen, where the same button opens DRIVE."""
        for _ in range(8):
            if not self.camera.menu_open():
                break
            self.press('back')
        self.camera.wait_until(lambda: self.camera.stock_state() == self.shooting, 'the shooting screen')


def quick_menu(menu):
    """Turn the dial through all values of every shooting setting in the Q menu."""
    menu.camera.press('quick', until=None)
    row, column = divmod(menu.cursor(), QUICK_COLUMNS)  # the camera opens it on the tile it was left on
    for name, to_row, to_column, steps in QUICK_TILES:
        print(f'Stock step: Q menu > {name}', flush=True)
        menu.press(*['down' if to_row > row else 'up'] * abs(to_row - row),
                   *['right' if to_column > column else 'left'] * abs(to_column - column))
        row, column = to_row, to_column
        assert menu.cursor() == row * QUICK_COLUMNS + column, (name, menu.cursor())
        for _ in range(steps):
            menu.camera.turn_dial('rear_command_dial', 1)
            menu.camera.settle(menu.camera._execution['quiet_instructions'])
    menu.close()


def white_balance(menu):
    """Every white balance and Kelvin value, and shifts of both signs in the modes the mods' recipes use."""
    print('Stock step: WHITE BALANCE', flush=True)
    menu.camera.press('menu_ok', until=None)
    for key, shift in SHIFTS:
        menu.open_row(opens=WHITE_BALANCE)
        menu.open_row(key=key)
        for control, steps in shift:
            menu.press(*[control] * steps)
        menu.press('menu_ok')
    menu.open_row(opens=WHITE_BALANCE)
    menu.to_index(len(menu.rows()) - 1)
    menu.open_row(key=KELVIN_KEY)
    menu.to_index(len(menu.rows()) - 1)
    for control, steps in (('right', 1), ('left', 8), ('up', 8), ('right', 16), ('down', 16), ('menu_ok', 1)):
        menu.press(*[control] * steps)
    menu.close()


def custom_setting(menu):
    """Edit CUSTOM 1 and save it, then save the camera's settings to it."""
    print('Stock step: EDIT/SAVE CUSTOM SETTING', flush=True)
    menu.camera.press('menu_ok', until=None)
    menu.open_row(opens=COLOR_CHROME)
    for index in (0, 1, 2):
        menu.to_index(index)
        menu.press('menu_ok')
        if index < 2:
            menu.open_row(opens=COLOR_CHROME)
    menu.open_row(opens=EDIT_CUSTOM)
    for noise_reduction in (8, 4):
        menu.press('menu_ok')
        for index in range(4):
            menu.open_row(opens=DYNAMIC_RANGE)
            menu.to_index(index)
            menu.press('menu_ok')
        menu.open_row(opens=NOISE_REDUCTION)
        menu.to_index(noise_reduction)
        menu.press('menu_ok')
        menu.leave_custom()
    menu.press('menu_ok')
    menu.open_row(key=SAVE_CURRENT_KEY)
    menu.press('down', 'up')                                  # the page takes the camera's settings meanwhile
    menu.leave_custom()
    menu.close()


def set_up(menu):
    """Every FRAMING GUIDELINE, then one small letter as the author's name. Ends in the menu."""
    print('Stock step: SET UP', flush=True)
    menu.camera.press('menu_ok', until=None)
    menu.to_index(0)
    menu.press('up')                                          # the last row of SET UP
    menu.to_index(SCREEN_SET_UP)
    menu.press('menu_ok')
    for index in (1, 2, 0):
        menu.open_row(opens=FRAMING_GUIDELINE)
        menu.to_index(index)
        menu.press('menu_ok')
    menu.press('back')
    menu.to_index(SAVE_DATA)
    menu.press('menu_ok')
    menu.open_row(opens=COPYRIGHT)
    menu.open_row(opens=AUTHOR)
    # The keyboard opens on SET; the last key of that row changes the letters.
    menu.press(*['right'] * 4, 'menu_ok', 'down', 'down', *['left'] * 2, 'menu_ok', 'up', 'up')
    for _ in range(KEYBOARD_TOP_KEYS):
        if menu.cursor():
            menu.press('left')
    assert not menu.cursor(), menu.camera.state()
    menu.press('menu_ok')


def _reach(menu, index):
    """Move the cursor to row `index` of the open table; False when the cursor never lands on it. A grayed-out
    row is skipped, so a cursor that stops or comes round to a row it has been on is not heading there. On a tab
    whose last rows are grayed out DOWN opens the next tab: UP then comes back."""
    page, seen = menu._table(), {menu.cursor()}
    while menu.cursor() != index:
        control, back = ('down', 'up') if index > menu.cursor() else ('up', 'down')
        row = menu.cursor()
        for _ in range(MOST_IGNORED_KEYS + 1):
            menu.press(control)
            if (menu._table(), menu.cursor()) != (page, row):
                break
        if menu._table() != page:
            menu.press(back)
            assert menu._table() == page, menu.camera.state()
            return False
        if menu.cursor() in seen:
            return False
        seen.add(menu.cursor())
    return True


def _choices(count, current, every, small):
    """All choices of a picker, or the one next to the current choice (the press count of a run is the cost).
    A picker of at most `small` choices is always walked completely."""
    return list(range(count)) if every or count <= small else [current + 1 if current + 1 < count else current - 1]


def _open(menu):
    """OK on the cursor's row until another page is open, and that page's table; the open one's for a row that opens
    none. The firmware ignores keys for a while after a choice that changes the movie mode."""
    page = menu._table()
    for _ in range(MOST_IGNORED_KEYS + 1):
        menu.press('menu_ok')
        if menu._table() != page:
            break
    return menu._table()


def _reopen(menu, path):
    """Open the page at the end of `path` again from an earlier one. `path` holds (table, row that opens the next
    page) and ends with the page itself."""
    start = [table for table, _ in path].index(menu._table())
    for (_, row), (table, _) in zip(path[start:], path[start + 1:]):
        assert _reach(menu, row) and _open(menu) == table, menu.camera.state()


def _apply_choice(menu, path, row, choice, *, opened):
    """OK on choice `choice` of the picker that row `row` of the page at the end of `path` opens (opening it first
    unless `opened`), and back to that page: some choices return to an earlier page of `path`."""
    parent = path[-1][0]
    if not opened:
        if not _reach(menu, row) or _open(menu) == parent:
            return
    if _reach(menu, choice):
        menu.press('menu_ok')
    for _ in range(3):
        if menu._table() in [table for table, _ in path]:
            _reopen(menu, path)
            return
        menu.press('back')
    raise AssertionError(('a choice did not return to its page', menu.camera.state()))


def exercise_page(menu, label, *, every=True, small=0, above=()):
    """Open each row of the open page. A row whose page lists choices (every row opens no further page) gets its
    choices applied with OK, all of them for the first picker of the first page and the one next to the current choice for the others; a row that
    opens a page of pickers is exercised the same way. A row that is itself a choice returns to a page in `above`,
    the (table, row) pairs that led here; this page is then opened again for its other rows."""
    parent, rows, first = menu._table(), menu.rows(), True
    path = (*above, (parent, None))
    for row, (key, _) in enumerate(rows):
        if not _reach(menu, row):
            print(f'Stock step: {label} row {row} is grayed out', flush=True)
            continue
        child = _open(menu)
        if child == parent:
            print(f'Stock step: {label} row {row} opens nothing', flush=True)
            continue
        if child in [table for table, _ in above]:
            print(f'Stock step: {label} row {row} is a choice', flush=True)
            _reopen(menu, path)
            continue
        inner = menu.rows()
        if inner and all(prop is None for _, prop in inner):
            print(f'Stock step: {label} row {row} ({len(inner)} choices)', flush=True)
            for index, choice in enumerate(_choices(len(inner), menu.cursor(), every and first, small)):
                _apply_choice(menu, path, row, choice, opened=not index)
            first = False
        elif inner:
            if len(above) < MOST_DEPTH:
                exercise_page(menu, f'{label} > {row}', every=every and first, small=small,
                              above=(*above, (parent, row)))
            first = False
            for _ in range(3):
                if menu._table() == parent:
                    break
                menu.press('back')
        else:
            menu.press('back')
        assert menu._table() == parent, menu.camera.state()


def button_dial_setting(menu):
    """SET UP > BUTTON/DIAL SETTING: the focus lever, the function buttons, dials, selector buttons and the rest."""
    print('Stock step: BUTTON/DIAL SETTING', flush=True)
    menu.camera.press('menu_ok', until=None)
    menu.to_index(0)
    menu.press('up')
    menu.to_index(BUTTON_DIAL_ROW)
    menu.press('menu_ok')
    exercise_page(menu, 'BUTTON/DIAL SETTING')
    menu.leave()


def flash(menu):
    """The FLASH tab: every row's choices. Leaves the menu open on that tab."""
    print('Stock step: FLASH', flush=True)
    menu.camera.press('menu_ok', until=None)
    for _ in range(FLASH_TABS_BACK):
        menu.to_index(0)
        menu.press('up')
    print('Stock step: FLASH rows', [(hex(key), prop) for key, prop in menu.rows()], flush=True)
    exercise_page(menu, 'FLASH', small=SMALL_PICKER)
    menu.leave()


def movie(menu):
    """The MOVIE tab: every row's choices. Leaves the menu open on that tab."""
    print('Stock step: MOVIE', flush=True)
    menu.camera.press('menu_ok', until=None)
    for _ in range(MOVIE_TABS_BACK):
        menu.to_index(0)
        menu.press('up')
    print('Stock step: MOVIE rows', [(hex(key), prop) for key, prop in menu.rows()], flush=True)
    exercise_page(menu, 'MOVIE', small=SMALL_PICKER)
    menu.leave()


def iso_auto(menu):
    """The SHOOTING tab, four tabs back from I.Q.: every picker of up to SMALL_PICKER choices in full
    (ISO AUTO SETTING's presets among them). Then the ISO dial through A and a value, so the settings stock saves
    for the new presets are stored."""
    print('Stock step: SHOOTING', flush=True)
    menu.camera.press('menu_ok', until=None)
    for _ in range(SHOOTING_TABS_BACK):
        menu.to_index(0)
        menu.press('up')
    print('Stock step: SHOOTING rows', [(hex(key), prop) for key, prop in menu.rows()], flush=True)
    exercise_page(menu, 'SHOOTING', small=SMALL_PICKER)
    menu.leave()
    camera = menu.camera
    keyed = [item['id'] for item in camera.control_positions('sensitivity_dial') if item['key'] and item['id'] != 'A']
    for position in (keyed[0], 'A', keyed[len(keyed) // 2], 'A'):
        print(f'Stock step: ISO dial to {position}', flush=True)
        camera.set_position('sensitivity_dial', position)


POSITION_DIALS = ('sensitivity_dial', 'shutter_speed_dial', 'exposure_compensation_dial', 'metering_dial',
                  'drive_dial', 'focus_mode_selector')
COMMAND_STEPS = 8                             # turns of each command dial at an A or C position, each way


def position_dials(menu):
    """Every position of each position dial (ISO, shutter speed, exposure compensation, metering, drive and focus
    mode), which stock reads as its ISO, shutter, compensation and metering settings (the X-T3 menus have no row
    for them), then the command dials on the positions that hand them a value."""
    camera = menu.camera
    for control in POSITION_DIALS:
        for position in camera.control_positions(control):
            if position['key'] is None:
                continue
            print(f'Stock step: {control} to {position["label"]}', flush=True)
            camera.set_position(control, position['id'])
    for control, position in (('shutter_speed_dial', 'A'), ('exposure_compensation_dial', 'C'),
                              ('sensitivity_dial', 'A')):
        camera.set_position(control, position)
    for dial in ('rear_command_dial', 'front_command_dial'):
        for direction in (1, -1):
            print(f'Stock step: {dial} {direction:+d}', flush=True)
            for _ in range(COMMAND_STEPS):
                camera.turn_dial(dial, direction)
                camera.settle(camera._execution['quiet_instructions'])


ISO_DIAL_SETTING_A = 0x1aa                    # the property of SET UP > BUTTON/DIAL SETTING > ISO DIAL SETTING (A)
ISO_AUTO_CHOICE, ISO_COMMAND_CHOICE = 0, 1
ISO_STEPS = 24                                # front command dial turns each way: more than the ISO values


def _iso_dial_settings(menu, *settings):
    """SET UP > BUTTON/DIAL SETTING > each (property, choice) of `settings`, then out of the menu."""
    menu.camera.press('menu_ok', until=None)
    menu.to_index(0)
    menu.press('up')
    menu.to_index(BUTTON_DIAL_ROW)
    menu.press('menu_ok')
    parent = menu._table()
    for prop, choice in settings:
        menu.open_row(opens=prop)
        assert all(row_prop is None for _, row_prop in menu.rows()), menu.rows()
        _apply_choice(menu, ((parent, None),), 0, choice, opened=True)
    menu.leave()


def iso_command_dial(menu):
    """ISO DIAL SETTING (A) = COMMAND, so the ISO dial at A hands ISO to the front command dial: every ISO step
    both ways, a press, then back to AUTO."""
    camera = menu.camera
    print('Stock step: ISO DIAL SETTING (A) = COMMAND', flush=True)
    _iso_dial_settings(menu, (ISO_DIAL_SETTING_A, ISO_COMMAND_CHOICE))
    camera.set_position('sensitivity_dial', 'A')
    for direction in (1, -1, 1):
        print(f'Stock step: front_command_dial {direction:+d} x{ISO_STEPS}', flush=True)
        for _ in range(ISO_STEPS):
            camera.turn_dial('front_command_dial', direction)
            camera.settle(camera._execution['quiet_instructions'])
    print('Stock step: front_dial_press', flush=True)
    camera.press('front_dial_press', until=False)
    print('Stock step: ISO DIAL SETTING (A) = AUTO', flush=True)
    _iso_dial_settings(menu, (ISO_DIAL_SETTING_A, ISO_AUTO_CHOICE))


EXTENDED_ISO_STEPS = 8                        # front command dial turns each way at an extended ISO notch


def iso_extended_dial(menu):
    """ISO DIAL SETTING (A) = COMMAND, then the ISO dial at L and at H: the front command dial picks among the
    extended ISO values (ISO 80, 100 and 125 below the base ISO) both ways. The dial and the row are restored."""
    camera = menu.camera
    print('Stock step: ISO DIAL SETTING (A) = COMMAND', flush=True)
    _iso_dial_settings(menu, (ISO_DIAL_SETTING_A, ISO_COMMAND_CHOICE))
    for position in ('L', 'H'):
        camera.set_position('sensitivity_dial', position)
        for direction in (-1, 1, 1, -1):
            print(f'Stock step: ISO dial {position}, front_command_dial {direction:+d} x{EXTENDED_ISO_STEPS}', flush=True)
            for _ in range(EXTENDED_ISO_STEPS):
                camera.turn_dial('front_command_dial', direction)
                camera.settle(camera._execution['quiet_instructions'])
    camera.set_position('sensitivity_dial', 'A')
    print('Stock step: ISO DIAL SETTING (A) = AUTO', flush=True)
    _iso_dial_settings(menu, (ISO_DIAL_SETTING_A, ISO_AUTO_CHOICE))


ISO_DIAL_SETTING_L = 0x1a9                    # ISO DIAL SETTING (L): ISO 80 (the default), 100 or 125
ISO_L_CHOICES = (1, 2, 0)                     # ISO 100, ISO 125, then back to ISO 80
ISO_L_STEPS, ISO_A_STEPS = 3, 6


def _turn_front(camera, direction, count):
    for _ in range(count):
        camera.turn_dial('front_command_dial', direction)
        camera.settle(camera._execution['quiet_instructions'])


def iso_dial_l(menu):
    """ISO DIAL SETTING (L) = 100, 125 and 80: the ISO dial at L with the front command dial, then at A (set to
    COMMAND) with the front command dial down and up."""
    camera = menu.camera
    for choice in ISO_L_CHOICES:
        print(f'Stock step: ISO DIAL SETTING (L) choice {choice}', flush=True)
        _iso_dial_settings(menu, (ISO_DIAL_SETTING_L, choice), (ISO_DIAL_SETTING_A, ISO_COMMAND_CHOICE))
        camera.set_position('sensitivity_dial', 'L')
        for direction in (1, -1):
            _turn_front(camera, direction, ISO_L_STEPS)
        camera.set_position('sensitivity_dial', 'A')
        for direction in (-1, 1):
            _turn_front(camera, direction, ISO_A_STEPS)
        _iso_dial_settings(menu, (ISO_DIAL_SETTING_A, ISO_AUTO_CHOICE))


def fn1_face_detection(menu):
    """Fn1 on its stock default toggles FACE DETECTION; press it again to restore it."""
    camera = menu.camera
    for _ in range(2):
        print('Stock step: Fn1', flush=True)
        camera.press('fn1', until=False)
        camera.settle(camera._execution['quiet_instructions'])
    if camera.menu_open():
        menu.leave()


def shutter_command_dials(menu):
    """The command dials on their stock defaults, one notch each way, with the shutter dial at T and at its boot
    position."""
    camera = menu.camera
    boot = camera.control_position('shutter_speed_dial')
    for position in ('T', boot):
        print(f'Stock step: shutter dial {position}', flush=True)
        camera.set_position('shutter_speed_dial', position)
        for dial in ('rear_command_dial', 'front_command_dial'):
            for direction in (1, -1):
                camera.turn_dial(dial, direction)
                camera.settle(camera._execution['quiet_instructions'])


SECTIONS = {'custom_setting': custom_setting, 'white_balance': white_balance, 'quick_menu': quick_menu,
            'set_up': set_up, 'button_dial_setting': button_dial_setting, 'flash': flash, 'movie': movie,
            'position_dials': position_dials, 'iso_auto': iso_auto,
            'iso_command_dial': iso_command_dial,
            'iso_extended_dial': iso_extended_dial,
            'iso_dial_l': iso_dial_l, 'fn1_face_detection': fn1_face_detection,
            'shutter_command_dials': shutter_command_dials}


def change_settings(camera, sections=tuple(SECTIONS)):
    menu = StockMenu(camera)
    for change in map(SECTIONS.__getitem__, sections):
        change(menu)
