"""X-T1 5.52 child-menu decoder for its stock descriptor and row ABI."""
from collections import defaultdict
import struct


DESCRIPTOR_SIZE = 44
ROW_SIZE = 8
RECORD_SIZE = 20
SENTINEL = 0x7ffffffe
MAX_ROWS = 1024
MAX_NODES = 4096
FIELDS = {
    'menu_id': 0,
    'type_code': 4,
    'setting_id': 8,
    'rows_per_page': 12,
    'flags_word': 16,
    'parent_pointer': 28,
    'item_array': 32,
    'handlers_pointer': 36,
}


def _read_exact(read, address, size):
    if (type(address) is not int or type(size) is not int or size <= 0
            or address <= 0 or address + size > 1 << 32):
        raise ValueError('X-T1 menu read is outside its bounded address space')
    data = bytes(read(address, size))
    if len(data) != size:
        raise ValueError('Truncated X-T1 stock menu table')
    return data


def _pointer(value, name, *, allow_null=True):
    if (type(value) is not int or value < 0 or (not value and not allow_null)
            or (value and value % 4)):
        raise ValueError(f'Invalid X-T1 menu {name} pointer')


def _check_layout(layout):
    """Refuse layouts other than the X-T1 5.52 ABI established in facts.json."""
    if (layout.size != DESCRIPTOR_SIZE or layout.fields != FIELDS
            or layout.row_size != ROW_SIZE or layout.row_key != 0
            or layout.row_child != 4 or layout.sentinel != SENTINEL
            or layout.caption_words * 4 != RECORD_SIZE
            or type(layout.nowrap_flags) is not int
            or not 0 <= layout.nowrap_flags <= 0xffffffff):
        raise ValueError('Menu layout does not match the X-T1 5.52 stock ABI')


def validate_layout(layout):
    """Validate and return a checked menu layout for the registered X-T1 ABI."""
    _check_layout(layout)
    return layout


def _decode_child_descriptor(read, pointer, layout, *, max_items):
    _check_layout(layout)
    if type(max_items) is not int or not 1 <= max_items <= MAX_ROWS:
        raise ValueError(f'X-T1 menu row bound must be between 1 and {MAX_ROWS}')
    _pointer(pointer, 'descriptor', allow_null=False)
    raw = _read_exact(read, pointer, DESCRIPTOR_SIZE)
    result = {name: struct.unpack_from('<I', raw, offset)[0]
              for name, offset in FIELDS.items()}
    _pointer(result['parent_pointer'], 'parent')
    _pointer(result['item_array'], 'item array')
    _pointer(result['handlers_pointer'], 'record array')
    if result['rows_per_page'] > max_items:
        raise ValueError('X-T1 child descriptor exceeds its bounded page size')

    rows = []
    if result['item_array']:
        for index in range(max_items + 1):
            row = _read_exact(read, result['item_array'] + index * ROW_SIZE, ROW_SIZE)
            key, child = struct.unpack('<2I', row)
            if (key, child) == (SENTINEL, 0):
                break
            if index == max_items:
                raise ValueError('X-T1 child row list lacks its bounded terminator')
            _pointer(child, 'child')
            rows.append(dict(index=index, value=key, child_pointer=child))

    # Stock's row records are 20 bytes. Reading the entire span rejects an
    # unmapped/truncated record array instead of accepting a partial child.
    records = b''
    if result['handlers_pointer'] and rows:
        records = _read_exact(read, result['handlers_pointer'], len(rows) * RECORD_SIZE)
    result.update(pointer=pointer, raw_items=rows,
                  wraps_navigation=result['flags_word'] != layout.nowrap_flags)
    return result, records


def decode_child_descriptor(read, pointer, layout, *, max_items=MAX_ROWS):
    """Decode an X-T1 child pointer without assigning meaning to words 0 or 1.

    The returned fields and raw row dictionaries match ``stock_menu.descriptor``.
    A nonzero record pointer is checked across every row's complete 20-byte span.
    """
    descriptor, _ = _decode_child_descriptor(read, pointer, layout, max_items=max_items)
    return descriptor


