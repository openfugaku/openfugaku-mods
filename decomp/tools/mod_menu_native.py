"""Compiler-owned observation metadata for modified native stock settings.

The linked table supplies static keys; the same declared dynamic bounds used
by the native loader supply remaining keys. Availability at one boot cannot
shrink requirements. This module never invokes or changes the guest.
"""
import struct


LAYOUT_SECTION = '.x70mod.walkthrough_native_layout'
SECTION = '.x70mod.walkthrough_native_settings'
RANGES_SECTION = '.x70mod.walkthrough_native_choice_ranges'
FIELDS = ('owner', 'canonical', 'node', 'setting', 'children', 'static_count',
          'dynamic_count', 'dynamic_key_first', 'dynamic_value_first',
          'value_address', 'surface', 'parent', 'key', 'static_values')
MAGIC = 0x7857544e
END = 0x7ffffffe
SURFACES = {1: 'menu', 2: 'q', 4: 'fn'}


def inspect(inventory):
    section = inventory.elf.get_section_by_name(SECTION)
    if section is None or not section['sh_size']:
        ranges=inventory.elf.get_section_by_name(RANGES_SECTION)
        if ranges is not None and ranges['sh_size']:
            raise ValueError('Native choice provider has no declared setting')
        return {}
    contract = inventory.elf.get_section_by_name(LAYOUT_SECTION)
    if contract is None or contract['sh_flags'] & 2 or section['sh_flags'] & 2:
        raise ValueError('Native stock metadata must have an unloaded compiler layout')
    size = (3 + len(FIELDS))*4
    if not contract['sh_size'] or contract['sh_size'] % size:
        raise ValueError('Truncated native stock compiler layout')
    layouts = list(struct.iter_unpack('<'+'I'*(3+len(FIELDS)), contract.data()))
    if any(layout != layouts[0] for layout in layouts):
        raise ValueError('Conflicting native stock compiler layouts')
    magic, version, width, *offsets = layouts[0]
    if (magic != MAGIC or version != 3 or width != len(FIELDS)*4
            or sorted(offsets) != list(range(0, width, 4)) or section['sh_size'] % width):
        raise ValueError('Invalid native stock compiler layout')
    contributions = {}
    section_ranges = inventory.elf.get_section_by_name(RANGES_SECTION)
    if section_ranges:
        if section_ranges['sh_flags'] & 2 or section_ranges['sh_size'] % 20:
            raise ValueError('Invalid native choice range declarations')
        for magic, children, first_key, first_value, count in struct.iter_unpack('<5I', section_ranges.data()):
            if (magic != 0x78575443 or not children or not 0 < count <= 48
                    or first_key+count > 2**32 or first_value+count > 2**32):
                raise ValueError('Invalid native choice range')
            contributions.setdefault(children, []).append((first_key, first_value, count))
    owners = {int(symbol['address'], 0): symbol for symbol in inventory.manifest['symbols'] if 'mod' in symbol}
    result, nodes = {}, set()
    raw = section.data()
    for at in range(0, len(raw), width):
        row = {field: struct.unpack_from('<I', raw, at+offset)[0]
               for field, offset in zip(FIELDS, offsets)}
        owner = row['owner']
        if owner not in owners or owner in result or row['node'] in nodes:
            raise ValueError('Unknown or duplicate native stock owner/node')
        if row['surface'] not in SURFACES or not row['value_address']:
            raise ValueError('Incomplete native stock observation declaration')
        static, dynamic = row['static_count'], row['dynamic_count']
        if not 0 < static + dynamic <= 48 or static == 0:
            raise ValueError('Invalid native stock declared capacity')
        keys = []
        for index in range(static):
            key, child = struct.unpack('<2I', inventory.read(row['children']+index*8, 8))
            if key == END or child:
                raise ValueError('Invalid native stock linked choice row')
            keys.append(key)
        if struct.unpack('<2I', inventory.read(row['children']+static*8, 8)) != (END, 0):
            raise ValueError('Native stock static choice count differs from its linked table')
        # The native film converter's ordinary rows preserve their values;
        # its declared card interval maps row keys to persisted film IDs.
        values = (list(struct.unpack('<'+'I'*static, inventory.read(row['static_values'], static*4)))
                  if row['static_values'] else list(keys))
        keys.extend(range(row['dynamic_key_first'], row['dynamic_key_first']+dynamic))
        values.extend(range(row['dynamic_value_first'], row['dynamic_value_first']+dynamic))
        # Link order of a provider's ranges is not key order.
        for first_key, first_value, count in sorted(contributions.get(row['children'], [])):
            keys.extend(range(first_key, first_key + count))
            values.extend(range(first_value, first_value + count))
        if len(keys) > 48:
            raise ValueError('Native choice contributions exceed capacity')
        if len(set(keys)) != len(keys) or len(set(values)) != len(values):
            raise ValueError('Native stock choice mapping overlaps')
        symbol = owners[owner]
        row.update(name=symbol['name'], mod=symbol['mod'], identity=symbol['mod']+'/'+symbol['name'],
                   surface_name=SURFACES[row['surface']], keys=tuple(keys), values=tuple(values),
                   capacity=len(keys))
        result[owner] = row
        nodes.add(row['node'])
    if set(contributions) - {row['children'] for row in result.values()}:
        raise ValueError('Native choice provider has no declared setting')
    for row in result.values():
        canonical = result.get(row['canonical'])
        if (canonical is None or canonical['canonical'] != canonical['owner']
                or canonical['keys'] != row['keys'] or canonical['values'] != row['values']
                or canonical['value_address'] != row['value_address']):
            raise ValueError('Invalid native stock canonical setting')
    return result


