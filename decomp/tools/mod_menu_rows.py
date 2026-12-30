"""Reserve menu row tables from linked declarations and the ARM C layout.

Pages count every linked child, including hidden rows and each place a
computed list reserves with LIMIT. Legacy event screens retain their declared
rows; ordinary choice/value storage belongs to values.c. Mod rows under a
binding's stock node must fit the binding's capacity: a page with no linked
rows still takes one when it names a body, as lib/menu builds it.
No source parsing, firmware execution or camera access.
"""
import struct
from decomp.tools.mod_elf import load_elf

SECTION = '.x70mod.menu_rows_layout'
MAGIC = 0x584d5257
BINDINGS_SECTION = '.x70mod.menu_bindings_layout'
BINDING_REFS = '.x70mod.menu_binding_refs'
BINDINGS_MAGIC = 0x584d4243
BINDING_FIELDS = ('magic', 'version', 'item_size', 'parent', 'replace_stock', 'node', 'capacity', 'tree_node')
BINDINGS_VERSION = 2
FIELDS = ('magic', 'version', 'item_size', 'child_size', 'record_size',
          'pointer_size', 'parent_item', 'page', 'event', 'rows', 'max_rows')
# struct x70_menu_page (lib/menu's x70_menu.h) starts with title, title_text,
# initial_key and body, so the body is the fourth pointer. lib/menu builds a
# page that names a body even when the build wrote no row under it, and the
# binding then counts that page as one of its rows.
PAGE_BODY_WORD = 3


class DeclarationError(ValueError):
    pass


def plan(contract, start, records, names=None):
    if len(contract) != 4 * len(FIELDS):
        raise DeclarationError('menu rows layout contract size differs')
    layout = dict(zip(FIELDS, struct.unpack('<11I', contract)))
    if layout['magic'] != MAGIC or layout['version'] != 1:
        raise DeclarationError('unsupported menu rows layout contract')
    width = layout['item_size']
    if not width or width % 4 or len(records) % width:
        raise DeclarationError('menu rows declaration size differs')
    for field in ('parent_item', 'page', 'event', 'rows'):
        if layout[field] % 4 or layout[field] + 4 > width:
            raise DeclarationError('invalid menu rows field offset: ' + field)
    if layout['pointer_size'] != 4 or not layout['max_rows'] or any(
            not layout[field] or layout[field] % 4 for field in ('child_size', 'record_size')):
        raise DeclarationError('invalid menu rows storage sizes')
    declarations = {}
    for offset in range(0, len(records), width):
        declarations[start + offset] = {
            field: struct.unpack_from('<I', records, offset + layout[field])[0]
            for field in ('parent_item', 'page', 'event', 'rows')}
    counts = dict.fromkeys(declarations, 0)
    for address, item in declarations.items():
        parent = item['parent_item']
        if parent:
            if parent not in declarations or not declarations[parent]['page']:
                name = (names or {}).get(address, hex(address))
                raise DeclarationError(name + ': parent_item must name a linked page')
            counts[parent] += 1
    total = 0
    items = []
    for address, item in declarations.items():
        name = (names or {}).get(address, hex(address))
        count = counts[address] if item['page'] else item['rows'] if item['event'] else 0
        if count > layout['max_rows']:
            raise DeclarationError(f'{name}: {count} rows exceed page/event maximum {layout["max_rows"]}')
        children = records_bytes = pointers = 0
        if item['page'] or item['event']:
            children = (count + 1) * layout['child_size']
            # Empty legacy event screens retain the stock fallback record.
            records_bytes = (count if item['page'] else max(count, 1)) * layout['record_size']
            pointers = count * layout['pointer_size'] if item['page'] else 0
        size = children + records_bytes + pointers
        items.append(dict(name=name, page=bool(item['page']), event=bool(item['event']),
                          offset=total, count=count, children_bytes=children,
                          records_bytes=records_bytes, pointers_bytes=pointers, bytes=size))
        total += size
    return dict(bytes=total, metadata_bytes=8 * len(items),
                page_rows=sum(i['count'] for i in items if i['page']),
                event_rows=sum(i['count'] for i in items if not i['page'] and i['event']),
                items=items)


