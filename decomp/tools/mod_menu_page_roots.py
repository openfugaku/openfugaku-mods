"""Size the approved root lease pool for compiled logical page topology."""
import struct
from decomp.tools.mod_elf import load_elf
from decomp.tools.mod_menu_manifest import MENU_FIELDS


def plan(items, slots):
    declarations = {item['address']: item for item in items}
    pages = {address: item for address, item in declarations.items() if item['page']}
    edges = {address: set() for address in pages}
    for item in items:
        parent = item['parent_item']
        if parent and parent not in pages:
            raise ValueError('Menu page parent is not a linked page: ' + item['name'])
        destination = item['open_page'] or (item['address'] if item['page'] else 0)
        if item['open_page'] and item['open_page'] not in pages:
            raise ValueError('Menu page opener has no linked page: ' + item['name'])
        if parent and destination:
            edges[parent].add(destination)
    depths = {}
    visiting = set()

    def depth(address):
        if address in visiting:
            raise ValueError('Menu page ownership cycle: ' + pages[address]['name'])
        if address not in depths:
            visiting.add(address)
            depths[address] = 1 + max((depth(child) for child in edges[address]), default=0)
            visiting.remove(address)
        return depths[address]

    needed = max((depth(address) for address in pages), default=0)
    if needed > len(slots):
        raise ValueError(f'Menu active page path needs {needed} root leases but the firmware provides {len(slots)}')
    return dict(mode='active-path-leases', logical_pages=len(pages),
                max_active_pages=needed, approved_roots=list(slots[:needed]),
                page_children={pages[address]['name']: [pages[child]['name'] for child in sorted(children)]
                               for address, children in edges.items()})


def inspect(data, slots):
    elf = load_elf(data)
    section = elf.get_section_by_name('.x70mod.menu_walkthrough_layout')
    if section is None or not section['sh_size']:
        return plan([], slots)
    raw = section.data()
    if len(raw) != 4 * len(MENU_FIELDS):
        raise ValueError('Menu page compiler layout size differs')
    layout = dict(zip(MENU_FIELDS, struct.unpack('<'+'I'*len(MENU_FIELDS), raw)))
    if layout['magic'] != 0x7857544d or layout['version'] != 1:
        raise ValueError('Unsupported menu page compiler layout')
    symbols = {symbol.name: symbol['st_value'] for symbol in elf.iter_symbols()}
    start, end = symbols['__x70_menu_items_start'], symbols['__x70_menu_items_end']
    width = layout['item_size']
    if not width or (end-start) % width:
        raise ValueError('Menu page declarations are truncated')
    names = {value: name for name, value in symbols.items() if start <= value < end}
    items = []
    for address in range(start, end, width):
        item = dict(address=address, name=names.get(address, hex(address)))
        for field in ('parent_item', 'page', 'open_page'):
            item[field] = struct.unpack('<I', elf.read(address+layout[field], 4))[0]
        items.append(item)
    return plan(items, slots)
