"""Locate X-Processor 4 stock menu tables from the menu table id name pool.

The `UI_MENU_TBLID_*` enum is recovered from its own string returns
(`menu_core.enum_names`, anchored on its first name). Its values index an array
of pointers to 0x20-byte table headers whose last word repeats the id. The
array is found by voting: every aligned word that points at a header-sized
range votes for `site - 4 * id`, where `id` is that range's last word. The
headers are checked as `menu_table_header` checks the X-T30's, without its
pinned array, count or SET-UP address. A body may leave ids inside the enum
without a name string (X-Pro3 2.00 returns none for 13 of its ids); such a
table still needs its header in the array and stays in the result without a
name.

A reviewed sibling's table header, row list or resource list maps to the
target through the table names: the reference header's name selects the
target header, which must agree on kind (the mapped kind, or one the target
split from it: `split_kinds`), rows per page, parent table name and the setting
name of its property (`menu_data.setting_names` on both bodies).
Kinds are compared only when both headers carry one. An X-Processor Pro body
passes its reviewed `menu_layout.table_header` (`declared_header`): the X-T2
4.41's 28-byte header has no kind and keeps its id at +0x18, while the X-H1
2.15 uses the 32-byte header above.
A row or resource list is the one pointer that every target counterpart of
the reference tables sharing it carries (a table the target lacks is listed). Static inspection only; nothing here
executes guest code.
"""
from collections import Counter
import struct

import numpy as np

ANCHOR = 'UI_MENU_TBLID_UIMENUCOM_RECMENU_TAB_TBL'
PREFIX = 'UI_MENU_TBLID_'
NODE_BYTES = 0x20
CHILD_BYTES = 8
RECORD_WORDS = 12
END_KEY = 0x7FFFFFFE
MAX_ROWS = 256
MAX_KIND = 0xF
ID_OFFSET = 0x1C
FIELD_NAMES = ('index', 'kind', 'flags', 'property', 'reserved', 'rows_per_page',
               'page', 'parent', 'rows', 'resources', 'id')
HEADER = struct.Struct('<HBBHHIIIIII')
# Declared field types (menu_layout.table_header) and the names this module reads them by.
FIELD_FORMATS = dict(u8='B', u16='H', u32='I', rows='I', resources='I')
FIELD_ALIASES = dict(zero='page')
REQUIRED_FIELDS = ('index', 'property', 'rows_per_page', 'parent', 'rows', 'resources', 'id')
# The published `menu_tree` descriptor fields (menu_table_header.FIELDS).
FIELDS = dict(menu_id=0x00, type_code=0x02, setting_id=0x04, rows_per_page=0x08,
              flags_word=0x0c, parent_pointer=0x10, item_array=0x14, handlers_pointer=0x18)
# The descriptor fields narrower than a word (menu_table_header.FIELD_BYTES).
FIELD_BYTES = dict(menu_id=2, type_code=1, setting_id=2)
LOCATOR = 'xp4_menu_tables'
# A reference kind's counterpart is the target kind that at least this share of
# the two bodies' same-named tables carry. X-T4 2.12 renumbered the kind enum
# against X-T3 5.11 and X-T30 2.01 (3->5, 4->7, 5->8, 6->3, 7->4, 8->9, 9->10;
# 0, 1 and 2 unchanged); a table whose kind leaves the mapping changed type.
KIND_AGREEMENT = 0.9
SPLIT_MINIMUM = 5


def table_ids(corpus):
    """{table name: id} of the body's `UI_MENU_TBLID_*` enum."""
    from .menu_core import enum_names
    names = {name: value for name, value in enum_names(corpus, ANCHOR).items() if name.startswith(PREFIX)}
    if not names or names.get(ANCHOR) != 0:
        raise ValueError(f'{corpus.entry["id"]}: the {ANCHOR} enum does not start at 0')
    if len(set(names.values())) != len(names):
        raise ValueError(f'{corpus.entry["id"]}: two table names share an id')
    return names


class Layout:
    """One body's table header: its size, the id word's offset and a reader of every field."""

    def __init__(self, size, fields):
        self.size = size
        self.fields = fields
        self.id_offset = next(offset for name, offset, _ in fields if name == 'id')
        missing = sorted(set(REQUIRED_FIELDS) - {name for name, _, _ in fields})
        if missing:
            raise ValueError('menu table header lacks ' + ', '.join(missing))

    def unpack(self, data):
        return {name: struct.unpack_from('<' + code, data, offset)[0] for name, offset, code in self.fields}


XP4_LAYOUT = Layout(NODE_BYTES, tuple((name, struct.calcsize('<' + HEADER.format[1:index + 1]), code)
                                      for index, (name, code) in enumerate(zip(FIELD_NAMES, HEADER.format[1:]))))


