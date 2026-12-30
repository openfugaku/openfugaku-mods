"""Mod rows of lib/menu/xpp on the live stock menu, for X-Processor Pro walkthroughs.

The image's catalog menu manifest names each X70_MENU_ITEM; lib/menu/xpp's walkthrough contract
(the unloaded `.xpp.menu_walkthrough_layout` section of mods.elf) says where the engine's
preparation leaves its row order. An item's row key is `entry_item + e`, e = `first_item` plus its
index in `items[]`; a page's row in its parent list is `page_item + p`, p its index in `pages[]`.
An item's value popup is `xpp_menu_setup_options[e]`, a page's table `xpp_menu_pages[p]`, and the
popup's rows are keyed by choice index. Everything here reads guest memory; nothing executes.
"""
from contextlib import contextmanager
import struct

from decomp.tools.mod_menu_manifest_xpp import CONTRACT_SECTION, contract
from fujimod.walkthroughs.menu import menu_model
from .function_button import LABEL_BYTES, FunctionButton

TABLE_BYTES = 28  # the X-Processor Pro bodies' struct menu_table; XP4 headers are 0x20 (target menu_layout)
TEXT_MAGIC = 0x54787058  # XPP_MENU_TEXT_MAGIC
ICON_TEXT_MAGIC = 0x49787058  # XPP_MENU_ICON_TEXT_MAGIC
# Guide key names and the body's menu controls (walkthrough.MENU_CONTROLS).
GUIDE_KEYS = {'menu': 'menu_ok', 'ok': 'menu_ok', 'up': 'up', 'down': 'down', 'left': 'left',
              'right': 'right', 'back': 'back', 'q': 'quick', 'fn': 'fn'}
ROUTE_DEPTH = 4


class MenuRowUnavailable(ValueError):
    """Native cursor movement skipped a row."""


class ModMenu:
    """Where the engine placed each declared item, read from guest memory on every call."""

    def __init__(self, inventory, read, *, table_bytes):
        self.items, self.table_bytes = inventory.items, table_bytes
        self.layout = contract(inventory.unloaded_section(CONTRACT_SECTION))
        self.read = read
        symbols = inventory.symbols
        self.popups = symbols['xpp_menu_setup_options']
        self.choosers = symbols['xpp_menu_choosers']
        self.page_tables = symbols['xpp_menu_pages']
        self.captions = symbols.get('FM_Menu_pageCaptions')
        self.commits = symbols['xpp_menu_commits']
        self.popup_count = inventory.symbol_sizes['xpp_menu_setup_options'] // table_bytes
        self.page_capacity = inventory.symbol_sizes['xpp_menu_pages'] // table_bytes

    def word(self, address):
        return int.from_bytes(bytes(self.read(address, 4, 0)), 'little')

    def _array(self, field, count):
        data = bytes(self.read(self.layout[field], 4 * count, 0)) if count else b''
        return list(struct.unpack(f'<{count}I', data))

    def entry(self, address):
        """The engine's entry index of a declared row item, or None while it has none."""
        return next((e for e, placed in self.entry_items().items() if placed == address), None)

    def entry_items(self):
        """{entry index: declared item address} of every row item the engine placed."""
        first, total = self.word(self.layout['first_item']), self.word(self.layout['entries'])
        if not first <= total <= self.popup_count:
            raise ValueError('lib/menu/xpp entry counts are outside its tables')
        return {first + index: address for index, address in enumerate(self._array('items', total - first))}

    def page(self, address):
        """The engine's page index of a declared page, or None."""
        count = self.word(self.layout['page_count'])
        if count > self.page_capacity:
            raise ValueError('lib/menu/xpp page count is outside its tables')
        order = self._array('pages', count)
        return order.index(address) if address in order else None

    def row_key(self, address):
        """The key of the item's row in its parent list or page, or None while it has no row."""
        if self.items[address]['page']:
            p = self.page(address)
            return None if p is None else self.layout['page_item'] + p
        e = self.entry(address)
        return None if e is None else self.layout['entry_item'] + e

    def table(self, address):
        """The table the item's row opens: its value popup, or the page it is or opens."""
        item = self.items[address]
        page = item['page'] and address or item['open_page']
        if page:
            p = self.page(page)
            return None if p is None else self.page_tables + self.table_bytes * p
        e = self.entry(address)
        return None if e is None else self.popups + self.table_bytes * e

    def opened(self, child):
        """The table a row's child opens. A page row whose value is a caption of its own names the
        caption's table (`FM_Menu_pageCaptions`, one for each page) in place of the page's."""
        if self.captions is None or not 0 <= child - self.captions < self.table_bytes * self.page_capacity:
            return child
        return self.page_tables + child - self.captions

    def page_owner(self, table):
        """The declared page whose table `table` is, or None."""
        p, offset = divmod(table - self.page_tables, self.table_bytes)
        count = self.word(self.layout['page_count'])
        if count > self.page_capacity:
            raise ValueError('lib/menu/xpp page count is outside its tables')
        if offset or not 0 <= p < count:
            return None
        return self._array('pages', count)[p]

    def owner(self, table):
        """The declared item whose popup or page `table` is, or None."""
        for address in self.items:
            if self.items[address]['page'] or self.items[address]['choice_capacity']:
                if self.table(address) == table:
                    return address
        return None

    def chooser_owner(self, table):
        """The declared item whose chooser, the list an assigned Fn button opens, `table` is, or None."""
        entry, offset = divmod(table - self.choosers, self.table_bytes)
        return None if offset else self.entry_items().get(entry)

    def popup_owner(self, table):
        """The declared item whose value popup `table` is, or None."""
        entry, offset = divmod(table - self.popups, self.table_bytes)
        return None if offset else self.entry_items().get(entry)

    def flat_rows(self, address):
        """The row keys of a flat page (one whose rows the engine puts in its parent list), or
        None for any other item."""
        if not self.items[address]['page'] or self.page(address) is not None:
            return None
        keys = [self.row_key(child) for child, item in self.items.items()
                if item['parent_item'] == address and not item['page']]
        return {key for key in keys if key is not None}

    def page_tables_shown(self):
        count = min(self.word(self.layout['page_count']), self.page_capacity)
        return {self.page_tables + self.table_bytes * p for p in range(count)}


