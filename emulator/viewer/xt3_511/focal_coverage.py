"""Menu coverage of the X-T3 Focal menu: which declared lib/menu rows a native press opened, read from RAM.

The emulator adapter (`XT3Camera`) and the USB adapter (`XT3UsbCamera`) both call `observe()` before a
recorded press and `record(before, index)` after its effect settled, with the same memory reads.

What the page publishes (`Focalized_xt3MenuState`, focalized_ui_menu.MenuState) says where it is: tab,
depth, the open picker and its setting property. The rest is the menu model's own RAM, read the way
`Focalized_xppMenuListCount` (lib focal/xpp-menu-model) reaches a list:

- the tab's table key, `xt3_shown_keys[tab]` (xt3_menu_model.c), and its table from the stock key list
  (the target's `menu_layout.key_list`: u16 key, two pad bytes, the table pointer);
- the page's row path, `xt3_path` (xt3_menu_screen.c): at each level the path names a row among the rows
  stock lists, and that row's child is the next table. A caption table (property `page_id + p`, a page
  with a caption slot) stands for `xpp_menu_pages[p]`, as `xpp_menu_property_page` answers.

A list index is a table index only when the page listed every row of the table: the count the page
published when it showed that list (the SET UP tab's own list adds its FUJIMOD SET-UP row) must equal the
table's row count. A list left unresolved records nothing.

A press that brings a lib/menu page into view covers that page's menu surface (and an alias row that opened
it); a press that opens a picker on a lib/menu entry's setting property covers that entry's. This is the
lib/menu xpp rule (emulator/viewer/xpp/mod_menu.py `_input`) over the Focal page instead of stock's menu
node.

A press on a lib/menu command row (an `.activate` and no value, choices or page) covers its entry when the menu
model counts one more command run and names that entry (`Focalized_xt3MenuCommandRuns`, xt3_menu_model.c).

Focal's TONE CURVE editor (xt3_tone_curve.c) opens in place of the popup of the lib/menu entry whose row it was
opened on, and publishes that entry (`Focalized_xt3ToneCurveState.item`, 0 for a stock row). The press that opens it
covers that entry. The entry's two choices are the axes, HIGHLIGHT and SHADOW, as on stock's popup: the press that
closes the editor commits an axis when stock accepted every step taken in it and that axis alone kept a value other
than the one it opened with. DISP/BACK puts the opening values back, so a cancel commits nothing.

A press that closes an entry's picker while the page counts one more apply and no refusal commits the
choice it had focused: the option is that choice's key, which for a lib/menu entry's popup is the choice
index (lib/menu/xpp keys its popup rows by choice index). `verify_option` then runs a guide's illustrated
postconditions for the latest commit of an item, with the same record and checks as the other bodies'
(emulator/viewer/compiled_menu_evidence.py `verify_option`, tools/walkthroughs/options.py). Nothing here
writes memory or calls guest code.

In the X100VI look the shared menu stack publishes its own place and applies (`Focalized_observedMenuTree`). There a
press that counts one more apply commits the published key of the published row, when that row is a stock setting the
image adds options to (tools/walkthroughs/stock_choices.py), whose menu id both sides share.
"""
import json
import struct

from emulator.viewer.xpp.mod_menu import ModMenu
from emulator.viewer.xt3_511.static_symbols import local_symbols

KEY_SET_UP = 0x4e          # the X-T3's FOCAL_XP4_TAB_SET_UP (decomp/mods/targets/xt3-511.h)
VIRTUAL_FEATURES = 2       # XT3_VIRTUAL_FEATURES (xt3_menu_screen.c): the HIDE FEATURES list
MAX_ROWS = 64              # XT3_MENU_MAX_ROWS (xt3_menu_model.c)
KEY_LIST_ENTRIES = 512
ROUTE_DEPTH = 5            # nested lists `route` searches, the tab's own list included
LOCALS = {('xt3_menu_screen.c', 'xt3_path'), ('xt3_menu_model.c', 'xt3_shown_keys'),
          ('xt3_menu_model.c', 'xt3_shown_count'), ('menu_entries.c', 'page_caption_slots'),
          ('menu_entries.c', 'refused')}
TONE_EDITOR = 'Focalized_xt3ToneCurveState'
TONE_FIELDS = ('open', 'selected', 'highlight', 'shadow', 'saved_highlight', 'saved_shadow', 'apply_count', 'movie',
               'item')     # struct Focalized_Xt3ToneCurveState