def item_fields(row):
    """Shape expected by the shared menu/option contracts; no runtime binding."""
    return dict(address=row['owner'], name=row['name'], mod=row['mod'], identity=row['identity'],
                label_text=row['name'], binding=0, parent=row['parent'], parent_item=0,
                label=0, key=row['key'], page=0, open_page=0, event=0, input=0, activate=0,
                fn_action=0, q_assignable=0, choice_capacity=row['capacity'], surfaces=[],
                stock_node=row['node'], native=row)


def _stock_nodes(inventory):
    from emulator.viewer.camera_catalog import CameraCatalog
    catalog = CameraCatalog.for_inventory(inventory)
    image, symbols, _ = catalog.implementation('stock')(catalog)
    return catalog.implementation('menus')(image, symbols, catalog).nodes


def unreachable_nodes(inventory):
    """Stock nodes that only rows replaced by never-shown declarations open.

    lib/menu refuses at boot a declaration that reuses a stock row key without
    replacing it, so a never-shown declaration on a stock row's parent and key
    replaces that row with a constant-invisible item. A node is unreachable
    when every stock row that names it is such a row or lies in an unreachable
    node; a node no stock row names is never inferred unreachable."""
    nodes = _stock_nodes(inventory)
    cut = set()
    for address in inventory.never_shown:
        item = inventory.items[address]
        node = nodes.get(item['parent'])
        if node and any(row['key'] == item['key'] and row['child'] for row in node.get('rows', [])):
            cut.add((item['parent'], item['key']))
    references = {}
    for pointer, node in nodes.items():
        for row in node.get('rows', []):
            if row['child']:
                references.setdefault(row['child'], []).append((pointer, row['key']))
    hidden, changed = set(), bool(cut)
    while changed:
        changed = False
        for child, edges in references.items():
            if child not in hidden and all(edge in cut or edge[0] in hidden for edge in edges):
                hidden.add(child)
                changed = True
    return hidden


