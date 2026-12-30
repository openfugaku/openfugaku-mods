"""The X-T4 2.12 stock menu for walkthroughs: GPIO keys in, the open table and cursor read from RAM.

The stock menu keeps the table header of the open page or option list in its node word and the highlighted row in
its cursor word (catalog `observation.menu_node` and `menu_cursor_row`); a table's rows are read through the mod
target's `menu_layout` (`XT3Camera.menu_table`). The tab rail is a table too: LEFT from a page moves to it, its
rows' children are the tabs' pages, and RIGHT enters the highlighted tab. lib/menu/xpp gives every declared item a
row key (`emulator.viewer.xpp.mod_menu.ModMenu`); MENU/OK on a page's row opens a table holding its children's
rows, and on a value's row a popup whose rows are keyed by choice index. Each press waits for the cursor or table
it moves; nothing here writes guest memory.

`apply_menu_choice` is the walkthrough helpers' menu choice (`tools.walkthroughs.framing.outcomes`) on these
tables, for a body whose walkthrough catalog decodes no stock menus: it reaches the declared value row by the
tables the firmware links, applies one choice and checks that the row opens on it again.
"""
from functools import cached_property

from emulator.viewer.xpp.mod_menu import ModMenu
from tools.walkthroughs.inventory import Inventory

# Presses allowed for one cursor move or one change of table before navigation refuses.
PRESS_LIMIT = 40
# A press whose effect does not show within this many instructions (about 4 guest seconds; a handled key shows
# within one) was dropped, and is pressed again up to KEY_ATTEMPTS times in all.
KEY_EFFECT_INSTRUCTIONS = 400_000_000
KEY_ATTEMPTS = 3
# Tables below the open one that `route` follows to the table holding a row (tab, page, sub-page, ...).
ROUTE_DEPTH = 5


