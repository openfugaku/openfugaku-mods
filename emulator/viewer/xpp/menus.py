"""Checked X-Processor Pro stock menu tables and their live cursor state.

Menu rows are identified by their firmware keys and setting IDs. This reader
does not resolve or guess the messages used for their labels.
"""
from hashlib import sha256
import struct

# Descriptor field names and the fact keys that carry their checked values.
FACT_FIELDS = dict(menu_id='node_index', setting_id='setting', rows_per_page='rows_per_page',
                   parent_pointer='parent', item_array='children', handlers_pointer='records',
                   table_id='table_id')
# The only descriptor fields a declared mod patch may replace: the row and resource pointers,
# with the fact keys that carry their original words.
POINTER_FIELDS = dict(item_array='children', handlers_pointer='records')
# The checked table header layouts, by size. X-T20 2.11 and X-T2 4.41 pack the setting ID into
# the high half of word 0; X-H1 2.15 adds a word, so the setting ID is the low half of word 1 and
# each later field moves 4 bytes. The header bytes no field names (the high halves of words 0
# and 1 on X-H1) come from the live header, which the fact's node digest confirms.
HEADER_LAYOUTS = {
    28: dict(menu_id=0, setting_id=2, rows_per_page=4, flags_word=8, parent_pointer=12,
             item_array=16, handlers_pointer=20, table_id=24),
    32: dict(menu_id=0, setting_id=4, rows_per_page=8, flags_word=12, parent_pointer=16,
             item_array=20, handlers_pointer=24, table_id=28),
}


def caption_resource(words):
    """The message ID that captions a row, from the first three words of its record.

    Word 0 is the page title, word 1 the row's short option label and word 2 its long name.
    A row with no short label (word 1 zero, as on SCREEN SET-UP) is captioned by its long name."""
    return words[1] or words[2]