def check_replacements(inventory):
    """Every patched stock choice table must retain an observed UI owner.

    An ordinary menu root of child rows may be rewritten by its menu binding
    library, with or without compiled child declarations; those rows'
    choices/actions already participate in the normalized inventory. A stock
    value picker itself needs a native table declaration or its normalized
    stock replacement. Resource/record-only patches do not enter this check.
    """
    words = {int(word['address'], 0): word for word in inventory.manifest['words']}
    if not words:
        return
    containers = qfn_containers(inventory)
    bindings = normalized_bindings(inventory)
    for node, baseline in _stock_nodes(inventory).items():
        word = words.get(node+inventory.camera_catalog.menu_layout.fields['item_array'])
        if word is None:
            continue
        old, new = int(word['old'], 0), int(word['new'], 0)
        if old == new:
            continue
        if node in bindings:
            binding = bindings[node]
            baseline_keys = [row['key'] for row in baseline.get('rows', [])]
            owners = [item for item in inventory.items.values() if item.get('parent') == node]
            normalized_keys = [item['key'] for item in owners]
            if (not baseline_keys or len(set(baseline_keys)) != len(baseline_keys)
                    or len(set(normalized_keys)) != len(normalized_keys)
                    or set(normalized_keys) != set(baseline_keys)
                    or binding['capacity'] != len(owners)
                    or any('native' in item or 'inline' in item or item.get('parent_item')
                           or 'menu' not in item.get('surfaces', [])
                           or not any(item.get(field) for field in
                                      ('activate','event','page','open_page','choice_capacity'))
                           for item in owners)):
                raise ValueError('Normalized native binding does not cover every original row exactly')
            continue
        # An ordinary menu root of child rows is not a value picker. A menu
        # binding library owns its table whether or not a linked mod adds a
        # row to it.
        if baseline['kind'] == 0 and any(row['child'] for row in baseline.get('rows', [])):
            continue
        if node in containers and containers[node]['children'] == new:
            container = containers[node]
            expected_kind = 11 if container['role'] == 1 else 0
            if (baseline['kind'] != expected_kind or not baseline.get('rows')
                    or not all(row['child'] for row in baseline['rows'])):
                raise ValueError('Managed Q/Fn container metadata cannot replace a native value picker')
            continue
        native = inventory.native_by_node.get(node)
        normalized = any(item.get('stock_node') == node and 'native' not in item
                         for item in inventory.items.values())
        if not normalized and not (native and native['children'] == new):
            raise ValueError(f'Modified stock menu {node:#010x} children {new:#010x} '
                             'lack matching compiled walkthrough metadata')


def qfn_containers(inventory):
    """Validate declared managed containers against their actual linked storage.

    Their additional actions/values already come from Q/Fn enrollment. They
    are assignment/grid containers, rather than an unenumerated value picker.
    """
    section = inventory.elf.get_section_by_name('.x70mod.walkthrough_qfn_containers')
    if section is None or not section['sh_size']:
        return {}
    if section['sh_flags'] & 2 or section['sh_size'] % 20 or not inventory.qfn:
        raise ValueError('Managed Q/Fn containers require unloaded metadata and Q/Fn compiler enrollment')
    symbols = list(inventory.elf.iter_symbols())
    constructors = [symbol['st_value'] for symbol in symbols if symbol.name == 'x70_qfn_native_bind']
    graph = None
    result = {}
    for node, children, size, role, constructor in struct.iter_unpack('<5I',section.data()):
        storage = [symbol for symbol in symbols if symbol['st_value'] == children and symbol['st_size'] == size
                   and symbol['st_info']['type'] == 'STT_OBJECT'
                   and type(symbol['st_shndx']) is int
                   and inventory.elf.get_section(symbol['st_shndx'])['sh_flags'] & 3 == 3]
        if (node in result or not storage or size < 16 or size % 8
                or role not in (1,2,3)):
            raise ValueError('Invalid managed Q/Fn container storage/constructor')
        if constructor not in constructors:
            # Independent constructors must be startup subscribers and actually
            # use this storage with the appropriate Q/Fn builder.
            if not any(int(init['address'], 0) == constructor and init.get('phase') == 'startup'
                       for init in inventory.manifest.get('inits', [])):
                raise ValueError('Managed Q/Fn container constructor is not a startup subscriber')
            if graph is None:
                from decomp.tools.mod_phase import RelocationGraph
                graph = RelocationGraph(inventory.elf_bytes)
            root = graph.region_at(constructor)
            targets = [edge[1] for edge in graph.edges.get(root, ()) if edge[0] == 'ours']
            builder = {1: 'x70_qfn_q_catalog', 2: 'x70_qfn_fn_assignment_view',
                       3: 'x70_qfn_q_assignment_view'}[role]
            helpers = [target for target in targets if target[3] != builder
                       and graph.elf.get_section(target[0])['sh_flags'] & 4]
            storage_targets = targets + [edge[1] for helper in helpers
                                         for edge in graph.edges.get(helper, ()) if edge[0] == 'ours']
            if (root is None or root[1] != constructor
                    or not any(target[1] <= children < target[2] for target in storage_targets)
                    or not any(target[3] == builder for target in targets)):
                raise ValueError('Managed Q/Fn constructor does not build its declared storage')
        result[node] = dict(children=children, size=size, role=role)
    return result