class StockMenu:
    def __init__(self, camera):
        self.camera = camera
        self.node_address = camera.catalog.data['observation']['menu_node']

    @cached_property
    def inventory(self):
        if self.camera.card is None:
            raise LookupError('Declared menu items require a FujiMod build')
        return Inventory(self.camera.card.build)

    @cached_property
    def mod(self):
        camera = self.camera
        return ModMenu(self.inventory, lambda address, size, _uncached=0: camera.read(address, size),
                       table_bytes=int(camera.target['menu_layout']['table_header']['size'], 16))

    @cached_property
    def names(self):
        return {item['name']: address for address, item in self.mod.items.items()}

    # Observation

    def node(self):
        """The table header of the open page or option list; 0 while the menu is closed."""
        return self.camera.u32(self.node_address)

    def keys(self, table=None):
        return [row['key'] for row in self.camera.menu_table(self.node() if table is None else table)]

    def cursor(self):
        return self.camera.cursor_row()

    def row_key(self, name):
        key = self.mod.row_key(self.names[name])
        if key is None:
            raise LookupError(f'lib/menu/xpp placed no row for {name}')
        return key

    # Input

    def _press(self, control, until, description):
        """Press once; if stock drops the key (it ignores a key that arrives while the UI still draws the last
        screen, as after the menu reopens over REC), press it again, up to KEY_ATTEMPTS times."""
        for attempt in range(1, KEY_ATTEMPTS + 1):
            try:
                self.camera.press(control, until=until, description=description,
                                  instruction_limit=KEY_EFFECT_INSTRUCTIONS)
                return
            except TimeoutError:
                # A late effect is no drop: let the screen settle and look again before pressing a second time.
                self.camera.settle(self.camera._execution['page_quiet_instructions'])
                if until():
                    return
                if attempt == KEY_ATTEMPTS:
                    raise

    def open(self):
        """MENU/OK over REC opens the menu on a page."""
        self._press('menu_ok', lambda: self.camera.menu_open() == 1 and self.node() != 0, 'the menu to open')

    def close(self):
        """DISP/BACK until the menu closes and REC shows again."""
        for _ in range(PRESS_LIMIT):
            if self.camera.menu_open() == 0:
                return
            before = self.node()
            self._press('back', lambda: self.camera.menu_open() == 0 or self.node() != before,
                        'DISP/BACK to leave the table')
        raise RuntimeError('The menu did not close')

    def move_to(self, index):
        """Move the cursor of the open table to row `index`, one UP or DOWN at a time. A page does not wrap: UP on
        its first row moves to the previous tab's last page, so the cursor never crosses the table's ends."""
        table = self.node()
        for _ in range(PRESS_LIMIT):
            here = self.cursor()
            if here == index:
                return
            self._press('down' if index > here else 'up', lambda: self.cursor() != here or self.node() != table,
                        f'the cursor to leave row {here}')
            if self.node() != table:
                raise RuntimeError(f'Moving to row {index} left table {table:#x} for {self.node():#x}')
        raise RuntimeError(f'The cursor did not reach row {index}')

    def _child_keys(self, child):
        """Row keys of a row's child table, or None when the child is no table."""
        if not child:
            return None
        try:
            return self.keys(child)
        except ValueError:
            return None

    def highlight(self, name):
        """Highlight the item's row. While the open table does not hold it, enter the row whose child table does
        (from the tab rail, the tab), or press LEFT to go out one level (from a page, its parent or the rail)."""
        self.highlight_key(self.row_key(name), name)

    def entry(self, symbol):
        """(row key, popup table) of a declared row item or an XPP_MENU_ENTRY declaration, by its symbol. The engine
        says where it placed an item; it numbers the
        declarations e in their link order from `__xpp_menu_entries_start` (lib/menu/xpp menu_entries.c entry());
        the row is `entry_item + e` in its setup list and MENU/OK on it opens `xpp_menu_setup_options[e]`. The
        engine accepts only the first `first_item` declarations; a later one has no row."""
        symbols, sizes = self.inventory.symbols, self.inventory.symbol_sizes
        if symbols[symbol] in self.inventory.items:
            e = self.mod.entry(symbols[symbol])
            if e is None:
                raise LookupError(f'lib/menu/xpp placed no row for {symbol}')
            return self.mod.layout['entry_item'] + e, self.mod.popups + self.mod.table_bytes * e
        e, offset = divmod(symbols[symbol] - symbols['__xpp_menu_entries_start'], sizes[symbol])
        if offset or not 0 <= e < self.mod.word(self.mod.layout['first_item']):
            raise LookupError(f'lib/menu/xpp accepted no entry {symbol}')
        return self.mod.layout['entry_item'] + e, self.mod.popups + self.mod.table_bytes * e

    def highlight_key(self, key, name=None):
        """Highlight the row with `key`, navigating as `highlight` does."""
        name = name or f'key {key:#x}'
        for _ in range(PRESS_LIMIT):
            if key in self.keys():
                self.move_to(self.keys().index(key))
                return
            children = [row['child'] for row in self.camera.menu_table(self.node())]
            holding = [index for index, child in enumerate(children) if key in (self._child_keys(child) or ())]
            if len(holding) > 1:
                raise LookupError(f'{len(holding)} rows of the open table lead to the {name} row')
            here = self.node()
            if holding:
                self.move_to(holding[0])
                self._press('right', lambda: self.node() == children[holding[0]], 'RIGHT to enter the row')
            else:
                self._press('left', lambda: self.node() != here, 'LEFT to go out one level')
        raise RuntimeError(f'No {name} row was reached')

    def expected_keys(self, name):
        """Row keys the item's own table holds: its children's rows for a page, choice indexes for a value."""
        address = self.names[name]
        item = self.mod.items[address]
        if item['page']:
            return {self.mod.row_key(child) for child, row in self.mod.items.items()
                    if row['parent_item'] == address} - {None}
        return set(range(item['choice_count']))

    def enter(self, name):
        """MENU/OK on the highlighted row of a page or value item opens its own table; returns that table, which
        must hold the item's rows."""
        if self.keys()[self.cursor()] != self.row_key(name):
            raise RuntimeError(f'The {name} row is not highlighted')
        parent = self.node()
        self._press('menu_ok', lambda: self.node() not in (0, parent), f'the {name} table to open')
        missing = self.expected_keys(name) - set(self.keys())
        if missing:
            raise RuntimeError(f'Table {self.node():#x} opened for {name} lacks rows {sorted(missing)}')
        return self.node()

    def highlight_choice(self, choice):
        """Highlight the open value popup's row for choice index `choice`."""
        self.move_to(self.keys().index(choice))

    def apply(self, page):
        """MENU/OK applies the highlighted choice and returns to `page`'s table."""
        commits = self.camera.mod_value('xpp_menu_commits')
        self._press('menu_ok', lambda: self.node() == page and self.camera.mod_value('xpp_menu_commits') == commits + 1,
                    'MENU/OK to apply the choice')

    # Stock rows: found by what their child table holds, not by a declaration

    def table_rows(self, table):
        """The stock rows' words pointer of a table header (its key list), as `menu_table` reads it."""
        offset = next(field['offset'] for field in self.camera.target['menu_layout']['table_header']['fields']
                      if field['name'] == 'rows')
        return self.camera.u32(table + offset)

    def find_row(self, holds):
        """The index of the open table's one row whose child table satisfies `holds(child)`."""
        found = [index for index, row in enumerate(self.camera.menu_table(self.node()))
                 if row['child'] and self._child_keys(row['child']) is not None and holds(row['child'])]
        if len(found) != 1:
            raise LookupError(f'{len(found)} rows of table {self.node():#x} match')
        return found[0]

    def open_highlighted(self):
        """MENU/OK on the highlighted row of a stock page opens its child table; returns that table."""
        parent = self.node()
        self._press('menu_ok', lambda: self.node() not in (0, parent), 'the row\'s table to open')
        return self.node()

    def choose(self, page):
        """MENU/OK applies the highlighted row of an open stock popup and returns to `page`'s table."""
        self._press('menu_ok', lambda: self.node() == page, 'MENU/OK to apply the choice')

    def back(self, page):
        """DISP/BACK closes the open popup or page and returns to `page`'s table."""
        self._press('back', lambda: self.node() == page, 'DISP/BACK to leave the table')

    # Rows any number of tables away

    def route(self, key, start=None):
        """The row indexes that lead from table `start` (the open table when None) down to the table whose rows
        hold `key`, one per table entered, breadth first: [] when `start` holds the row itself, None when no
        table within ROUTE_DEPTH levels below it does. Reads the tables the firmware links; presses nothing."""
        start = self.node() if start is None else start
        if key in (self._child_keys(start) or ()):
            return []
        seen, level = {start}, [(start, [])]
        for _ in range(ROUTE_DEPTH):
            following = []
            for table, path in level:
                try:
                    rows = self.camera.menu_table(table)
                except ValueError:
                    continue
                for index, row in enumerate(rows):
                    child = row['child']
                    if not child or child in seen:
                        continue
                    seen.add(child)
                    keys = self._child_keys(child)
                    if keys is None:
                        continue
                    if key in keys:
                        return path + [index]
                    following.append((child, path + [index]))
            level = following
        return None

    def reach(self, name):
        """Highlight the item's row from wherever the menu is open: down the rows that lead to it (`route`),
        and out one level with LEFT while no table below the open one holds it. LEFT from a page moves to the
        tab rail, which leads to every page, so a row no table holds is refused there."""
        self.reach_row(self.row_key(name), name)

    def reach_row(self, key, name):
        """Highlight a native row by key, using its label in navigation errors."""
        for _ in range(PRESS_LIMIT):
            here, route = self.node(), self.route(key)
            if route == []:
                self.move_to(self.keys().index(key))
                return
            if route:
                self.move_to(route[0])
                child = self.camera.menu_table(here)[route[0]]['child']
                self._press('right', lambda: self.node() == child, 'RIGHT to enter the row')
                continue
            try:
                self._press('left', lambda: self.node() != here, 'LEFT to go out one level')
            except TimeoutError:
                raise LookupError(f'No table within {ROUTE_DEPTH} levels of table {here:#x} holds the {name} row, '
                                  'and LEFT leaves it no further') from None
        raise RuntimeError(f'No {name} row was reached')

    def reach_path(self, keys, name):
        """Follow explicit row keys through each parent table, then highlight the final row."""
        keys = tuple(keys)
        if not keys:
            raise ValueError(f'No menu path given for {name}')
        for key in keys[:-1]:
            self.reach_row(key, name)
            child = self.camera.menu_table(self.node())[self.cursor()]['child']
            if not child:
                raise LookupError(f'Row {key:#x} in table {self.node():#x} has no child table for {name}')
            self._press('right', lambda: self.node() == child, 'RIGHT to enter the row')
        self.reach_row(keys[-1], name)