class ModMenuNavigation(FunctionButton):
    """The shared MenuCamera interface over XPPMenuGraph and ModMenu, through native input."""

    def _arm_mod_menu(self):
        self.mod_menu = ModMenu(self.inventory, self.board.read_memory, table_bytes=TABLE_BYTES)
        self._option_candidates, self.input_index = [], None

    # Observation

    def word(self, address):
        if isinstance(address, str):
            address = self.symbols[address]
        return int.from_bytes(bytes(self.board.read_memory(address, 4, 0)), 'little')

    def menu_active(self):
        return self.menu_graph.current() is not None

    def menu_is_open(self):
        return self.menu_active()

    def menu(self):
        state = self.menu_graph.current()
        if state is None:
            return menu_model(dict(pointer=None, cursor=None, raw_items=[], item_statuses=[],
                                   rows_per_page=0))
        table = state['table']
        rows = [dict(index=row['index'], value=row['value'], child=row['child']) for row in table['rows']]
        # menu_id is the header's menu index, the code the decoded stock menus give each table.
        owner = None if self.mod_menu is None else self.mod_menu.popup_owner(table['address'])
        return menu_model(dict(pointer=table['address'], menu_id=table['menu_index'], owner_item=owner,
                               setting_id=table['setting'], parent_pointer=table['parent'],
                               cursor=state['cursor'], raw_items=rows, item_statuses=[0] * len(rows),
                               rows_per_page=table['rows_per_page']))

    def setting_id(self, item):
        """The setting ID of the table a declared item's row opens: its value popup or page."""
        table = self.mod_menu.table(item['address'])
        if table is None:
            raise ValueError('The engine shows no table for ' + item['identity'])
        return self.menu_graph._table(table)['setting']

    def _item(self, name):
        from fujimod.walkthroughs.text import MenuReference
        if isinstance(name, MenuReference):
            if name.key is not None or name.via is not None or not isinstance(name.menu, str):
                raise ValueError('Only declared mod rows are reachable on this body: ' + repr(name))
            name = name.menu
        address = self.symbols.get(name)
        if address not in self.inventory.items:
            raise ValueError('The image declares no menu item ' + str(name))
        return address

    def _stock_reference(self, name):
        from fujimod.walkthroughs.text import MenuReference
        if not isinstance(name, MenuReference):
            return None
        if (name.key is None and name.via is None
                and self.symbols.get(name.menu) in self.inventory.items):
            return None
        return name

    def _stock_routes(self, reference):
        from tools.walkthroughs.target import stock_menus
        menus = stock_menus(self.catalog.firmware_id)
        pointer = menus.pointer(reference.menu, reference.via)
        return menus, pointer, menus.route(pointer, reference.via)

    def _stock_entry(self, reference):
        from fujimod.walkthroughs.text import MenuEntry
        from .menus import caption_resource

        menus, pointer, (_, tab_key, opening_rows) = self._stock_routes(reference)
        path = ((menus.tab_pointer, tab_key), *opening_rows)
        if reference.key is not None:
            path += ((pointer, reference.key),)
        ancestors = []
        for parent, key in path:
            record = menus.row(parent, key)['record']
            label = self.menu_graph.text(caption_resource(record))
            if label is None and parent == self.function_assignment_node:
                # The Fn assignment list can draw a function's short label as an icon (0xffxxxxxx).
                label = self.menu_graph.text(record[2])
            if label is None:
                if parent == menus.tab_pointer and len(path) > 1:
                    # The selector can represent a tab with an icon alone.
                    continue
                raise ValueError(f'Stock menu caption is unresolved for {parent:#x}/{key:#x}')
            identity = f'{self.catalog.firmware_id}/stock/{parent:08x}/{key:x}'
            ancestors.append(MenuEntry(identity, label))
        leaf = ancestors.pop()
        return MenuEntry(leaf.identity, leaf.name, ancestors=tuple(ancestors))

    def menu_reference(self, reference):
        from fujimod.walkthroughs.text import MenuEntry
        if stock := self._stock_reference(reference):
            return self._stock_entry(stock)
        address = self._item(reference)
        item = self.inventory.items[address]
        ancestors = ()
        if item['parent_item'] in self.inventory.items:
            parent = self.inventory.items[item['parent_item']]
            ancestors = (*self.menu_reference(parent['name']).ancestors,
                         MenuEntry(parent['identity'], parent['label_text']))
        return MenuEntry(item['identity'], item['label_text'], ancestors=ancestors)

    # Routes

    def _route(self, key):
        """(tab page kind, row values to open, table) of the shown row `key`, searched from the
        tab pages through the stock tables and the engine's page tables."""
        graph = self.menu_graph
        tabs = graph._table(graph.nodes[0]['address'])
        # Search the item's owning menu. MY MENU repopulates its stock rows in
        # place and can contain user shortcuts to the same item.
        shortcuts = self.inventory.symbols.get('my_menu_tab_table')
        pending = []
        for row in tabs['rows']:
            kind = graph.root_by_address.get(row['child'], (None,))[0]
            if kind and row['child'] != shortcuts:
                pending.append((kind, (), row['child']))
        seen = set()
        follow = set(graph.root_by_address) | self.mod_menu.page_tables_shown()
        while pending:
            kind, path, address = pending.pop(0)
            if address in seen:
                continue
            seen.add(address)
            table = graph._table(address)
            for row in table['rows']:
                if row['value'] == key:
                    return kind, path, address
            if len(path) < ROUTE_DEPTH:
                children = [(row['value'], self.mod_menu.opened(row['child'])) for row in table['rows']]
                pending.extend((kind, (*path, value), child) for value, child in children
                               if child in follow and child not in seen)
        raise ValueError(f'No shown menu row has key {key:#x}')

    def _wait_changed(self, before, description, sequence):
        """The menu left `before`'s table and cursor (or closed), and a newer LCD frame shows it."""
        snapshot = None if before is None else (before['table']['address'], before['cursor'])
        def changed():
            current = self.menu_graph.current()
            moved = (None if current is None else (current['table']['address'], current['cursor'])) != snapshot
            return moved and self._lcd_sequence() > sequence
        self.wait_until(changed, description)
        return self.menu_graph.current()

    def _enter_row(self, state, value, *, acknowledge_press=True):
        """Move to the row `value` of the open table and open its child table with RIGHT."""
        rows = [row for row in state['table']['rows'] if row['value'] == value]
        if len(rows) != 1 or not rows[0]['child']:
            raise ValueError('Menu route is not one row with a child table')
        self._move_menu_cursor(rows[0]['index'], acknowledge_press=acknowledge_press)
        sequence = self._lcd_sequence()
        if self.focalized_ui_menu is None:
            self._press_menu_key('right')
        else:
            # A selection-length hold repeats: Focalized UI's page is open by then, and the repeat
            # opens its first row's values.
            from .walkthrough import CURSOR_PRESS_INSTRUCTIONS, CURSOR_PRESS_SECONDS
            self._press_control(self._menu_control('right'), CURSOR_PRESS_INSTRUCTIONS,
                                hold_seconds=CURSOR_PRESS_SECONDS)
        child = self.mod_menu.opened(rows[0]['child'])
        return self._wait_menu_state(lambda current: current['table']['address'] == child,
                                     'the opened menu table', after_sequence=sequence)

    def _await_settings(self):
        """The mods' saved values are read before a menu that shows them opens."""
        if self.mod_menu is not None and self.focalized_ui_menu is not None:
            from tools.walkthroughs.settings_save import wait_loaded
            wait_loaded(self)

    def _select_row(self, address):
        """Put the cursor on the item's row, opening the menu and the tables on its way. A flat
        page's row is the first of its rows in the list that holds them."""
        item = self.inventory.items[address]
        state = self.menu_graph.current()
        if state is None:
            # The engine places its rows when the stock menu opens.
            state = self._open_stock_menu()
        flat = self.mod_menu.flat_rows(address)
        keys = flat if flat is not None else {self.mod_menu.row_key(address)} - {None}
        if not keys:
            raise ValueError('The engine shows no row for ' + item['identity'])
        def rows(state):
            return [row for row in state['table']['rows'] if row['value'] in keys]
        if not rows(state):
            parent = item['parent_item']
            if parent in self.inventory.items and self.mod_menu.flat_rows(parent) is None:
                state = self._open_row(parent)
            else:
                kind, path, _ = self._route(min(keys))
                state = self._open_menu_root(kind)
                for value in path:
                    state = self._enter_row(state, value)
        found = rows(state)
        if not found or flat is None and len(found) != 1:
            raise ValueError('The open menu has no single row for ' + item['identity'])
        self._move_menu_cursor(found[0]['index'], acknowledge_press=True)
        return self.menu_graph.current()

    def _open_row(self, address):
        item = self.inventory.items[address]
        if item['page'] and not (item['parent'] or item['parent_item']):
            # A detached page definition uses a separate row as its opener.
            openers = [row for row, definition in self.inventory.items.items()
                       if definition['open_page'] == address]
            if len(openers) == 1:
                address = openers[0]
                item = self.inventory.items[address]
        state = self._select_row(address)
        if self.mod_menu.flat_rows(address) is not None:
            # A flat page's rows are the list's own: selecting its first row opens it.
            self._cover('menu', address, menu_pointer=state['table']['address'])
            return state
        child = self.mod_menu.table(address) or state['selected']['child']
        parent = state['table']['address']
        dynamic = self.inventory.symbols.get('xpp_menu_dynamic_tables')
        extent = self.inventory.symbol_sizes.get('xpp_menu_dynamic_tables', 0)

        def opened(current):
            table = current['table']
            pointer = table['address']
            # Under Focalized UI, the page an action opens is one of the page's own, below no stock table.
            if item['activate'] and self.menu_graph.focal_page() and pointer != parent and not table['parent']:
                return table['address'] not in self.menu_graph.root_by_address
            return pointer == child or (
                item['activate'] and dynamic is not None and table['parent'] == parent
                and 0 <= pointer - dynamic < extent and (pointer - dynamic) % TABLE_BYTES == 0)

        sequence = self._lcd_sequence()
        self._press_menu_key('right')
        opened_state = self._wait_menu_state(opened, 'the opened mod row', after_sequence=sequence)
        if opened_state['table']['address'] != child:
            self._cover('menu', address, menu_pointer=opened_state['table']['address'])
        return opened_state

    def _select_stock_row(self, reference, *, open_row=False):
        menus, pointer, (root_kind, _, opening_rows) = self._stock_routes(reference)
        state = self.menu_graph.current()
        if state is None or state['table']['address'] != pointer or reference.via is not None:
            state = self._open_menu_root(root_kind)
            for parent, key in opening_rows:
                if state['table']['address'] != parent:
                    raise ValueError('Live stock menu differs from the checked route')
                state = self._enter_row(state, key)
        if state['table']['address'] != pointer:
            raise ValueError('Live stock menu differs from the selected table')
        key = reference.key
        if key is None:
            return
        menus.row(pointer, key)
        if open_row:
            self._enter_row(state, key)
            return
        matches = [row for row in state['table']['rows'] if row['value'] == key]
        if len(matches) != 1:
            listed = [f"{row['value']:#x}" for row in state['table']['rows']]
            raise ValueError(f'Live stock menu lists row {key:#x} {len(matches)} times: {listed}')
        self._move_menu_cursor(matches[0]['index'], acknowledge_press=True)

    def select_menu_item(self, name):
        with self.guide.action(navigation=True), self._input():
            if stock := self._stock_reference(name):
                self._select_stock_row(stock)
            else:
                self._select_row(self._item(name))

    def open_menu_item(self, name):
        with self.guide.action(navigation=True), self._input():
            if stock := self._stock_reference(name):
                self._select_stock_row(stock, open_row=True)
            else:
                self._open_row(self._item(name))

    def linked_menu_entry(self, name):
        """Return the native index of a linked XPP_MENU_ENTRY declaration."""
        symbols, sizes = self.inventory.symbols, self.inventory.symbol_sizes
        start, end = (symbols[key] for key in ('__xpp_menu_entries_start', '__xpp_menu_entries_end'))
        address, width = symbols[name], sizes[name]
        if not width or not start <= address < end or (end - start) % width:
            raise ValueError('The linked symbol is outside the XPP menu entry array')
        entry, offset = divmod(address - start, width)
        if offset or (end - start) // width != self.word(self.mod_menu.layout['first_item']):
            raise ValueError('The linked entry disagrees with the running XPP menu entry array')
        return entry

    def _linked_identity(self, entry):
        return f'{self.catalog.firmware_id}/linked-entry/{entry}'

    def _linked_popup_entry(self, table):
        """The linked XPP_MENU_ENTRY index whose value popup or Fn chooser `table` is, or None.
        Linked entries take the engine's first entries, before the declared row items."""
        first = self.word(self.mod_menu.layout['first_item'])
        for tables in (self.mod_menu.popups, self.mod_menu.choosers):
            entry, offset = divmod(table - tables, self.mod_menu.table_bytes)
            if not offset and 0 <= entry < first:
                return entry
        return None

    def _option_identity(self, item):
        """A declared item's identity, or a linked XPP_MENU_ENTRY's by its symbol name."""
        if self.symbols.get(item) in self.inventory.items:
            return self.inventory.items[self.symbols[item]]['identity']
        return self._linked_identity(self.linked_menu_entry(item))

    def open_linked_menu_entry(self, name):
        """Open an XPP_MENU_ENTRY through its position in the linked declaration array."""
        with self.guide.action(navigation=True), self._input():
            shooting = self.menu_graph.roots['roles']['shooting']
            self._open_menu_root(shooting)
            entry_key = self.mod_menu.layout['entry_item'] + self.linked_menu_entry(name)
            kind, path, _ = self._route(entry_key)
            state = self._open_menu_root(kind)
            for key in (*path, entry_key):
                state = self._enter_row(state, key)

    def _menu_text(self, resource):
        """Decode the native text resource or the menu engine's linked labels."""
        label_base = self.inventory.symbols.get('xpp_menu_labels')
        if resource >> 24 == 0xfe and label_base is not None:
            offset = (resource & 0xffffff) * LABEL_BYTES
            if offset + LABEL_BYTES <= self.inventory.symbol_sizes['xpp_menu_labels']:
                raw = self.board.read_memory(label_base + offset, LABEL_BYTES, 0)
                return bytes(raw).split(b'\0', 1)[0].decode('ascii')
        if (resource > 0xffff and self.menu_graph._extent_of(resource)
                and self.word(resource) in (TEXT_MAGIC, ICON_TEXT_MAGIC)):
            address = self.word(resource + 4)
            # The text is a string of the mod's data or, unnamed, of its read-only data.
            if end := self._mod_data_end(address):
                raw = self.board.read_memory(address, min(64, end - address), 0)
                return bytes(raw).split(b'\0', 1)[0].decode('ascii')
        return self.menu_graph.text(resource)

    def _mod_data_end(self, address):
        """The end of the declared data object, or of the image region, that holds `address`, or None."""
        if extent := self.menu_graph._extent_of(address):
            return extent[1]
        for region in self.inventory.manifest['regions']:
            low = int(region['address'], 16)
            if low <= address < low + region['size']:
                return low + region['size']
        return None

    def native_menu_labels(self):
        """Return the active native table's row captions by cursor index."""
        state = self.menu_graph.current()
        if state is None:
            raise ValueError('Native menu captions require an open menu')
        return {row['index']: (self._menu_text(self.word(row['record'] + 4))
                               or self._menu_text(self.word(row['record'] + 8)))
                for row in state['table']['rows'] if row['record']}

    def select_native_menu_label(self, *labels):
        """Focus the unique row with one of these rendered captions."""
        rendered = self.native_menu_labels()
        found = [index for index, text in rendered.items() if text in labels]
        if len(found) != 1:
            raise ValueError(f'Expected one native menu caption {labels!r}, found {rendered}')
        with self.guide.action(navigation=True), self._input():
            self._move_menu_cursor(found[0], acknowledge_press=True)

    def select_menu_option_if_available(self, key):
        """Test a value row through stock cursor movement, without confirming it."""
        state = self.menu_graph.current()
        if state is None:
            raise ValueError('A native option popup must be open')
        matches = [row for row in state['table']['rows'] if row['value'] == key]
        if not matches:
            return False
        if len(matches) != 1:
            raise ValueError('The native option key is ambiguous')
        try:
            with self.guide.action(navigation=True, capture=False), self._input():
                self._move_menu_cursor(matches[0]['index'], acknowledge_press=True)
        except MenuRowUnavailable:
            return False
        return True

    # Input

    def press(self, name, *, navigation=False, capture=True):
        if self.guide is None:
            raise RuntimeError('Native input requires an active recording')
        if name not in GUIDE_KEYS:
            raise ValueError('Unsupported menu input: ' + str(name))
        with self.guide.action(navigation=navigation, capture=capture), self._input():
            before = self.menu_graph.current()
            # Under a Focalized UI page stock's menu stays where the page put it; the
            # caller waits on the page's own publication.
            display = getattr(self, 'focalized_ui_display', None)
            focal = display is not None and display.owns_display(self.board)
            sequence = self._lcd_sequence()
            if before is not None and name in ('up', 'down') and self.menu_graph.focal_open():
                self._tap_focal_key(GUIDE_KEYS[name])
            elif before is not None and name in ('up', 'down'):
                from .walkthrough import (CURSOR_PRESS_INSTRUCTIONS, CURSOR_PRESS_SECONDS,
                                          CURSOR_RELEASE_INSTRUCTIONS)
                self._press_control(self._menu_control(GUIDE_KEYS[name]), CURSOR_PRESS_INSTRUCTIONS,
                                    CURSOR_RELEASE_INSTRUCTIONS, hold_seconds=CURSOR_PRESS_SECONDS)
            else:
                self._press_menu_key(GUIDE_KEYS[name])
            if before is not None and not focal:
                self._wait_changed(before, 'the menu after ' + name, sequence)

    def hold_until(self, name, predicate, *, seconds=10):
        """Hold a menu key, letting the stock key repeat run, until `predicate(menu)` holds."""
        if self.guide is None:
            raise RuntimeError('Native input requires an active recording')
        if name not in GUIDE_KEYS:
            raise ValueError('Unsupported menu input: ' + str(name))
        from .walkthrough import MENU_RELEASE_INSTRUCTIONS
        control = self._menu_control(GUIDE_KEYS[name])
        with self.guide.action(navigation=True), self._input():
            self.input_index = self.guide.input(control, True, self._seconds())
            self.inputs.press(control)
            try:
                self.wait_until(lambda: predicate(self.menu()), 'the held key destination: ' + name,
                                seconds=seconds)
            finally:
                self.inputs.release()
                self._run(MENU_RELEASE_INSTRUCTIONS)
                self.guide.input(control, False, self._seconds())

    def press_and_wait(self, name, predicate, description, *, seconds=3):
        """Wait for a native effect that can leave the same row selected."""
        if self.guide is None or name not in GUIDE_KEYS:
            raise ValueError('Expected an active guide and a native menu input')
        with self.guide.action(capture=False), self._input():
            self._press_menu_key(GUIDE_KEYS[name])
            self.wait_until(predicate, description, seconds=seconds)

    def activate_menu_choice(self, name, option, read_choice):
        """Commit an inline choice and verify the new value through a passive reader."""
        address = self._item(name)
        item = self.inventory.items[address]
        if not item['activate'] or not 0 <= option < item['choice_count']:
            raise ValueError('The linked row does not declare that inline choice')
        if read_choice() == option:
            raise AssertionError('The inline choice must change before it can be verified')
        self.select_menu_item(name)
        with self.guide.action(capture=False), self._input():
            activations = self.symbols['xpp_menu_activate_counts'] + 4
            before = self.word(activations)
            self._press_menu_key('menu_ok')
            self.wait_until(lambda: self.word(activations) != before and read_choice() == option,
                            'the accepted inline menu choice', seconds=5)
            self._record_choice_commit(item, option, native_callback=item['activate'])
            table = self.menu_graph.current()
            self._cover('menu', address, menu_pointer=table['table']['address'])

    def until(self, key, predicate, limit=50):
        for _ in range(limit):
            if predicate(self.menu()):
                return
            before, sequence = self.menu_graph.current(), self._lcd_sequence()
            self.press(key, navigation=True, capture=False)
            if self.menu_graph.focal_open():
                self._wait_changed(before, 'the menu after ' + key, sequence)
        if not predicate(self.menu()):
            raise AssertionError(f'Native navigation exhausted {limit} {key} inputs: {self.menu()}')

    @contextmanager
    def _input(self):
        """One walkthrough input; inputs do not nest. A MENU/OK that the engine counts as a commit
        while an item's popup or Fn chooser was open commits the highlighted choice; entering an item's
        popup or page covers its menu surface, and its chooser covers Fn."""
        if getattr(self, '_input_scope', False):
            raise RuntimeError('Nested walkthrough input')
        self._input_scope = True
        self._option_candidates = []
        if self.mod_menu is None:
            try:
                yield
            finally:
                self._input_scope = False
            return
        before = self.menu_graph.current()
        commits = self.word(self.mod_menu.commits)
        try:
            yield
            after = self.menu_graph.current()
            if self.word(self.mod_menu.commits) != commits and before is not None:
                owner = (self.mod_menu.owner(before['table']['address'])
                         or self.mod_menu.chooser_owner(before['table']['address']))
                if owner is not None and not self.inventory.items[owner]['page']:
                    self._record_choice_commit(self.inventory.items[owner], before['selected']['value'])
                elif (entry := self._linked_popup_entry(before['table']['address'])) is not None:
                    self._record_choice_commit(dict(identity=self._linked_identity(entry)),
                                               before['selected']['value'],
                                               len(before['table']['rows']))
            if self.guide is not None:
                self.guide.report['option_commits'].extend(self._option_candidates)
            if after is not None and (before is None or after['table']['address'] != before['table']['address']):
                owner = self.mod_menu.owner(after['table']['address'])
                if owner is not None:
                    self._cover('menu', owner, menu_pointer=after['table']['address'])
                owner = self.mod_menu.chooser_owner(after['table']['address'])
                if owner is not None:
                    self._cover('fn', owner, menu_pointer=after['table']['address'])
        finally:
            self._input_scope = False