def declared_header(table_header):
    """The Layout of a reviewed `menu_layout.table_header` block."""
    fields = tuple((FIELD_ALIASES.get(field['name'], field['name']), int(field['offset']),
                    FIELD_FORMATS[field['type']]) for field in table_header['fields'])
    return Layout(int(table_header['size'], 0), fields)


def _array(corpus, count, layout=XP4_LAYOUT):
    """The start of the header pointer array, by votes of each pointer's id."""
    regions = [(base, np.frombuffer(data[:len(data) // 4 * 4], dtype='<u4'), len(data))
               for base, data in corpus.regions]
    votes = {}
    for base, words, _ in regions:
        sites = np.nonzero(words % 4 == 0)[0]
        values = words[sites].astype(np.int64)
        for other, other_words, size in regions:
            inside = (values >= other) & (values + layout.size <= other + size)
            ids = other_words[(values[inside] + layout.id_offset - other) // 4].astype(np.int64)
            valid = ids < count
            starts = base + 4 * sites[inside][valid].astype(np.int64) - 4 * ids[valid]
            for start, number in zip(*np.unique(starts, return_counts=True)):
                votes[int(start)] = votes.get(int(start), 0) + int(number)
    if not votes:
        raise ValueError(f'{corpus.entry["id"]}: no word array points at table headers')
    ranked = sorted(votes.items(), key=lambda item: -item[1])
    if len(ranked) > 1 and ranked[1][1] * 2 > ranked[0][1]:
        raise ValueError(f'{corpus.entry["id"]}: two table arrays tie: {ranked[0][0]:#x} and {ranked[1][0]:#x}')
    return ranked[0][0]


def _rows(corpus, pointer):
    """(key, child) rows of one list, up to its terminator, or None past the bound."""
    rows = []
    for index in range(MAX_ROWS):
        key, child = struct.unpack('<II', corpus.read(pointer + index * CHILD_BYTES, CHILD_BYTES))
        if key == END_KEY:
            return rows
        if key > END_KEY or child % 4:
            raise ValueError(f'menu row {index} at {pointer:#x} is not a key/pointer pair')
        rows.append((key, child))
    return None


def _records(corpus, pointer):
    """Refuse resources whose first three records do not repeat at a 12-word stride."""
    words = struct.unpack('<%dI' % (3 * RECORD_WORDS), corpus.read(pointer, 3 * RECORD_WORDS * 4))
    if not (words[0] == words[RECORD_WORDS] == words[2 * RECORD_WORDS]) or words[1] == words[RECORD_WORDS + 1]:
        raise ValueError(f'menu resources at {pointer:#x} do not repeat at a 12-word stride')


def tables(corpus, layout=XP4_LAYOUT):
    """The checked table array: address, count, names and headers by id."""
    def locate():
        if corpus.entry['cpu']['arch'] != 'arm32':
            raise ValueError('The XP4 menu table header is an ILP32 contract')
        names = table_ids(corpus)
        # The enum's ids, named or not: an unnamed id still owns an array slot.
        span = max(names.values()) + 1
        array = _array(corpus, span, layout)
        nodes = {}
        for ordinal in range(span):
            pointer = corpus.words(array + 4 * ordinal, 1)[0]
            try:
                fields = layout.unpack(corpus.read(pointer, layout.size)) if pointer % 4 == 0 else None
            except ValueError:
                fields = None
            if fields is None or fields['id'] != ordinal:
                break
            nodes[ordinal] = dict(fields, address=pointer)
        count = len(nodes)
        by_name = {value: name for name, value in names.items()}
        if span - count > 1 or (span - count == 1 and not by_name.get(count, '').endswith('_MAX')):
            raise ValueError(f'{corpus.entry["id"]}: {count} headers carry their ordinal of '
                             f'{span} table ids')
        addresses = {node['address'] for node in nodes.values()}
        if len(addresses) != count:
            raise ValueError(f'{corpus.entry["id"]}: the table array repeats a header')
        for ordinal, node in nodes.items():
            if node.get('flags') or node.get('reserved') or node.get('kind', 0) > MAX_KIND:
                raise ValueError(f'menu table {ordinal} has an unproved flag, reserved word or kind')
            if node['rows_per_page'] > MAX_ROWS:
                raise ValueError(f'menu table {ordinal} has an unbounded page size')
            if node['parent'] and node['parent'] not in addresses:
                raise ValueError(f'menu table {ordinal} names a parent outside the array')
            if bool(node['rows']) != bool(node['resources']):
                raise ValueError(f'menu table {ordinal} names one table without the other')
            if node['rows'] and not node['rows_per_page']:
                raise ValueError(f'menu table {ordinal} lists rows without a page size')
            # A list (kind 0) ends in END_KEY; a header without a kind field is not checked here.
            if node['rows'] and node.get('kind') == 0 and _rows(corpus, node['rows']) is None:
                raise ValueError(f'menu table {ordinal} has no row terminator')
        return dict(array=array, count=count, names={by_name[o]: o for o in nodes if o in by_name}, nodes=nodes,
                    by_address={node['address']: o for o, node in nodes.items()})
    key = 'xp4_menu_tables' if layout is XP4_LAYOUT else ('xp4_menu_tables', layout.size, layout.fields)
    return corpus.cached(key, locate)


def descriptor(corpus):
    """The `menu_tree` value: the checked 0x20-byte header descriptor."""
    found = tables(corpus)
    setup = found['nodes'].get(found['names'].get(PREFIX + 'UIMENUCOM_SETUP_TBL'))
    if setup is None or not setup['resources']:
        raise ValueError('The SET-UP table is absent from the menu table array')
    _records(corpus, setup['resources'])
    return dict(descriptor=dict(size=NODE_BYTES, pointer_bytes=4, child_bytes=CHILD_BYTES,
                                record_bytes=RECORD_WORDS * 4, end_key=END_KEY, fields=FIELDS,
                                field_bytes=FIELD_BYTES))


def kind_mapping(left, right):
    """{reference kind: target kind} that at least KIND_AGREEMENT of the same-named tables carry."""
    counts = {}
    if any('kind' not in found['nodes'][o] for found in (left, right) for o in found['names'].values()):
        return {}  # one layout has no kind field
    for name, ordinal in left['names'].items():
        if name in right['names']:
            source = left['nodes'][ordinal]['kind']
            counts.setdefault(source, Counter())[right['nodes'][right['names'][name]]['kind']] += 1
    mapping = {}
    for source, targets in counts.items():
        target, count = targets.most_common(1)[0]
        if count >= KIND_AGREEMENT * sum(targets.values()):
            mapping[source] = target
    return mapping


def split_kinds(left, right, mapping):
    """{target kind: reference kind} for target kinds that are no agreed counterpart but that only
    one reference kind's same-named tables carry, at least SPLIT_MINIMUM times: the target split a
    kind. The X-S10 3.11 files 11 tables (the Fn set lists, the film bracket values, language)
    under kind 11; the 9 the X-T3 5.11 also has are kind 4 there, whose other tables are the
    X-S10's kind 8."""
    sources = {}
    for name, ordinal in left['names'].items():
        if name in right['names']:
            target_node, reference_node = right['nodes'][right['names'][name]], left['nodes'][ordinal]
            if 'kind' not in target_node or 'kind' not in reference_node:
                continue  # a header without a kind (X-Processor Pro's declared header) has nothing to split
            sources.setdefault(target_node['kind'], Counter())[reference_node['kind']] += 1
    agreed = set(mapping.values())
    return {target: next(iter(found)) for target, found in sources.items()
            if target not in agreed and len(found) == 1 and sum(found.values()) >= SPLIT_MINIMUM
            and next(iter(found)) in mapping}


class Tables:
    """A reviewed sibling's tables against a target's, by table name."""

    def __init__(self, reference, target, layouts=(XP4_LAYOUT, XP4_LAYOUT)):
        from . import menu_data
        self.reference, self.target = reference, target
        self.left, self.right = tables(reference, layouts[0]), tables(target, layouts[1])
        self.left_settings = {value: name for name, value in menu_data.setting_names(reference).items()}
        self.right_settings = {value: name for name, value in menu_data.setting_names(target).items()}
        self.left_names = {o: name for name, o in self.left['names'].items()}
        self.kinds = kind_mapping(self.left, self.right)
        self.split = split_kinds(self.left, self.right, self.kinds)

    def _name(self, found, address):
        if not address:
            return None
        ordinal = found['by_address'][address]
        name = next((name for name, o in found['names'].items() if o == ordinal), None)
        if name is None:
            raise ValueError(f'table id {ordinal} at {address:#x} has no name')
        return name

    def counterpart(self, name):
        """The target header of one reference table name, after its contract."""
        if name not in self.right['names']:
            raise ValueError(f'{self.target.entry["id"]} has no {name}')
        left = self.left['nodes'][self.left['names'][name]]
        right = self.right['nodes'][self.right['names'][name]]
        compare_kinds = 'kind' in left and 'kind' in right
        if compare_kinds:
            expected = self.kinds.get(left['kind'])
            if expected is None:
                raise ValueError(f'{name}: kind {left["kind"]} has no agreed counterpart kind')
            if right['kind'] != expected and self.split.get(right['kind']) != left['kind']:
                raise ValueError(f'{name}: kind {left["kind"]} maps to {expected} but the table has kind '
                                 f'{right["kind"]}')
        if left['rows_per_page'] != right['rows_per_page']:
            raise ValueError(f'{name}: rows_per_page {left["rows_per_page"]} differs from {right["rows_per_page"]}')
        try:
            lp, rp = self._name(self.left, left['parent']), self._name(self.right, right['parent'])
        except ValueError as error:
            raise ValueError(f'{name}: parent {error}') from None
        renamed = {}
        if lp != rp:
            renamed = self.renamed_parent(name, lp, rp)
        ls = self.left_settings.get(left['property']) if left['property'] else None
        rs = self.right_settings.get(right['property']) if right['property'] else None
        if ls != rs or (left['property'] and ls is None):
            raise ValueError(f'{name}: property {left["property"]:#x} ({ls}) differs from '
                             f'{right["property"]:#x} ({rs})')
        if bool(left['rows']) != bool(right['rows']):
            raise ValueError(f'{name}: one body lists rows and the other none')
        kinds = {} if not compare_kinds or left['kind'] == right['kind'] else dict(
            reference_kind=left['kind'], kind=right['kind'])
        return right, dict(table=name, property=right['property'], setting=rs, parent=rp, **kinds, **renamed)

    def renamed_parent(self, name, lp, rp):
        """Evidence that the target renamed a table's parent, or a refusal.

        The parents differ by name. That passes only when the reference parent's name
        is absent on the target and the target parent has the reference parent's
        setting, mapped kind and rows_per_page (X-T4 2.12 QMENU_SET16_TBL, one of the
        4/8/12/16-item Q sets, for X-T3 5.11 QMENU_SET_TBL).
        """
        if lp is None or rp is None or lp in self.right['names']:
            raise ValueError(f'{name}: parent {lp} differs from {rp}')
        left = self.left['nodes'][self.left['names'][lp]]
        right = self.right['nodes'][self.right['names'][rp]]
        ls = self.left_settings.get(left['property']) if left['property'] else None
        rs = self.right_settings.get(right['property']) if right['property'] else None
        if (ls is None or ls != rs or ('kind' in left and 'kind' in right
                                         and self.kinds.get(left['kind']) != right['kind'])
                or left['rows_per_page'] != right['rows_per_page']):
            raise ValueError(f'{name}: parent {lp} differs from {rp}, which is not its renamed counterpart')
        return dict(parent_renamed=dict(reference=lp, target=rp, setting=rs))

    def is_table_object(self, address):
        return address in self.left['by_address'] or any(
            address in (node['rows'], node['resources']) for node in self.left['nodes'].values())

    def locate(self, address):
        """(target address, evidence) of a reference table header, row list or resource list."""
        if address in self.left['by_address']:
            name = self._name(self.left, address)
            right, evidence = self.counterpart(name)
            return right['address'], dict(field='header', **evidence)
        for field in ('rows', 'resources'):
            sharing = sorted(self._name(self.left, node['address']) for node in self.left['nodes'].values()
                             if node[field] == address)
            if not sharing:
                continue
            present = [name for name in sharing if name in self.right['names']]
            if not present:
                raise ValueError(f'{self.target.entry["id"]} has none of ' + ', '.join(sharing))
            # A shared list is one object: it maps when at least one sharing table passes its
            # contract and every sharing table the target has carries the same pointer.
            pointers, settings, passed, refused = set(), set(), [], {}
            for name in present:
                try:
                    right, evidence = self.counterpart(name)
                except ValueError as error:
                    refused[name] = str(error)
                    right = self.right['nodes'][self.right['names'][name]]
                else:
                    passed.append(name)
                    settings.add(evidence['setting'])
                pointers.add(right[field])
            if not passed:
                raise ValueError('; '.join(refused.values()))
            if len(pointers) != 1:
                raise ValueError(f'{field} of ' + ', '.join(present) + ' differ on the target: '
                                 + ', '.join(f'{p:#x}' for p in sorted(pointers)))
            pointer, = pointers
            if field == 'rows' and _rows(self.target, pointer) is None:
                raise ValueError(f'target rows at {pointer:#x} have no terminator')
            evidence = dict(field=field, tables=passed, setting=sorted(s for s in settings if s))
            if refused:
                evidence['refused_tables'] = sorted(refused)
            if len(present) < len(sharing):
                evidence['absent_tables'] = sorted(set(sharing) - set(present))
            return pointer, evidence
        raise ValueError(f'{address:#x} is no table header, row list or resource list of '
                         f'{self.reference.entry["id"]}')