def unbuilt_pages(elf, layout, start, records, items):
    """The declared pages that register nothing at boot: no linked rows and
    no body. lib/menu's item_builds builds a page that names a body even with
    no rows under it, so such a page takes one of its binding's rows."""
    width = layout['item_size']
    empty = set()
    for index, item in enumerate(items):
        if not item['page'] or item['count']:
            continue
        page = struct.unpack_from('<I', records, width * index + layout['page'])[0]
        body = elf.read(page + PAGE_BODY_WORD * layout['pointer_size'], layout['pointer_size'])
        if not body or not any(body):
            empty.add(start + width * index)
    return empty


def check_bindings(contract, start, records, bindings, empty=(), names=None):
    """Refuse a link whose mod rows under a binding's stock node exceed its capacity.

    `bindings` holds (name, node, capacity). A row counts unless it replaces a
    stock row or is a page in `empty` (a page that registers nothing), as
    x70_menu_bind counts.

    Refuse too a declared row (one with a menu-tree node) under a stock page
    that no linked binding holds: lib/menu would never build it, and the row
    would be missing from the camera's menu without an error."""
    if len(contract) != 4 * len(BINDING_FIELDS):
        raise DeclarationError('menu bindings layout contract size differs')
    layout = dict(zip(BINDING_FIELDS, struct.unpack(f'<{len(BINDING_FIELDS)}I', contract)))
    width = layout['item_size']
    if layout['magic'] != BINDINGS_MAGIC or layout['version'] != BINDINGS_VERSION or not width or len(records) % width:
        raise DeclarationError('unsupported menu bindings layout contract')
    word = lambda offset, field: struct.unpack_from('<I', records, offset + layout[field])[0]
    for name, node, capacity in bindings:
        rows = sorted((names or {}).get(start + offset, hex(start + offset))
                      for offset in range(0, len(records), width)
                      if word(offset, 'parent') == node and not word(offset, 'replace_stock')
                      and start + offset not in empty)
        if len(rows) > capacity:
            raise DeclarationError(f'{name}: {len(rows)} mod rows ({", ".join(rows)}) exceed its capacity {capacity}')
    held = {node for _, node, _ in bindings}
    unheld = {}
    for offset in range(0, len(records), width):
        node = word(offset, 'parent')
        if node and node not in held and word(offset, 'tree_node') and start + offset not in empty:
            unheld.setdefault(node, []).append((names or {}).get(start + offset, hex(start + offset)))
    if unheld:
        raise DeclarationError('no linked lib/menu binding holds the stock page of ' + '; '.join(
            f'{", ".join(sorted(rows))} (0x{node:x})' for node, rows in sorted(unheld.items()))
            + ': select its library in the wiring of menu-tree/exr2')


def inspect(data):
    elf = load_elf(data)
    contract = elf.get_section_by_name(SECTION)
    if contract is None or not contract['sh_size']:
        return dict(bytes=0, metadata_bytes=0, page_rows=0, event_rows=0, items=[])
    if elf.elfclass != 32 or not elf.little_endian or contract['sh_flags'] & 2:
        raise DeclarationError('menu rows require an unloaded ARM32 layout contract')
    symbols = list(elf.iter_symbols())
    addresses = {s.name: s['st_value'] for s in symbols}
    start, end = addresses['__x70_menu_items_start'], addresses['__x70_menu_items_end']
    names = {s['st_value']: s.name for s in symbols
             if s['st_info']['type'] == 'STT_OBJECT' and start <= s['st_value'] < end}
    records = elf.read(start, end - start)
    if records is None:
        raise DeclarationError('unreadable linked menu rows declarations')
    result = plan(contract.data(), start, records, names)
    layout, refs = elf.get_section_by_name(BINDINGS_SECTION), elf.get_section_by_name(BINDING_REFS)
    if layout is not None:
        fields = dict(zip(BINDING_FIELDS, struct.unpack(f'<{len(BINDING_FIELDS)}I', layout.data())))
        rows = dict(zip(FIELDS, struct.unpack('<11I', contract.data())))
        empty = unbuilt_pages(elf, rows, start, records, result['items'])
        objects = {s['st_value']: s.name for s in symbols if s['st_info']['type'] == 'STT_OBJECT'}
        bindings = []
        for (pointer,) in struct.iter_unpack('<I', refs.data() if refs is not None else b''):
            node, capacity = (struct.unpack('<I', elf.read(pointer + fields[field], 4))[0]
                              for field in ('node', 'capacity'))
            bindings.append((objects.get(pointer, hex(pointer)), node, capacity))
        check_bindings(layout.data(), start, records, bindings, empty, names)
    return result