def decode_child_graph(read, child_pointers, layout, *, max_items=MAX_ROWS,
                       max_nodes=MAX_NODES):
    """Decode nonzero X-T1 child pointers and descendants as stock-menu nodes.

    Returns ``(nodes, incoming)`` in the same shape used by ``StockMenus``.
    Since X-T1's accessor dereferences every nonzero child field, an invalid
    nonzero pointer aborts decoding instead of being reinterpreted as a scalar.
    """
    if type(max_nodes) is not int or not 1 <= max_nodes <= MAX_NODES:
        raise ValueError(f'X-T1 menu node bound must be between 1 and {MAX_NODES}')
    pending = []
    for pointer in child_pointers:
        _pointer(pointer, 'child', allow_null=False)
        pending.append(pointer)

    nodes = {}
    incoming = defaultdict(list)
    while pending:
        pointer = pending.pop()
        if pointer in nodes:
            continue
        if len(nodes) >= max_nodes:
            raise ValueError('X-T1 child menu graph exceeds its descriptor bound')
        descriptor, records = _decode_child_descriptor(
            read, pointer, layout, max_items=max_items)
        rows = []
        for row in descriptor['raw_items']:
            key, child = row['value'], row['child_pointer']
            if descriptor['handlers_pointer']:
                offset = row['index'] * RECORD_SIZE
                record = struct.unpack_from('<5I', records, offset)
            else:
                record = (0,) * 5
            rows.append(dict(key=key, child=child, record=record))
            if child:
                incoming[child].append((pointer, key))
                pending.append(child)
        nodes[pointer] = dict(
            pointer=pointer,
            code=descriptor['menu_id'],
            kind=descriptor['type_code'],
            setting=descriptor['setting_id'],
            page_size=descriptor['rows_per_page'],
            parent=descriptor['parent_pointer'],
            rows=rows,
        )
    return nodes, incoming


def complete_stock_graph(graph, read, layout, *, max_items=MAX_ROWS,
                         max_nodes=MAX_NODES):
    """Replace permissively decoded child nodes with checked X-T1 children.

    ``StockMenus`` remains responsible for the located root table and its
    verified root hashes. Its generic child walk can skip out-of-range child
    IDs, so this pass starts at every stock root row and follows every nonzero
    child as the X-T1 accessor does. The passed graph is updated in place.
    """
    root_pointers = set(pointer for pointer in graph.roots if pointer)
    if root_pointers - graph.nodes.keys():
        raise ValueError('X-T1 stock graph omitted a located root descriptor')
    roots = {pointer: graph.nodes[pointer] for pointer in root_pointers}
    seeds = [row['child'] for node in roots.values() for row in node['rows']
             if row['child']]
    children, _ = decode_child_graph(read, seeds, layout, max_items=max_items,
                                     max_nodes=max_nodes)
    for pointer in root_pointers & children.keys():
        if roots[pointer] != children[pointer]:
            raise ValueError('X-T1 root and child descriptor decodings disagree')
    nodes = dict(roots)
    nodes.update((pointer, node) for pointer, node in children.items()
                 if pointer not in root_pointers)
    if len(nodes) > max_nodes:
        raise ValueError('X-T1 stock menu graph exceeds its descriptor bound')

    incoming = defaultdict(list)
    for pointer, node in nodes.items():
        for row in node['rows']:
            if row['child']:
                incoming[row['child']].append((pointer, row['key']))
    graph.nodes = nodes
    graph.incoming = incoming
    return graph


def current_menu(read, base, cursor_layout, menu_layout):
    """Observe a live X-T1 cursor using its child descriptor without ID bounds."""
    validate_layout(menu_layout)
    _pointer(base, 'cursor base', allow_null=False)
    raw = _read_exact(read, base, cursor_layout.size)
    state = {name: struct.unpack_from('<I', raw, offset)[0]
             for name, offset in cursor_layout.fields.items()}
    pointer = state['pointer']
    if not pointer:
        return dict(pointer=0, menu_id=None, type_code=None, setting_id=None,
            cursor=None, subcursor=None, visible_count=None, filtered_count=None,
            raw_count=None, selected_item=None, wraps_navigation=False,
            item_statuses=[], raw_items=[])
    result = decode_child_descriptor(read, pointer, menu_layout)
    result.update(state)
    rows = result['raw_items']
    result['selected_item'] = dict(rows[state['cursor']]) if state['cursor'] < len(rows) else None
    # The stock count wrapper passes the status array only when descriptor
    # word 0x14 is zero; otherwise its counter treats every row as unflagged.
    selector = int.from_bytes(_read_exact(read, pointer + 0x14, 4), 'little')
    result['item_statuses'] = ([int.from_bytes(_read_exact(read,
        base + cursor_layout.status_offset + index * cursor_layout.status_stride,
        cursor_layout.status_width), 'little') for index in range(len(rows))]
        if selector == 0 else [0] * len(rows))
    return result