def verify_option(camera, inventory, item, option, verify):
    """Run `verify(camera, guide)`, the illustrated postconditions of the latest commit of `item` (a symbol
    name) in the guide's `option_commits`, which must have committed `option`. Records the check in
    `option_checks`. Exceptions poison the run even if caught. Shared by the menu coverage observers that
    record `option_commits` (this X-T3 Focal page, the X-S10 stock menu)."""
    guide = camera.guide
    if guide._preparing:
        verify(camera, guide)
        return
    try:
        if not guide._recording or guide._inside_step:
            raise RuntimeError('Option verification requires a recorded walkthrough boundary')
        identity = inventory.items[inventory.symbols[item]]['identity']
        commits = guide.report.setdefault('option_commits', [])
        guide.report.setdefault('option_checks', [])
        matches = [i for i, event in enumerate(commits) if event['item'] == identity]
        if type(option) is not int or not matches or commits[matches[-1]]['option'] != option:
            raise ValueError('Option verification requires a matching native commit')
        commit_index = matches[-1]
        fixture_count = commits[commit_index]['fixture_count']
        if any('passed' in fixture for fixture in guide.report['fixtures'][fixture_count:]):
            raise ValueError('Option postconditions cannot use setup interventions')
        start, instructions = len(guide.report['steps']), camera.board.instructions
        verify(camera, guide)
        if any('passed' in fixture for fixture in guide.report['fixtures'][fixture_count:]):
            raise ValueError('Option postconditions cannot use setup interventions')
        if len(guide.report['steps']) <= start:
            raise ValueError('Option verification requires illustrated postconditions')
        if any(event['item'] == identity for event in commits[commit_index + 1:]):
            raise ValueError('Option changed during its postcondition test')
        guide.report['option_checks'].append(dict(commit_index=commit_index,
            step_start=start, step_end=len(guide.report['steps']),
            instructions_start=instructions, instructions_end=camera.board.instructions,
            fixture_count=len(guide.report['fixtures'])))
    except BaseException as error:
        guide._failures.append(error)
        raise


def set_up_key(target):
    """The SET UP tab's table key: the FOCAL_XP4_TAB_SET_UP fact the target's build compiles, or the X-T3's, whose
    facts are in its header."""
    key = target.get('defines', {}).get('FOCAL_XP4_TAB_SET_UP')
    return KEY_SET_UP if key is None else int(key, 0)


class Snapshot:
    """The page's published place, and its row path, at one moment."""

    def __init__(self, state, path):
        self.tab, self.depth, self.rows = state.tab, state.depth, state.rows
        self.picker, self.property, self.virt = state.picker, state.property, state.virt
        self.choice_key, self.apply_count, self.apply_refused = state.choice_key, state.apply_count, state.apply_refused
        self.listing = not (state.editor or state.busy)
        self.title = bytes(state.title).split(b'\0')[0].decode('utf-8', 'replace')
        self.path = tuple(path[:state.depth])
        # The caption of the focused row, kept for a HIDE FEATURES picker (its row is no lib/menu entry).
        self.focus = None
        if state.picker and state.virt == VIRTUAL_FEATURES and 0 <= state.row - state.top < state.window_count:
            self.focus = bytes(state.labels[state.row - state.top]).split(b'\0')[0].decode('utf-8', 'replace')

    def list_key(self):
        return self.tab, self.depth, self.path


class TreeSnapshot:
    """The X100VI look's last apply, as the menu stack published it at one moment."""

    def __init__(self, seen):
        self.applied_count, self.applied_node, self.applied_action, self.applied_key = (
            seen.applied_count, seen.applied_node, seen.applied_action, seen.applied_key)


# lib/menu/xpp/menu_entries.c: the page table IDs and the entry property a build compiles when its target
# overrides neither (XPP_MENU_PAGE_ID, XPP_MENU_ENTRY_PROPERTY).
LIBRARY_PAGE_ID, LIBRARY_ENTRY_PROPERTY = 0x7f40, 0x7f01


