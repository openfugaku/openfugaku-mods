"""Mod and stock menu rows on Focalized UI's page, for X-Processor Pro walkthroughs.

Focalized UI's menu owns MENU/OK on an image that links its root (`FM_XppFocal_root`): stock's menu
stays open underneath on the tab the page put it on, and its own cursor no longer names the focused
row. This reader takes the page, its rows and its focus from what the page publishes
(`Focalized_observedMenuTree`), and names them by the stock and engine tables the page lists
(`FM_XppMenu_rowId`, `FM_XppMenu_sectionRow`; decomp/mods/lib/menu/rows-xpp). It only reads guest
memory.
"""
import struct
from functools import cached_property

from .menus import XPPMenuGraph

# fm_xpp_menu_rows.h and fm_id.h: the number of a row's id, and of what it is a row of.
STOCK_ROOT = 0x1000
STOCK_ROW_FIRST = STOCK_ROOT + 1
MOD_ROW_FIRST = STOCK_ROOT + 0x100
SECTION_ROW_FIRST = MOD_ROW_FIRST + (8 << 8)
MIRROR = 0x1fff
MENU_STATE_OPTIONS = 11  # option_key, option_rows and option_row of struct FM_XppFocalMenuState, in words
OWN_LIST_COUNT, OWN_LIST_RAW = 12, 28  # .count and the 16-bit .raw of xpp_focal_own_list (xpp/menu_model.c)
WHEEL_CHOICES = 32  # XT20_MAX_CHOICES
SETUP_PAGE = 0x101  # FM_STOCK_MENU_PLACE_SETUP
ITEM_CONTEXT, ITEM_VISIBLE = 76, 84  # .context and .visible of struct xpp_menu_item (xpp_menu_entries.h)


def row_hash(identity):
    """The 32-bit FNV-1a hash rows-xpp/rows.c names a mod's row by."""
    value = 2166136261
    for byte in identity.encode():
        value = (value ^ byte) * 16777619 & 0xffffffff
    return value


def caption(text):
    """A label without the stock icon glyphs (private-use code points) drawn beside its text."""
    return ''.join(letter for letter in text or '' if not 0xe000 <= ord(letter) <= 0xf8ff).strip()