class XPPMenuGraph:
    """Read a body's stock menu graph using its generated table contracts.

    `words` and `data` are a mod card's own declarations: the word patches it installs and the
    extents of the data objects it owns. Without them this is the strict stock reader. A declared
    word patch is admitted only where it replaces the row or resource pointer of a known table
    header (+16 and +20 in the 28-byte header, +20 and +24 in the 32-byte one), only with the
    original word it replaces, and only with a replacement pointer inside one of the declared
    extents; every row and record read through that pointer has to stay inside the extent."""

    def __init__(self, board, facts, labels=None, *, words=None, data=None):
        self.board = board
        self.labels = labels
        self.roots = self._fact(facts, 'menu_roots', 'menu_layout.roots')
        self.tree = self._fact(facts, 'menu_tree', 'menu_layout.tree')
        self.routes = self._fact(facts, 'menu_routes', 'menu_layout.routes')
        self.setting_names = self._fact(facts, 'menu_setting_names', 'menu_data.setting_names')
        # The cursor comes from its static locator or from the strict menu-stage differential.
        self.cursor_value = self._fact(facts, 'menu_cursor', ('state_hints.cursor', 'menu_probe.confirm'), int)
        remote = self._fact(facts, 'remote_menu', 'remote_runtime.locate')
        self.descriptor = self.tree['descriptor']
        # Keyed table rows and records, in the names this reader uses.
        self.layout = dict(table_bytes=self.descriptor.get('size'),
                           rows_offset=self.descriptor.get('children_offset'),
                           row_bytes=self.descriptor.get('child_bytes'),
                           row_key_offset=self.descriptor.get('row_key_offset'),
                           row_child_offset=self.descriptor.get('row_child_offset'),
                           records_offset=self.descriptor.get('records_offset'),
                           record_bytes=self.descriptor.get('record_bytes'),
                           end_key=self.descriptor.get('end_key'))
        self.cursor_base = self.tree['cursor_address']
        self.cursor_index_offset = self.cursor_value - self.cursor_base
        self.active_address = remote['menu_active_address']
        fields = self.descriptor.get('fields') or {}
        # {header word offset: fact key} of the two pointer words a mod patch may replace.
        self.pointer_fields = {fields.get(name): key for name, key in POINTER_FIELDS.items()}
        self.rows_word = fields.get('item_array')
        self.records_word = fields.get('handlers_pointer')
        self.nodes = {int(key): node for key, node in self.tree['nodes'].items()}
        self.root_by_address = {node['address']: (kind, node)
                               for kind, node in self.nodes.items()}
        self.dynamic_mymenu = {value for name, value in self.setting_names.items()
                               if name.startswith('UI_SETP_MYMENU')}
        self._tables = {}
        self._header_words = {address + offset: (address, offset)
                              for address in self.root_by_address for offset in self.pointer_fields}
        self._extents = self._owned_extents(data)
        self._replacements = self._declared_replacements(words)
        self._check_contracts()

    @staticmethod
    def _fact(facts, name, locator, expected_type=dict):
        locators = (locator,) if isinstance(locator, str) else locator
        row = facts.get(name)
        if (not isinstance(row, dict) or row.get('locator') not in locators
                or type(row.get('value')) is not expected_type):
            raise ValueError('Menu contract is unresolved: ' + name)
        return row['value']

    @staticmethod
    def _u32(value, what):
        """One declared number, read as a bounded u32."""
        if isinstance(value, str):
            try:
                value = int(value, 0)
            except ValueError:
                raise ValueError('The declared ' + what + ' is not a number') from None
        if type(value) is not int or not 0 <= value < 1 << 32:
            raise ValueError('The declared ' + what + ' is not a bounded u32')
        return value

    def _maybe_u32(self, value):
        """One declared address, or None where it cannot name a header word."""
        try:
            return self._u32(value, 'address')
        except ValueError:
            return None

    def _owned_extents(self, rows):
        """The declared mod data extents, as sorted disjoint [low, high) pairs."""
        extents = []
        for row in rows or ():
            if not isinstance(row, (list, tuple)) or len(row) != 2:
                raise ValueError('The declared mod data extent is not a pair')
            low = self._u32(row[0], 'mod data extent')
            high = self._u32(row[1], 'mod data extent')
            if high <= low:
                raise ValueError('The declared mod data extent is not a bounded range')
            extents.append((low, high))
        # ELF aliases may name the same object, and byte objects need not end
        # on a word boundary. Pointer alignment is checked at the patch itself.
        extents = sorted(set(extents))
        for (_, high), (low, _) in zip(extents, extents[1:]):
            if low < high:
                raise ValueError('The declared mod data extents overlap')
        return tuple(extents)

    def _extent_of(self, address):
        """The declared mod data extent that owns `address`, or None."""
        for low, high in self._extents:
            if low <= address < high:
                return low, high
        return None

    def _declared_replacements(self, words):
        """{known header address: {word offset: (old, new)}} from the card's declared word patches.

        Only patches of the row and resource pointer words of a known header are
        relevant here; hook branches, code and every other word patch are left to the audit's own
        checks."""
        found = {}
        for row in words or ():
            if not isinstance(row, dict):
                raise ValueError('The declared word patch is not a row')
            address = self._maybe_u32(row.get('address'))
            target = None if address is None else self._header_words.get(address)
            if target is None:
                continue
            header, offset = target
            fact = self.root_by_address[header][1]
            if row.get('kind') not in (None, 'word'):
                raise ValueError('The declared menu header patch is not a word patch')
            old = self._u32(row.get('old'), 'menu header patched word')
            new = self._u32(row.get('new'), 'menu header replacement')
            if old != fact[self.pointer_fields[offset]]:
                raise ValueError('The declared menu header patch does not match its original '
                                 'word')
            if new % 4 or not any(low <= new and new + 4 <= high for low, high in self._extents):
                raise ValueError('The declared menu header pointer is outside the mod data')
            patches = found.setdefault(header, {})
            if offset in patches:
                raise ValueError('The declared menu header word is patched twice')
            patches[offset] = (old, new)
        return found

    def _checked_header(self, fact, live, patches):
        """The 28-byte header the declared patches describe, rebuilt from the fact's own fields.

        The facts carry every descriptor field but the flags word; that word, and any header
        bytes no field names, come from the live header here, and the fact's node_sha256 has to
        confirm the complete original, so no field is trusted on its own. Only the declared
        pointer words are then replaced."""
        fields = self.descriptor['fields']
        sizes = self.descriptor['field_bytes']
        original = bytearray(live)
        for name, offset in fields.items():
            size = sizes.get(name, 4)
            if name == 'flags_word':
                continue
            value = fact.get(FACT_FIELDS[name])
            if type(value) is not int or not 0 <= value < 1 << (8 * size):
                raise ValueError('Menu fact does not fit its checked header field')
            original[offset:offset + size] = value.to_bytes(size, 'little')
        if sha256(original).hexdigest() != fact['node_sha256']:
            raise ValueError('Menu facts do not rebuild their checked header')
        expected = bytearray(original)
        for offset, (old, new) in patches.items():
            if int.from_bytes(original[offset:offset + 4], 'little') != old:
                raise ValueError('The declared menu header patch does not match its original '
                                 'word')
            expected[offset:offset + 4] = new.to_bytes(4, 'little')
        return bytes(expected)

    def _check_contracts(self):
        layout = self.layout
        fields = self.descriptor['fields']
        size = self.descriptor.get('size')
        expected_fields = HEADER_LAYOUTS.get(size)
        if (expected_fields is None or self.roots.get('roots_layout') != 'keyed'
                or self.tree.get('roots_layout') != 'keyed'
                or self.roots.get('roots_address') != self.tree.get('roots_address')
                or self.roots.get('root_count') != self.tree.get('root_count')
                or self.tree.get('root_count') != len(self.nodes)
                or self.descriptor.get('field_bytes') != dict(menu_id=2, setting_id=2)
                or fields != expected_fields
                or layout != dict(table_bytes=size, rows_offset=expected_fields['item_array'],
                                  row_bytes=8, row_key_offset=0, row_child_offset=4,
                                  records_offset=expected_fields['handlers_pointer'],
                                  record_bytes=48,
                                  end_key=0x7ffffffe)
                or self.cursor_index_offset != 8):
            raise ValueError('Stock menu facts do not describe the checked XPP layout')
        if (not isinstance(self.cursor_base, int) or self.cursor_base <= 0
                or not isinstance(self.active_address, int) or self.active_address <= 0):
            raise ValueError('Stock menu cursor is not located')
        for kind, node in self.nodes.items():
            if (node.get('kind') != kind
                    or type(node.get('node_index')) is not int or not 0 <= node['node_index'] <= 0xffff
                    or type(node.get('address')) is not int or node['address'] <= 0
                    or not 0 <= node.get('row_count', -1) <= 1024):
                raise ValueError('Keyed menu root has an invalid identity')
        if len(self.root_by_address) != len(self.nodes):
            raise ValueError('Keyed menu roots do not have unique table addresses')
        shooting = self.roots['roles']['shooting']
        route = self.routes['root_routes'].get(str(shooting))
        tabs = self.nodes.get(0)
        if (route is None or route.get('entry') != 'shooting_menu' or tabs is None
                or not any(row['value'] == route.get('tab')
                           and row['child'] == self.nodes[shooting]['address']
                           for row in self._table(tabs['address'])['rows'])):
            raise ValueError('Shooting page is not bound through its checked tab row')

    def _read(self, address, size):
        if (type(address) is not int or type(size) is not int or size < 0
                or address <= 0 or address + size > 1 << 32):
            raise ValueError('Menu read is outside its bounded address space')
        raw = bytes(self.board.read_memory(address, size, 0))
        if len(raw) != size:
            raise ValueError('Truncated stock menu data')
        return raw

    def _table(self, address):
        if address in self._tables:
            return self._tables[address]
        if type(address) is not int or address <= 0 or address % 4:
            raise ValueError('Menu table pointer is null or unaligned')
        descriptor = self.descriptor
        header = self._read(address, descriptor['size'])
        changes = self._replacements.get(address, {})

        def field(name):
            offset = descriptor['fields'][name]
            width = descriptor['field_bytes'].get(name, 4)
            return int.from_bytes(header[offset:offset + width], 'little')

        node = dict(address=address, menu_index=field('menu_id'),
                    setting=field('setting_id'), rows_per_page=field('rows_per_page'),
                    flags_word=field('flags_word'), parent=field('parent_pointer'),
                    children=field('item_array'), records=field('handlers_pointer'),
                    table_id=field('table_id'), rows=[])
        if node['rows_per_page'] > 1024:
            raise ValueError('Menu page extent exceeds its bound')

        known = self.root_by_address.get(address)
        if known is not None:
            _, fact = known
            expected = self._checked_header(fact, header, changes)
            if (node['menu_index'] != fact['node_index'] or node['setting'] != fact['setting']
                    or node['rows_per_page'] != fact['rows_per_page']
                    or node['parent'] != fact['parent']
                    or node['table_id'] != fact['table_id']
                    or header != expected):
                raise ValueError('Live menu root differs from its checked fact')

        # These option tables describe dynamic MYMENU contents. They are not
        # stock navigation targets, so stop before reading or following rows.
        if node['setting'] in self.dynamic_mymenu:
            node['dynamic_mymenu'] = True
            self._tables[address] = node
            return node

        children, records = node['children'], node['records']
        child_bytes = bytearray()
        if children:
            extent = self._extent_of(children) if self.rows_word in changes else None
            if self.rows_word in changes and extent is None:
                raise ValueError('The declared menu rows are outside the mod data')
            seen = set()
            checked_stock_rows = known is not None and self.rows_word not in changes
            for index in range(1025):
                at = children + index * self.layout['row_bytes']
                if extent is not None and at + self.layout['row_bytes'] > extent[1]:
                    raise ValueError('Menu rows leave their declared mod data before their '
                                     'terminator')
                raw = self._read(at, self.layout['row_bytes'])
                child_bytes.extend(raw)
                key = int.from_bytes(raw[self.layout['row_key_offset']:
                                         self.layout['row_key_offset'] + 4], 'little')
                child = int.from_bytes(raw[self.layout['row_child_offset']:
                                           self.layout['row_child_offset'] + 4], 'little')
                if key == self.layout['end_key']:
                    break
                # A stock root can reuse a key. Its row digest still binds the
                # entire sequence, and a route by key must remain unambiguous.
                if index == 1024 or (key in seen and not checked_stock_rows):
                    raise ValueError('Unbounded or duplicate-key menu rows')
                seen.add(key)
                node['rows'].append(dict(index=index, value=key, child=child,
                    address=children + index * self.layout['row_bytes'] + self.layout['row_child_offset'],
                    record=records + index * self.layout['record_bytes'] if records else 0))
            else:
                raise ValueError('Menu rows lack their bounded terminator')
        if records and node['rows']:
            size = len(node['rows']) * self.layout['record_bytes']
            if self.records_word in changes:
                extent = self._extent_of(records)
                if extent is None or records + size > extent[1]:
                    raise ValueError('Menu records leave their declared mod data')
            record_bytes = self._read(records, size)
        else:
            record_bytes = b''
        if known is not None:
            fact = known[1]
            rows_digest = sha256(child_bytes).hexdigest() if children else None
            if self.rows_word not in changes and (len(node['rows']) != fact['row_count']
                                      or rows_digest != fact['children_sha256']):
                raise ValueError('Live stock menu rows differ from their checked facts')
            if self.records_word not in changes and sha256(record_bytes).hexdigest() != fact['records_sha256']:
                raise ValueError('Live stock menu records differ from their checked facts')
        self._tables[address] = node
        return node

    def text(self, resource):
        """The caption of one native message ID, or None where the decoder cannot resolve it.

        The language catalog is the table of 8-byte records (a halfword, the variant count, a byte
        and the pointer to the string's metrics) that the pointer cell declared in the catalog's
        `native_menu.labels` selects; the first metrics word points to the NUL-terminated UTF-16
        caption. Flagged IDs (0xff000000 and above) and records that are not loaded resolve to None."""
        if self.labels is None or type(resource) is not int or not 0 < resource < 0x10000:
            return None
        try:
            base = int.from_bytes(self._read(self.labels['catalog_pointer'], 4), 'little')
            if not base or base % 4:
                return None
            _, variants, _, metrics = struct.unpack('<hbBI', self._read(base + resource * 8, 8))
            if variants < 1 or not metrics:
                return None
            pointer = int.from_bytes(self._read(metrics, 4), 'little')
            if not pointer:
                return None
            units = []
            for index in range(256):
                code = int.from_bytes(self._read(pointer + 2 * index, 2), 'little')
                if not code:
                    break
                units.append(code)
            else:
                return None
            letters = [code - 0xe100 if 0xe100 <= code <= 0xe1ff else code
                       for code in units if not 0xf000 <= code <= 0xf8ff]
            return struct.pack('<%dH' % len(letters), *letters).decode('utf-16-le').strip() or None
        except (ValueError, UnicodeError, struct.error):
            return None

    def row_label(self, row):
        """The caption of a table row: the second word of its 48-byte record, or the third
        where the second is zero (a setting row with no short option label, which the
        SCREEN SET-UP rows are: their third word names FRAMING GUIDELINE, DISP. CUSTOM
        SETTING; X-T2 4.41 and X-T20 2.11 boards). caption_resource states the rule."""
        if not row.get('record'):
            return None
        words = struct.unpack('<3I', self._read(row['record'], 12))
        return self.text(caption_resource(words))

    def root_tab_rows(self):
        """The rows of stock's tab table (root kind 0), in stock's order."""
        return self._table(self.nodes[0]['address'])['rows']

    def table(self, address):
        """The menu table at ``address``, read live (setting, rows and the rest of ``_table``)."""
        self._tables.pop(address, None)
        return self._table(address)

    def tab_row(self, root_kind):
        """(tab value, row index) of the tab-table row that opens a root page."""
        tabs = self._table(self.nodes[0]['address'])
        found = [(row['value'], row['index']) for row in tabs['rows']
                 if row['child'] == self.nodes.get(root_kind, {}).get('address')]
        declared = [int(tab) for tab, rows in self.routes['tab_rows'].items()
                    if any(row['child'] == root_kind and row['root'] == 0 for row in rows)]
        if len(found) != 1 or declared != [found[0][0]]:
            raise ValueError('Menu root is not one declared tab page: ' + str(root_kind))
        if self._table(self.nodes[root_kind]['address']).get('dynamic_mymenu'):
            raise ValueError('Dynamic MYMENU pages are not supported')
        return found[0]

    def current_location(self):
        """Read the active native table pointer and cursor without decoding its rows."""
        active = self._read(self.active_address, 1)[0]
        if active not in (0, 1):
            raise ValueError('Menu active flag is outside its boolean range')
        if not active:
            return None
        address = int.from_bytes(self._read(self.cursor_base, 4), 'little')
        index = int.from_bytes(self._read(self.cursor_base + self.cursor_index_offset, 4), 'little')
        if not address:
            raise ValueError('Marks its menu active without a table pointer')
        return address, index

    def current(self):
        # Mod tables are rebuilt while the menu runs: every observation reads the live rows.
        self._tables.clear()
        location = self.current_location()
        if location is None:
            return None
        address, index = location
        node = self._table(address)
        if node.get('dynamic_mymenu'):
            raise ValueError('Dynamic MYMENU rows are not a supported stock menu')
        if index >= len(node['rows']):
            raise ValueError('Menu cursor is outside the current table')
        return dict(active=True, table=node, cursor=index, selected=node['rows'][index],
                    selected_label=self.row_label(node['rows'][index]))

    def follow_setting_path(self, root_kind, setting_id, row_keys, *, table_id):
        """Follow one caller-supplied, numeric route through checked row edges."""
        if (type(root_kind) is not int or type(setting_id) is not int
                or type(table_id) is not int):
            raise ValueError('Stock menu route requires numeric table identities')
        if setting_id in self.dynamic_mymenu:
            raise ValueError('Dynamic MYMENU settings are not supported')
        root = self.nodes.get(root_kind)
        if root is None:
            raise ValueError('Stock menu root is not in the keyed contract')
        if (not isinstance(row_keys, (list, tuple)) or not row_keys or len(row_keys) > 12
                or any(type(key) is not int or not 0 <= key < 0x7ffffffe for key in row_keys)
                or type(table_id) is not int or not 0 <= table_id <= 0xffffffff):
            raise ValueError('Stock menu route requires bounded numeric row and table IDs')
        address = root['address']
        for key in row_keys:
            node = self._table(address)
            if node.get('dynamic_mymenu'):
                raise ValueError('Dynamic MYMENU rows are not supported')
            rows = [row for row in node['rows'] if row['value'] == key]
            if len(rows) != 1 or not rows[0]['child']:
                raise ValueError('Stock menu route is not one checked child row')
            address = rows[0]['child']
        target = self._table(address)
        if target.get('dynamic_mymenu'):
            raise ValueError('Dynamic MYMENU rows are not supported')
        if target['setting'] != setting_id or target['table_id'] != table_id:
            raise ValueError('Route reached a different native setting table identity')
        return tuple(row_keys), target