def menu_identities(target):
    """(page_id, entry_property) the build compiled: the target's reviewed `menu_layout.capacity`, else its
    XPP_MENU_* defines, else the library's own defaults, which the image of a target without either compiles."""
    capacity = target['menu_layout'].get('capacity')
    if capacity is not None:
        return int(capacity['page_id'], 16), int(capacity['entry_property'], 16)
    defines = target.get('defines', {})
    return (int(defines.get('XPP_MENU_PAGE_ID', hex(LIBRARY_PAGE_ID)), 16),
            int(defines.get('XPP_MENU_ENTRY_PROPERTY', hex(LIBRARY_ENTRY_PROPERTY)), 16))


class FocalMenuCoverage:
    """Coverage events for one camera adapter (`read(address, size)`, `board`, `focalized_ui_menu`, `guide`)."""

    @classmethod
    def for_camera(cls, camera, build, target):
        """The observer for a build with a catalog menu manifest and the X-T3 Focal menu, else None: a build
        without a menu manifest declares nothing to cover."""
        if camera.focalized_ui_menu is None or target is None:
            return None
        if 'menu_manifest' not in json.loads((build / 'manifest.json').read_bytes()):
            return None
        from tools.walkthroughs.inventory import Inventory
        return cls(camera, Inventory(build), target)

    def __init__(self, camera, inventory, target):
        self.camera, self.inventory = camera, inventory
        layout = target['menu_layout']
        self.table_bytes = int(layout['table_header']['size'], 16)
        self.row_end = int(layout['row_end'], 16)
        self.page_id, self.entry_property = menu_identities(target)
        self.set_up_key = set_up_key(target)
        self.key_list, self.key_stride = int(layout['key_list']['address'], 16), layout['key_list']['stride']
        if layout['key_list']['key_bytes'] != 2 or self.key_stride != 8:
            raise ValueError('The X-T3 Focal menu coverage reads a key list of u16 keys and table pointers')
        self.mod_menu = ModMenu(inventory, lambda address, size, core=0: camera.read(address, size),
                                table_bytes=self.table_bytes)
        self.locals = local_symbols(inventory.path('mods.elf'), LOCALS)
        self.command_runs = inventory.symbols.get('Focalized_xt3MenuCommandRuns')
        # A build whose editor publishes no item leaves the state shorter: nothing is observed there.
        published = getattr(inventory, 'symbol_sizes', {}).get(TONE_EDITOR) == 4 * len(TONE_FIELDS)
        self.tone_editor = inventory.symbols[TONE_EDITOR] if published else None
        self.tone_refused = False
        self.listed = {}  # list key -> the row count the page published for it
        self._unread = None  # (before, input index) of the last press whose result was not published yet

    # Reads

    def _local(self, source, name):
        address, size = self.locals[source, name]
        return self.camera.read(address, size)

    def _u32(self, address):
        return struct.unpack('<I', self.camera.read(address, 4))[0]

    def observe(self):
        """The page's place now (None while it is closed); remembers the row count of a list it shows. A TreeSnapshot
        while the X100VI look's menu is open and its publication is whole."""
        menu = self.camera.focalized_ui_menu
        if not menu.open(self.camera.board):
            return None
        if menu.tree_open(self.camera.board):
            seen = menu.observed(self.camera.board)
            if seen is None:
                return None
            seen = TreeSnapshot(seen)
            if self._unread is not None:
                (before, index), self._unread = self._unread, None
                self._commit_stock_row(before, seen, index)
            return seen
        snapshot = Snapshot(menu.state(self.camera.board), self._local('xt3_menu_screen.c', 'xt3_path'))
        snapshot.command = (0, 0) if self.command_runs is None else struct.unpack(
            '<II', self.camera.read(self.command_runs, 8))
        snapshot.tone = None if self.tone_editor is None else dict(zip(TONE_FIELDS, struct.unpack(
            '<2I4i3I', self.camera.read(self.tone_editor, 4 * len(TONE_FIELDS)))))
        if snapshot.listing and not snapshot.virt:
            self.listed[snapshot.list_key()] = snapshot.rows
        return snapshot

    def _rows(self, table):
        """(key, child) of a table's rows to the row-end key, or None for a header without rows or resources."""
        rows, resources = struct.unpack('<II', self.camera.read(table + 20, 8))
        if not rows or not resources:
            return None
        data = self.camera.read(rows, 8 * MAX_ROWS)
        found = []
        for index in range(MAX_ROWS):
            key, child = struct.unpack_from('<II', data, 8 * index)
            if key == self.row_end:
                return found
            found.append((key, child))
        raise ValueError(f'Menu table {table:#x} has no end row in {MAX_ROWS} rows')

    def _key_table(self, key):
        data = self.camera.read(self.key_list, self.key_stride * KEY_LIST_ENTRIES)
        for index in range(KEY_LIST_ENTRIES):
            entry, table = struct.unpack_from('<HxxI', data, self.key_stride * index)
            if not table:
                return None
            if entry == key:
                return table
        return None

    def _row_child(self, child):
        """Focalized_xppRowChild: a page caption table answers its page."""
        if not child:
            return None
        prop = struct.unpack('<H', self.camera.read(child + 4, 2))[0]
        p = prop - self.page_id
        count = self._u32(self.mod_menu.layout['page_count'])
        if 0 <= p < count and not self._u32(self.locals['menu_entries.c', 'refused'][0]):
            slots = self._local('menu_entries.c', 'page_caption_slots')
            if 2 * p + 2 <= len(slots) and struct.unpack_from('<H', slots, 2 * p)[0]:
                return self.mod_menu.page_tables + self.table_bytes * p
        return child

    def list_table(self, snapshot):
        """The table of the list the page shows, its tables from the tab down and the key of the row that
        opened it; None when RAM does not determine it exactly."""
        count = self._u32(self.locals['xt3_menu_model.c', 'xt3_shown_count'][0])
        keys = self._local('xt3_menu_model.c', 'xt3_shown_keys')
        if snapshot.tab >= min(count, len(keys)):
            return None
        tab_key = keys[snapshot.tab]
        table = self._key_table(tab_key)
        chain, opener = [table], None
        for level in range(snapshot.depth):
            rows = None if table is None else self._rows(table)
            listed = self.listed.get((snapshot.tab, level, snapshot.path[:level]))
            if rows is None or listed is None:
                return None
            if level == 0 and tab_key == self.set_up_key:
                listed -= 1  # the FUJIMOD SET-UP row ends the SET UP tab's own list
            shown = snapshot.path[level]
            if listed != len(rows) or shown >= len(rows):
                return None
            opener, child = rows[shown]
            table = self._row_child(child)
            if table is None or self._rows(table) is None:
                return None
            chain.append(table)
        return table, chain, opener

    def label(self, name):
        """The declared caption of the item `name` (a symbol name), or the name when it declares none."""
        return self.inventory.items[self.inventory.symbols[name]].get('label_text') or name

    def route(self, name):
        """Where the page lists the declared item `name` (a symbol name): (tab, hops, row), `tab` the rail index,
        `hops` the rows to open from the tab's own list and `row` the item's row. Each row is (table index, declared
        caption or None for a stock row, the row count of its table). Follows the tables the firmware links, tabs in
        rail order and breadth first below each. The open page read the tabs it shows. Reads RAM only."""
        address = self.inventory.symbols.get(name)
        if address not in self.inventory.items:
            raise LookupError(f'The build declares no menu item {name}')
        wanted = self.mod_menu.row_key(address)
        if wanted is None:
            raise LookupError(f'lib/menu/xpp placed no row for {name}')
        labels = {self.mod_menu.row_key(at): item.get('label_text') for at, item in self.inventory.items.items()}
        count = self._u32(self.locals['xt3_menu_model.c', 'xt3_shown_count'][0])
        keys = self._local('xt3_menu_model.c', 'xt3_shown_keys')
        seen = set()
        for tab, tab_key in enumerate(keys[:min(count, len(keys))]):
            level = [(self._key_table(tab_key), ())]
            for _ in range(ROUTE_DEPTH):
                following = []
                for table, hops in level:
                    if table is None or table in seen:
                        continue
                    seen.add(table)
                    try:
                        rows = self._rows(table) or []
                    except ValueError:  # longer than the page lists (a stock value list): no lib/menu row is in it
                        continue
                    for index, (key, child) in enumerate(rows):
                        row = index, labels.get(key), len(rows)
                        if key == wanted:
                            return tab, hops, row
                        following.append((self._row_child(child), hops + (row,)))
                level = following
        raise LookupError(f'No list of the Focal page holds the {name} row')

    # Coverage

    def _cover(self, address, index, **evidence):
        item = self.inventory.items.get(address)
        if item and 'menu' in item['surfaces']:
            self.camera.guide.interaction('menu', item['identity'], input_index=index, **evidence)

    def picker_entry(self, snapshot):
        """The declared lib/menu entry whose setting property the snapshot's open picker shows, or None."""
        if snapshot is None or isinstance(snapshot, TreeSnapshot) or not snapshot.picker:
            return None
        if snapshot.virt:
            return self._feature_row(snapshot)
        offset = snapshot.property - self.entry_property
        address = self.mod_menu.entry_items().get(offset // 2) if offset >= 0 and not offset % 2 else None
        return address if address in self.inventory.items else None

    def _feature_row(self, snapshot):
        """The declared fm_feature_row_<key> item of the HIDE FEATURES row whose SHOW/HIDE picker is open: the page
        lists the features itself (fm_feature_label_at), so the row is named by the caption it draws."""
        if snapshot.virt != VIRTUAL_FEATURES or not snapshot.focus:
            return None
        shown = snapshot.focus.lstrip(''.join(chr(c) for c in range(0xe000, 0xf900))).strip()
        found = [address for address, item in self.inventory.items.items()
                 if item['name'].startswith('fm_feature_row_') and self._label(item) == shown]
        return found[0] if len(found) == 1 else None

    def _cover_feature_page(self, snapshot, index):
        """lib/features' page item, in a build whose page lists the features itself: the stock list leaves that item
        out there (fm_features_listed_by_renderer), so this list is the only place the page has."""
        symbols = self.inventory.symbols
        if 'fm_features_listed_by_renderer' in symbols and 'fm_features_page_item' in symbols:
            self._cover(symbols['fm_features_page_item'], index, observation='focal-xt3-feature-list',
                        tab=snapshot.tab, path=list(snapshot.path), title=snapshot.title)

    def _label(self, item):
        """The caption string of a declared item (its label pointer's NUL-terminated text)."""
        cached = self.__dict__.setdefault('_labels', {})
        if item['address'] not in cached:
            text = bytes(self.camera.read(item['label'], 48)).split(b'\0')[0] if item.get('label') else b''
            cached[item['address']] = text.decode('utf-8', 'replace')
        return cached[item['address']]

    def picker_item(self):
        """The symbol name of the lib/menu item whose picker is open now, or None (a stock setting's picker)."""
        address = self.picker_entry(self.observe())
        return None if address is None else self.inventory.items[address]['name']

    def option_list(self):
        """The open picker of a declared lib/menu item in the shape the shared hero evidence reads (heroes.py
        observe_options): its choice indices, 2 for one the page lists as not allowed."""
        address = self.picker_entry(self.observe())
        if address is None:
            raise LookupError('No list of a declared lib/menu item is open')
        page = self.camera.focalized_ui_menu
        state, disabled = page.state(self.camera.board), page.disabled_choices(self.camera.board)
        return dict(pointer=address, owner_item=address, raw_items=[dict(value=at) for at in range(state.choices)],
                    item_statuses=[2 if at in disabled else 0 for at in range(state.choices)],
                    selected_item=dict(value=state.choice))

    def _commit(self, before, after, index):
        """An entry's picker closed by the press, with one more apply counted and none refused: its commit."""
        address = self.picker_entry(before)
        if (address is None or after is None or after.picker or after.apply_count != before.apply_count + 1
                or after.apply_refused != before.apply_refused):
            return
        item, guide = self.inventory.items[address], self.camera.guide
        if not item['choice_capacity']:
            return
        if not 0 <= before.choice_key < item['choice_count']:
            raise RuntimeError(f'{item["identity"]} applied choice key {before.choice_key}, outside its '
                               f'{item["choice_count"]} choices')
        guide.report.setdefault('option_commits', []).append(dict(
            item=item['identity'], option=before.choice_key, input_index=index,
            instructions=self.camera.board.instructions, fixture_count=len(guide.report['fixtures']),
            observation='focal-xt3-apply', property=hex(before.property), apply_count=after.apply_count))

    def _tone(self, before, after, index):
        """What one press did in Focal's TONE CURVE editor: the entry it opened on, or the one axis it kept."""
        was, now = before.tone, None if after is None else after.tone
        if was is None or now is None or not (was['open'] or now['open']):
            return
        if not was['open']:
            self.tone_refused = False
            item = self.inventory.items.get(now['item'])
            if item is not None:
                self._cover(now['item'], index, observation='focal-xt3-tone-editor', tab=after.tab,
                            path=list(after.path), title=after.title)
            return
        values = ('highlight', 'shadow')
        moved = sum(was[name] != now[name] for name in values)
        self.tone_refused |= moved != now['apply_count'] - was['apply_count']
        item, guide = self.inventory.items.get(was['item']), self.camera.guide
        if now['open'] or self.tone_refused or item is None or item['choice_count'] != len(values):
            return
        kept = [axis for axis, name in enumerate(values) if now[name] != now['saved_' + name]]
        if len(kept) != 1:
            return
        guide.report.setdefault('option_commits', []).append(dict(
            item=item['identity'], option=kept[0], input_index=index, instructions=self.camera.board.instructions,
            fixture_count=len(guide.report['fixtures']), observation='focal-xt3-tone-editor',
            opened_with=now['saved_' + values[kept[0]]], kept=now[values[kept[0]]], apply_count=now['apply_count']))

    def _commit_stock_row(self, before, after, index):
        """One more apply in the X100VI look, of a stock setting this image adds options to: its commit. The menu
        publishes one screen's parts through a frame, so the reading may come after the press (`_unread`)."""
        item = self.inventory.stock_rows.get(after.applied_node)
        if item is None or after.applied_count != before.applied_count + 1:
            return
        keys = item['native']['keys']
        if after.applied_key not in keys:
            raise RuntimeError(f'{item["identity"]} applied key {after.applied_key:#x}, none of its options')
        guide = self.camera.guide
        guide.report.setdefault('option_commits', []).append(dict(
            item=item['identity'], option=keys.index(after.applied_key), input_index=index,
            instructions=self.camera.board.instructions, fixture_count=len(guide.report['fixtures']),
            observation='focal-tree-apply', row=hex(after.applied_node), action=hex(after.applied_action),
            apply_count=after.applied_count))

    def verify_option(self, item, option, verify):
        """Run `verify(camera, guide)`, the illustrated postconditions of the latest commit of `item` (a symbol
        name), which must have committed `option`. Exceptions poison the run even if caught."""
        if self._unread is not None:
            self.observe()
        verify_option(self.camera, self.inventory, item, option, verify)

    def record(self, before, index):
        """The coverage events of the press at guide input `index`, between `before` and now."""
        after = self.observe()
        if isinstance(before, TreeSnapshot) or isinstance(after, TreeSnapshot):
            if index is not None and type(before) is type(after):
                self._commit_stock_row(before, after, index)
            elif index is not None and after is None and self.camera.focalized_ui_menu.tree_open(self.camera.board):
                self._unread = before, index
            return  # or the press opened, closed or changed the look
        if index is not None and before is not None:
            self._commit(before, after, index)
            self._tone(before, after, index)
        if index is None or before is None or after is None:
            return
        if after.virt:
            # Opening HIDE FEATURES covers the page item this list stands for, and a row's picker its feature item.
            if after.virt == VIRTUAL_FEATURES and after.listing and before.virt != VIRTUAL_FEATURES:
                self._cover_feature_page(after, index)
            if after.picker and not before.picker:
                address = self.picker_entry(after)
                if address is not None:
                    self._cover(address, index, observation='focal-xt3-feature-picker', tab=after.tab,
                                path=list(after.path), title=after.title)
            return
        if after.command[0] == before.command[0] + 1:
            self._cover(after.command[1], index, observation='focal-xt3-command', runs=after.command[0],
                        tab=after.tab, path=list(after.path), title=after.title)
        if after.depth and after.listing and after.list_key() != before.list_key():
            found = self.list_table(after)
            if found is not None:
                table, chain, opener = found
                owner = self.mod_menu.page_owner(table)
                if owner in self.inventory.items:
                    evidence = dict(observation='focal-xt3-list', list_table=hex(table),
                                    tables=[hex(t) for t in chain], path=list(after.path), tab=after.tab,
                                    title=after.title, row_key=hex(opener))
                    self._cover(owner, index, **evidence)
                    for alias, item in self.inventory.items.items():
                        if item['open_page'] == owner and self.mod_menu.row_key(alias) == opener:
                            self._cover(alias, index, **evidence)
        if after.picker and not before.picker:
            address = self.picker_entry(after)
            if address is not None:
                self._cover(address, index, observation='focal-xt3-picker', property=hex(after.property),
                            tab=after.tab, path=list(after.path), title=after.title)