class FocalNavigation:
    """The page on top, named by stock's and the engine's tables."""

    def __init__(self, camera):
        self.camera, self.menu, self.graph = camera, camera.focalized_ui_menu, camera.menu_graph
        self.sections = camera.symbols.get('section_pages')
        self.shortcuts = self.graph.nodes[52]['address']

    # What the page shows

    def seen(self):
        """The settled publication while the page is open, else None. A live picker leaves the
        display to stock's live view and still publishes its options."""
        return self.menu.observed(self.camera.board)

    @staticmethod
    def text(value):
        return bytes(value.utf8).split(b'\0', 1)[0].decode('utf-8', 'replace')

    @staticmethod
    def picking(seen):
        return bool(seen.picker or seen.live_picker)

    def tabs(self):
        """(root kind, table address) of stock's tabs, in the rail's order."""
        return [(self.graph.root_by_address.get(row['child'], (None,))[0], row['child'])
                for row in self.graph.root_tab_rows()]

    def label(self, row):
        """The caption the page gives a table's row."""
        words = self.camera.board.read_memory(row['record'], 12, 0) if row['record'] else bytes(12)
        for offset in (4, 8):
            resource = int.from_bytes(bytes(words)[offset:offset + 4], 'little')
            if resource and (text := self.camera._menu_text(resource)):
                return caption(text)
        return ''

    def names(self, key):
        """The declaration names that can identify an engine row (xpp_menu_row_identity): an item's own,
        or the strings a linked XPP_MENU_ENTRY names, its identity among them."""
        mod = self.camera.mod_menu
        entry, page = key - mod.layout['entry_item'], key - mod.layout['page_item']
        if 0 <= entry < mod.word(mod.layout['first_item']):
            return self._entry_strings(entry)
        address = mod.entry_items().get(entry)
        count = mod.word(mod.layout['page_count'])
        if address is None and 0 <= page < count:
            address = mod._array('pages', count)[page]
        return [mod.items[address]['name']] if address in mod.items else []

    def _entry_strings(self, entry):
        symbols, graph = self.camera.symbols, self.graph
        start, end = symbols['__xpp_menu_entries_start'], symbols['__xpp_menu_entries_end']
        size = (end - start) // self.camera.word(self.camera.mod_menu.layout['first_item'])
        record = bytes(self.camera.board.read_memory(start + size * entry, size, 0))
        found = []
        for address in struct.unpack(f'<{size // 4}I', record):
            if extent := graph._extent_of(address):
                raw = bytes(self.camera.board.read_memory(address, min(64, extent[1] - address), 0))
                found.append(raw.split(b'\0', 1)[0].decode('latin-1'))
        return found

    def _tab_row(self, tab, matches):
        found = [row for row in self.graph.table(self.tabs()[tab][1])['rows'] if matches(row)]
        return found[0] if len(found) == 1 else None

    def shooting_row(self, label, tab=None):
        """The stock table and row of the grouped list's row with this caption, or None.

        Two tabs may list one caption: FILM SIMULATION is a row for photos and a row for movies.
        `tab` is the table of the rail tab beside the row, which tells them apart."""
        found = []
        for kind, address in self.tabs():
            if kind is None or address == self.shortcuts:
                continue  # MY MENU lists shortcuts to the other tabs' rows
            found += [(address, row) for row in self.graph.table(address)['rows'] if self.label(row) == label]
        if len(found) > 1:
            found = [(address, row) for address, row in found if address == tab]
        return found[0] if len(found) == 1 else None

    def focused_row(self, seen):
        """(table, row) behind the page's focused row, or None."""
        return self._named(seen, seen.focused)

    def _named(self, seen, row_id):
        tab = self._page_table(seen.tabs[seen.tab]) if seen.tab < len(seen.tabs) else None
        return self.native(row_id, caption(self.text(seen.focused_label)), tab)

    def native(self, row_id, label=None, tab=None):
        """(table, row) of stock's or the engine's tables behind a listed row's id, or None."""
        number, item = row_id & 0xffff, row_id >> 16
        if number == MIRROR:
            return self.shooting_row(label, tab) if label else None
        if STOCK_ROW_FIRST <= number < MOD_ROW_FIRST:
            tab = number - STOCK_ROW_FIRST
            row = self._tab_row(tab, lambda row: row['value'] == item)
            return None if row is None else (self.tabs()[tab][1], row)
        if MOD_ROW_FIRST <= number < SECTION_ROW_FIRST:
            tab, high = divmod(number - MOD_ROW_FIRST, 256)
            def named(row):
                return any((value >> 16 & 0xff, value & 0xffff) == (high, item)
                           for value in map(row_hash, self.names(row['value'])))
            row = self._tab_row(tab, named)
            return None if row is None else (self.tabs()[tab][1], row)
        if SECTION_ROW_FIRST <= number < MIRROR and self.sections:
            opener = self.camera.word(self.sections + 4 * (number - SECTION_ROW_FIRST))
            above = self.native(opener)
            if above is None or not above[1]['child']:
                return None
            section = self.camera.mod_menu.opened(above[1]['child'])
            rows = self.graph.table(section)['rows']
            return (section, rows[item]) if item < len(rows) else None
        return self._declared(row_id)

    @cached_property
    def _records(self):
        """{node: address} of the engine's records for declared nodes (fm_projection_a7.h): constant data."""
        visible, word = self.camera.symbols.get('FM_Projection_visible'), self.camera.word
        return {} if visible is None else {
            word(address + ITEM_CONTEXT): address for address in self.camera.mod_menu.items
            if word(address + ITEM_VISIBLE) & ~1 == visible & ~1}

    def _declared(self, row_id):
        """(table, row) of the engine's row for a declared node the page lists itself, or None."""
        mod = self.camera.mod_menu
        address = None if row_id >> 16 else self._records.get(row_id)
        if address is None or (key := mod.row_key(address)) is None:
            return None
        parent = mod.items[address]['parent_item']
        tables = [mod.table(parent)] if parent in mod.items else [table for _, table in self.tabs()]
        for table in filter(None, tables):
            for row in self.graph.table(table)['rows']:
                if row['value'] == key:
                    return table, row
        return None

    def _computed(self, seen, row_id):
        """(table, row) of a row computed while the camera runs, or None.

        Its id is the mod's own; the engine's record names the list and the row's place in it, plus one.
        Stock's table of the page is filled when stock opens it, so the rows come from the page itself."""
        mod, listed = self.camera.mod_menu, seen.rows[:seen.row_count]
        if row_id not in listed or not row_id >> 16 or len({row & 0xffff for row in listed}) != 1:
            return None
        records = [self._records.get(row_id & 0xffff | place + 1 << 16) for place in range(len(listed))]
        if records[0] is None:
            return None
        # The page also lists rows past the last record the build reserved; stock's menu has none for them.
        placed = [(row, 0) if address is None else (mod.row_key(address), mod.table(address) or 0)
                  for row, address in zip(listed, records)]
        rows = [dict(index=index, value=key, child=child, address=0, record=0)
                for index, (key, child) in enumerate(placed)]
        page = mod.table(mod.items[records[0]]['parent_item'])
        return (dict(self.graph.table(page), rows=rows), rows[list(listed).index(row_id)]) if page else None

    # The page in the form XPPMenuGraph.current gives stock's menu

    def state(self, seen):
        """What `XPPMenuGraph.current` would say of stock's menu with its cursor where the page's focus is.

        `table` is the table the focused row belongs to: in the grouped list it changes from section to
        section. On the rail it is stock's tab table. An open list's rows are the options it shows, by key.
        A page of no stock or engine table (a mod's own page) is named by its id and its rows' ids."""
        if self.picking(seen):
            return self._options(seen)
        if (state := self._option_list(seen)) is not None:
            return state
        if seen.rail:
            table = self.graph.table(self.graph.nodes[0]['address'])
            page = self._page_table(seen.tabs[seen.tab])
            found = [row['index'] for row in table['rows'] if row['child'] == page]
            return self._state(table, found[0]) if len(found) == 1 else self._own(seen)
        found = self.focused_row(seen)
        if found is None and (computed := self._computed(seen, seen.focused)) is not None:
            return self._state(computed[0], computed[1]['index'])
        return self._own(seen) if found is None else self._state(self.graph.table(found[0]), found[1]['index'])

    def _state(self, table, cursor):
        row = table['rows'][cursor]
        return dict(active=True, table=table, cursor=cursor, selected=row,
                    selected_label=self.graph.row_label(row) if row['record'] else None)

    @staticmethod
    def _plain(address, keys, parent=0):
        rows = [dict(index=index, value=key, child=0, address=0, record=0) for index, key in enumerate(keys)]
        return dict(address=address, menu_index=0, setting=0, rows_per_page=len(rows), flags_word=0,
                    parent=parent, children=0, records=0, table_id=0, rows=rows)

    def _own(self, seen):
        index = seen.focused_index
        if not 0 <= index < seen.row_count:
            return None
        return self._state(self._plain(seen.page, seen.rows[:seen.row_count]), index)

    def _options(self, seen):
        if seen.live_picker:
            row, keys, index = seen.live_row, None, seen.live_index
        else:
            row, keys, index = seen.picker_node, list(seen.option_keys[:seen.option_count]), seen.option_index
        found = self._named(seen, row) or self._computed(seen, row)
        child = found[1]['child'] if found else 0
        table = self.graph.table(child) if child else self._plain(row, keys or range(seen.live_count))
        if keys is not None and child:
            records = {entry['value']: entry for entry in table['rows']}
            # A checklist (DISP. CUSTOM SETTING) lists its rows' ids instead of stock's keys.
            keys = [key if key in records else self._checklist_key(child, key) for key in keys]
            table = dict(table, rows=[dict(records.get(key, dict(child=0, address=0, record=0)), index=at, value=key)
                                      for at, key in enumerate(keys)])
        elif seen.live_picker:
            at = [entry['index'] for entry in table['rows'] if entry['value'] == seen.live_key]
            index = at[0] if at else index
        return self._state(table, index) if 0 <= index < len(table['rows']) else None

    def _checklist_key(self, table, row_id):
        """Stock's key of a checklist row the page lists by id, or the id itself."""
        found = self.native(row_id)
        return found[1]['value'] if found is not None and found[0] == table else row_id

    def _option_list(self, seen):
        """The value list this body keeps itself (`FM_XppFocal_menuState`), over the row that opened it."""
        symbols, word = self.camera.symbols, self.camera.word
        if 'FM_XppFocal_menuState' not in symbols:
            return None
        fields = symbols['FM_XppFocal_menuState'] + 4 * MENU_STATE_OPTIONS
        key, count, index = (word(fields + 4 * at) for at in range(3))
        found = self.focused_row(seen) if key and count else None
        if found is None or not found[1]['child'] or not index < count:
            return None
        table = self.graph.table(found[1]['child'])
        own = symbols.get('xpp_focal_own_list')
        # The page's own list leaves out the rows stock hides; a list stock runs shows them all.
        raw = (struct.unpack(f'<{count}H', self.camera.board.read_memory(own + OWN_LIST_RAW, 2 * count, 0))
               if own is not None and word(own + OWN_LIST_COUNT) == count else range(count))
        if max(raw) >= len(table['rows']):
            return None
        return self._state(dict(table, rows=[dict(table['rows'][row], index=at) for at, row in enumerate(raw)]), index)

    def wheel(self):
        """The state of the FILM SIMULATION or WHITE BALANCE wheel over the live view, or None while it
        is closed (`Focalized_xt20LiveProbe`, `struct xt20_setting`; focalized-ui/xt20_image_quality.c)."""
        symbols, word = self.camera.symbols, self.camera.word
        if not {'Focalized_xt20LiveProbe', 'xt20_setting'} <= symbols.keys():
            return None
        page, _, count, index = (word(symbols['Focalized_xt20LiveProbe'] + 4 * at) for at in range(4))
        if not page or not index < count <= WHEEL_CHOICES:
            return None
        setting = symbols['xt20_setting']
        table = self._setting_table(word(setting))
        keys = [word(setting + 24 + 4 * at) for at in range(count)]
        rows = {row['value']: row for row in table['rows']}
        return self._state(dict(table, rows=[dict(rows.get(key, dict(child=0, address=0, record=0)), index=at, value=key)
                                             for at, key in enumerate(keys)]), index)

    def _setting_table(self, setting):
        """The option table of a stock setting that has a row on the image quality tab."""
        root = self.graph.nodes[self.graph.roots['roles']['shooting']]['address']
        found = [table for row in self.graph.table(root)['rows'] if row['child']
                 and (table := self.graph.table(row['child']))['setting'] == setting]
        if len(found) != 1:
            raise ValueError(f'No single image quality row opens setting {setting:#x}')
        return found[0]

    def _page_table(self, page):
        """The stock table of a rail page. SET UP and MY MENU have page ids of their own."""
        if page & 0xffff == STOCK_ROOT:
            return self.graph.nodes[page >> 16]['address']
        return self.graph.nodes[self.graph.roots['roles']['setup']]['address'] if page == SETUP_PAGE else self.shortcuts