def apply_menu_choice(camera, guide, item, index, label, *, hold=1.5, observe=None, row_step=True,
                      choice_step=True):
    """Choose option `index` (captioned `label`) of the declared value row `item` with the keypad and leave the
    menu on the row's page, as `tools.walkthroughs.framing.outcomes.apply_menu_choice` does on a decoded menu.

    The choice is applied when lib/menu counts one more commit and the page shows again (`StockMenu.apply`).
    Its postcondition is read from the menu itself: MENU/OK on the row opens the option list with the applied
    choice highlighted. With a menu coverage observer that check is the commit's illustrated postcondition
    (`camera.verify_option`)."""
    from tools.walkthroughs.framing.outcomes import guide_step
    from contextlib import nullcontext
    menu = StockMenu(camera)
    title = menu.mod.items[menu.names[item]].get('label_text') or item
    if not camera.menu_open():
        menu.open()

    def reach():
        menu.reach(item)
        return menu.node()

    if row_step:
        with guide_step(guide, f'Choose {title}', hold=hold):
            page = reach()
    with guide_step(guide, f'Choose {label}', hold=hold) if choice_step else nullcontext():
        if not row_step:
            page = reach()
        popup = menu.enter(item)
        if choice_step and observe is not None:
            observe(camera, guide)
        menu.highlight_choice(index)
    menu.apply(page)

    def verify(camera, guide):
        with guide.step(f'{title} shows {label}'):
            assert menu.enter(item) == popup, (item, hex(menu.node()), hex(popup))
            shown = menu.keys()[menu.cursor()]
            assert shown == index, f'{title} opens on choice {shown}, not {label} ({index})'
        menu.back(page)

    if getattr(camera, 'menu_coverage', None) is not None and guide is not None:
        camera.verify_option(item, index, verify)
    else:
        verify(camera, guide)