def normalized_bindings(inventory):
    """Full row replacements use their real compiled binding and constructor.

    Storage geometry and the verified child-pointer hook are checked before
    any declaration can justify a native table replacement. The caller then
    checks every original row has exactly one normalized interactive owner.
    """
    section = inventory.elf.get_section_by_name('.x70mod.walkthrough_menu_bindings')
    if section is None or not section['sh_size']:
        return {}
    layout = inventory.elf.get_section_by_name('.x70mod.walkthrough_menu_binding_layout')
    if (section['sh_flags'] & 2 or section['sh_size'] % 16 or not layout
            or layout['sh_flags'] & 2 or not layout['sh_size'] or layout['sh_size'] % 40):
        raise ValueError('Normalized native bindings require unloaded compiler metadata')
    layouts = list(struct.iter_unpack('<10I',layout.data()))
    magic,version,width,*offsets,child_size = layouts[0]
    if (any(row != layouts[0] for row in layouts) or magic != 0x78575452 or version != 1
            or width <= 0 or width % 4 or child_size != 8
            or len(set(offsets)) != len(offsets)
            or any(offset % 4 or offset > width-4 for offset in offsets)):
        raise ValueError('Invalid normalized native binding compiler layout')
    fields = ('node','stock_children','stock_rows','children','capacity','items')
    symbols = list(inventory.elf.iter_symbols())
    def writable_object(address,size):
        return any(symbol['st_value'] == address and symbol['st_size'] == size
                   and symbol['st_info']['type'] == 'STT_OBJECT'
                   and type(symbol['st_shndx']) is int
                   and inventory.elf.get_section(symbol['st_shndx'])['sh_flags'] & 3 == 3
                   for symbol in symbols)
    words = {int(word['address'],0):word for word in inventory.manifest['words']}
    inits = inventory.manifest.get('inits') or []
    bounds = {symbol.name: symbol['st_value'] for symbol in symbols
              if symbol.name in ('__start_fm_ev_FM_BootSettings', '__stop_fm_ev_FM_BootSettings')}
    result = {}
    for binding,constructor,children_bytes,items_bytes in struct.iter_unpack('<4I',section.data()):
        actual_constructor = any(symbol['st_value'] == constructor
                                 and symbol['st_info']['type'] == 'STT_FUNC' for symbol in symbols)
        registered = [(index, init) for index,init in enumerate(inits)
                      if int(init['address'],0) == constructor and init.get('stage','early') == 'early']
        valid_registration = False
        if len(registered) == 1:
            index, init = registered[0]
            if init.get('event') == 'FM_BootSettings':
                start, stop = (bounds.get('__' + side + '_fm_ev_FM_BootSettings') for side in ('start', 'stop'))
                subscriber = int(init['subscriber'], 0)
                valid_registration = (start is not None and stop is not None and start <= subscriber < stop
                                      and (subscriber - start) % 16 == 0
                                      and inventory.word(subscriber) == constructor)
        if not actual_constructor or not valid_registration:
            raise ValueError('Normalized native binding lacks its actual early constructor')
        if not writable_object(binding,width):
            raise ValueError('Invalid normalized native binding storage')
        row = {field:inventory.word(binding+offset) for field,offset in zip(fields,offsets)}
        capacity = row['capacity']
        if (row['node'] in result or row['stock_rows'] != 0 or not 1 <= capacity <= 256
                or children_bytes != (capacity+1)*child_size or items_bytes != capacity*4
                or not writable_object(row['children'],children_bytes)
                or not writable_object(row['items'],items_bytes)):
            raise ValueError('Invalid normalized native binding capacity or table geometry')
        hook = words.get(row['node']+inventory.camera_catalog.menu_layout.fields['item_array'])
        if (hook is None or int(hook['old'],0) != row['stock_children']
                or int(hook['new'],0) != row['children']):
            raise ValueError('Normalized native binding differs from its verified child hook')
        result[row['node']] = row
    return result