class FocalMenuGraph(XPPMenuGraph):
    """Stock's menu graph whose current table and cursor are the page's while Focalized UI owns MENU."""

    focal = held = dynamic = None

    def arm(self, camera):
        self.focal = FocalNavigation(camera)
        address = camera.symbols.get('xpp_menu_dynamic_tables')
        size = camera.inventory.symbol_sizes.get('xpp_menu_dynamic_tables', 0)
        self.dynamic = None if address is None else range(address, address + size)

    def focal_page_list(self):
        """The page shows a value table as a page of rows, not as an option list (ISO, whose AUTO rows
        open an editor): its focused table is the setting's own."""
        if not self.focal_open() or (seen := self.focal.seen()) is None or self.focal.picking(seen):
            return False
        symbols = self.focal.camera.symbols
        own = symbols.get('xpp_focal_page_preview_property')
        return bool(own is not None and self.focal._option_list(seen) is None and self.focal.camera.word(own))

    def focal_open(self):
        """The page is open or opening. One hidden for a stock screen, or drawing stock's Q menu, leaves
        the menu to stock."""
        if self.focal is None:
            return False
        menu, board = self.focal.menu, self.focal.camera.board
        return menu.open(board) or menu.entering(board)

    def focal_page(self):
        """The focused row is on a page of no stock or engine table, a mod's own."""
        seen = self.focal.seen() if self.focal_open() else None
        return seen is not None and self.focal.focused_row(seen) is None

    def current(self):
        if not self.focal_open():
            self.held = None
            return super().current()
        if self.dynamic is not None:
            # A page the engine fills (a mod's XPP_MENU_DYN page, such as LOAD RECIPE) runs in stock's
            # menu: Focalized UI draws that table and its cursor, and publishes no page of its own.
            native = super().current()
            if native is not None and native['table']['address'] in self.dynamic:
                self.held = native
                return native
        self._tables.clear()
        if (state := self.focal.wheel()) is None and (seen := self.focal.seen()) is not None:
            state = self.focal.state(seen)
        if state is not None:
            self.held = state
        # Between two publications the page still shows the last one.
        return self.held
