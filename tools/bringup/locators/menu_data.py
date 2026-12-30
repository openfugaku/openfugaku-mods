"""Menu object identities through named graph paths and checked table accessors.

All addresses come from the selected image. Source identities select exact
fields or slot words; they never supply an absent target address.
"""
import re

from . import menu_layout


def read_node(view, address, descriptor):
    size = descriptor['size']
    words = view.words(address, size//4)
    children = words[descriptor['children_offset']//4]
    records = words[descriptor['records_offset']//4]
    if words[1] > 32 or words[3] > 1024:
        raise ValueError('Invalid menu descriptor kind or page extent')
    rows = {}
    if children:
        for index in range(1025):
            key, child = view.words(children+index*8, 2)
            if (key, child) == (descriptor['end_key'], 0):
                break
            if index == 1024 or str(key) in rows:
                raise ValueError('Unbounded or duplicate-key menu children')
            rows[str(key)] = dict(child=child, address=children+index*8+4,
                record=records+index*descriptor['record_bytes'] if records else 0)
        if records:
            view.read(records, len(rows)*descriptor['record_bytes'])
    return dict(address=address, menu_kind=words[0], kind=words[1], setting=words[2],
                children=children, records=records, row_count=len(rows), rows=rows)


def walk_graph(view, root_nodes, names, descriptor):
    """Keys identify edges, independently of their order or descriptor address."""
    parsed, nodes, slots, refused = {}, {}, {}, {}

    def visit(path, address, ancestors):
        if address in ancestors:
            return
        if len(ancestors) >= 12:
            refused[path] = 'Menu path exceeds the bounded depth'
            return
        try:
            if address not in parsed:
                parsed[address] = read_node(view, address, descriptor)
            node = parsed[address]
            context = sorted(name for name, index in names.items() if index == node['menu_kind'])
            if not context:
                raise ValueError('Descriptor lacks an independently named menu context')
        except ValueError as error:
            refused[path] = str(error)
            return
        nodes[path] = {key: value for key, value in node.items() if key != 'rows'} | dict(menu_kind_names=context)
        for key, row in node['rows'].items():
            edge = path+'/'+key
            slots[edge] = row
            if row['child']:
                visit(edge, row['child'], ancestors | {address})

    for name, index in sorted(names.items()):
        node = root_nodes.get(str(index))
        if node:
            visit(name, node['address'], set())
    return dict(unit=view.unit, nodes=nodes, slots=slots, refused=refused)


def read_xpp_node(view, address, descriptor):
    """Read one X-Processor Pro table using its checked byte offsets and widths."""
    fields=descriptor['fields'];widths=descriptor['field_bytes']
    def uint(field,default_width=4):
        width=widths.get(field,default_width)
        offset=fields[field]
        return int.from_bytes(view.read(address+offset,width),'little')
    size=descriptor['size']
    view.read(address,size)
    menu_index=uint('menu_id')
    setting=uint('setting_id')
    page_rows=uint('rows_per_page')
    if page_rows>1024:
        raise ValueError('Invalid X-Processor Pro menu page extent')
    children=uint('item_array')
    records=uint('handlers_pointer')
    parent=uint('parent_pointer')
    table_id=uint('table_id')
    rows={}
    if children:
        for index in range(1025):
            key,child=view.words(children+index*descriptor['child_bytes'],2)
            if key==descriptor['end_key']:
                break
            if index==1024 or str(key) in rows:
                raise ValueError('Unbounded or duplicate-key X-Processor Pro menu children')
            rows[str(key)]=dict(child=child,
                address=children+index*descriptor['child_bytes']+descriptor['row_child_offset'],
                record=records+index*descriptor['record_bytes'] if records else 0)
        if records:
            view.read(records,len(rows)*descriptor['record_bytes'])
    return dict(address=address,menu_index=menu_index,menu_kind=menu_index,kind=setting,setting=setting,
        rows_per_page=page_rows,parent=parent,children=children,records=records,table_id=table_id,
        row_count=len(rows),rows=rows)


def walk_xpp_graph(view, root_nodes, names, descriptor):
    """Follow keyed X-Processor Pro roots and their checked child tables."""
    parsed,nodes,slots,refused={},{},{},{}
    contexts={}
    for name,index in names.items():
        contexts.setdefault(index,[]).append(name)

    def visit(path,address,ancestors,root_names):
        if address in ancestors:
            return
        if len(ancestors)>=12:
            refused[path]='Menu path exceeds the bounded depth'
            return
        try:
            if address not in parsed:
                parsed[address]=read_xpp_node(view,address,descriptor)
            node=parsed[address]
        except ValueError as error:
            refused[path]=str(error)
            return
        names_for_path=root_names or contexts.get(node['menu_kind'],[])
        nodes[path]={key:value for key,value in node.items() if key!='rows'} | dict(
            menu_kind_names=sorted(names_for_path))
        for key,row in node['rows'].items():
            edge=path+'/'+key
            slots[edge]=row
            if row['child']:
                if len(nodes)>=8192:
                    refused[edge]='Menu table graph exceeds the descriptor bound'
                    continue
                visit(edge,row['child'],ancestors|{address},root_names)

    for name,index in sorted(names.items()):
        root=root_nodes.get(str(index))
        if root:
            visit(name,root['address'],set(),[name])
    return dict(unit=view.unit,nodes=nodes,slots=slots,refused=refused)


def role_kind_names(tree):
    """Menu-kind names of the checked role roots, for bodies without a menu-kind enum.

    The X20 generation names no menu kinds, but its tab page names the shooting,
    playback and setup roots (menu_tree roles). Each root's descriptor carries
    its own index as its menu kind, and the nodes under it carry the same kind,
    so the role's kind name (menu_core.MENU_ROLE_KINDS) names that context.
    """
    from .menu_core import MENU_ROLE_KINDS
    names = {}
    for role, index in tree['roles'].items():
        node = tree['nodes'].get(str(index))
        if role in MENU_ROLE_KINDS and node:
            names[MENU_ROLE_KINDS[role]] = index
    if not names:
        raise ValueError('No menu-kind enum and no checked role roots')
    return names


def graph(corpus):
    def locate():
        root = menu_layout.tree(corpus)
        try:
            names = menu_layout.enum_names(corpus, 'UI_MENU_KIND_SETUP')
        except ValueError:
            if root.get('roots_layout') == 'keyed':
                raise
            names = role_kind_names(root)
        view = corpus.in_unit(menu_layout.roots(corpus)['unit'])
        if root.get('roots_layout')=='keyed':
            result=walk_xpp_graph(view,root['nodes'],names,root['descriptor'])
        else:
            result = walk_graph(view, root['nodes'], names, root['descriptor'])
        corpus.diagnostics.append(dict(locator='menu_data.graph',
            descriptor=root['descriptor'], objects=len(result['nodes']), refused=result['refused'],
            proofs=[menu_layout.witness(view, a, root['descriptor']['size'])
                    for a in sorted({n['address'] for n in result['nodes'].values()})],
            slot_proofs=[menu_layout.witness(view, a, 4)
                         for a in sorted({n['address'] for n in result['slots'].values()})],
            record_proofs=[menu_layout.witness(view, a, size) for a, size in sorted({
                (n['records'], n['row_count']*root['descriptor']['record_bytes'])
                for n in result['nodes'].values() if n['records'] and n['row_count']})]))
        return result
    return corpus.cached('menu data graph', locate)


def compatible(left, right):
    return (left['kind'] == right['kind']
            and bool(set(left['menu_kind_names']) & set(right['menu_kind_names'])))


def _names_by_id(names):
    by_id = {}
    for name, value in names.items():
        by_id.setdefault(value, set()).add(name)
    return by_id


def graph_bindings(source, target, address, source_names, target_names):
    """Return every positive path, leaving ambiguity to the caller.

    Row keys are per-body menu-item IDs: the same path can reach another
    setting (X70 REC/28 is SHARPNESS, X100T REC/28 HIGHLIGHT TONE), so
    nodes that carry a setting must carry the same named setting.
    """
    source_names, target_names = _names_by_id(source_names), _names_by_id(target_names)

    def same_object(left, right):
        if not compatible(left, right):
            return False
        if not left['setting'] and not right['setting']:
            return True
        return bool(source_names.get(left['setting'], set()) & target_names.get(right['setting'], set()))

    rows = []
    for path, left in source['nodes'].items():
        right = target['nodes'].get(path)
        if not right or not same_object(left, right):
            continue
        for field in ('address', 'children', 'records'):
            if left[field] == address and right[field]:
                rows.append(dict(address=right[field], unit=target['unit'], reference_address=address,
                    kind='data', grade='semantic-data', fact='menu_data_graph',
                    field=f'nodes.{path}.{field}', reference_field=f'nodes.{path}.{field}'))
    for path, left in source['slots'].items():
        right = target['slots'].get(path)
        # The slot word must name the child reached by this same checked path.
        if (left['address'] == address and right and left['child'] and right['child']
                and path in source['nodes'] and path in target['nodes']):
            if not same_object(source['nodes'][path], target['nodes'][path]):
                continue
            rows.append(dict(address=right['address'], unit=target['unit'], reference_address=address,
                kind='data', grade='semantic-data', fact='menu_data_graph',
                field=f'slots.{path}.address', reference_field=f'slots.{path}.address'))
    return rows


def code_table_contract(view, code):
    """Bounded setting-ID load, 16-byte rows, and the three-column sentinel."""
    # XP4 scans rows by indexed loads instead of incrementing a row pointer.
    # Check the whole discriminator, including each terminator comparison and
    # branch, before accepting the materialized table address.
    shape = {0x0c: ('cmp', 'r0, ip'), 0x1c: ('ldr', 'lr, [ip, r0, lsl #2]'),
             0x20: ('cmp', 'lr, #0'), 0x28: ('mov', 'r0, #0'),
             0x2c: ('movw', 'r4, #0xffff'), 0x38: ('add', 'r5, lr, r0, lsl #4'),
             0x3c: ('ldr', 'r6, [r5, #4]'), 0x40: ('cmp', 'r6, r4'),
             0x48: ('ldr', 'r6, [r5, #8]'), 0x4c: ('cmp', 'r6, r4'),
             0x54: ('ldr', 'r5, [r5, #0xc]'), 0x58: ('cmp', 'r5, r4'),
             0x80: ('add', 'r0, r0, #1'), 0x84: ('ldr', 'ip, [lr, r0, lsl #4]'),
             0x88: ('cmp', 'ip, r4')}
    if code:
        start = code[0].address
        by_offset = {ins.address - start: ins for ins in code}
        # X100F and X-T20 walk each 16-byte row with two pointers. The
        # initial +0xc is the offset of the last column, not a row stride.
        indexed = by_offset.get(0x1c)
        xpp = indexed is not None and indexed.op_str == 'sb, [ip, r0, lsl #2]'
        if xpp:
            shape = {0x0c: ('cmp', 'r0, ip'), 0x1c: ('ldr', 'sb, [ip, r0, lsl #2]'),
                     0x20: ('cmp', 'sb, #0'), 0x28: ('mov', 'r4, sb'),
                     0x2c: ('add', 'ip, sb, #0xc'), 0x30: ('mov', 'r0, #0'),
                     0x34: ('movw', 'r6, #0xffff'), 0x38: ('mov', 'r7, ip'),
                     0x3c: ('ldr', 'r5, [ip, #-0xc]'), 0x40: ('cmp', 'r5, r6'),
                     0x48: ('ldr', 'r8, [ip, #-8]'), 0x4c: ('cmp', 'r8, r6'),
                     0x54: ('ldr', 'r8, [r4, #8]'), 0x58: ('cmp', 'r8, r6'),
                     0x60: ('ldr', 'r8, [r4, #0xc]'), 0x64: ('cmp', 'r8, r6'),
                     0xd0: ('add', 'r0, r0, #1'), 0xd4: ('add', 'r4, r4, #0x10'),
                     0xd8: ('add', 'ip, ip, #0x10')}
        if all(offset in by_offset and (by_offset[offset].mnemonic, by_offset[offset].op_str) == expected
               for offset, expected in shape.items()):
            def branch(offset, mnemonic, target):
                ins = by_offset.get(offset)
                return (ins is not None and ins.mnemonic == mnemonic and len(ins.operands) == 1
                        and ins.operands[0].type == 2 and ins.operands[0].imm == start + target)
            bound = by_offset.get(8)
            constants = list(menu_layout.materialized(code))
            bases = [p['value'] for p in constants if p['register'] == 'ip'
                     and p['sites'] == [start + 0x14, start + 0x18] and not p['condition']]
            if xpp:
                branches = (branch(0x10, 'bhi', 0xe0) and branch(0x24, 'beq', 0xe0)
                            and all(branch(offset, 'bne', 0x6c) for offset in (0x44, 0x50, 0x5c))
                            and branch(0x68, 'beq', 0xe0) and branch(0xdc, 'b', 0x38))
            else:
                branches = (branch(0x10, 'bhi', 0x60) and branch(0x24, 'beq', 0x60)
                            and branch(0x34, 'b', 0x84) and branch(0x44, 'bne', 0x90)
                            and branch(0x50, 'bne', 0x90) and branch(0x5c, 'bne', 0x90)
                            and branch(0x8c, 'beq', 0x38))
            if (bound and bound.mnemonic == 'movw' and bound.operands[1].type == 2
                    and bound.reg_name(bound.operands[0].reg) == 'ip'
                    and 1 <= bound.operands[1].imm + 1 <= 4096 and len(bases) == 1
                    and branches):
                count = bound.operands[1].imm + 1
                view.read(bases[0], count * 4)
                return dict(base=bases[0], count=count, terminator_words=4)
        if xpp:
            raise ValueError('Incomplete XPP setting conversion loop')
    menu_layout.require(code, r'^movw \w+, #0xffff$', r'^ldr \w+, \[\w+, #4\]$', r'^ldr \w+, \[\w+, #8\]$')
    # The row advance: X70 1.10 rows are four words (add ip, ip, #0x10); the
    # 2013 bodies' are three, the UI code and two code columns (X20 1.03
    # ui_setting_lookup_code 0x62e7d0: add ip, ip, #0xc).
    strides = {int(m.group(1), 16) for i in code if i.mnemonic == 'add'
               and (m := re.fullmatch(r'\w+, \w+, #(0x[0-9a-f]+)', i.op_str))
               and int(m.group(1), 16) in (0xc, 0x10)}
    if len(strides) != 1:
        raise ValueError('Setting code table lacks one checked row advance')
    row_bytes = strides.pop()
    hits = []
    for n, ins in enumerate(code[:-5]):
        if ins.mnemonic != 'cmp' or ins.op_str.split(',')[0] != 'r0':
            continue
        if code[n+1].mnemonic not in ('bhs', 'bhi'):
            continue
        operand = ins.operands[1]
        if operand.type == 2:
            bound = operand.imm
        elif (operand.type == 1 and n and code[n-1].mnemonic in ('mov', 'movw')
              and code[n-1].operands[0].reg == operand.reg and code[n-1].operands[1].type == 2):
            bound = code[n-1].operands[1].imm
        else:
            continue
        count = bound+(code[n+1].mnemonic == 'bhi')
        for p in menu_layout.materialized(code[n+2:n+6]):
            if p['condition'] or p['sites'][-1] != p['sites'][0]+4:
                continue
            following = next((i for i in code if i.address == p['sites'][-1]+4), None)
            if following and re.fullmatch(r'\w+, \['+p['register']+r', r0, lsl #2\]', following.op_str):
                after = [i for i in code if following.address < i.address <= following.address+8]
                register = following.reg_name(following.operands[0].reg)
                if (following.mnemonic == 'ldr' and 1 <= count <= 4096 and len(after) == 2
                        and (after[0].mnemonic, after[0].op_str) == ('cmp', register+', #0')
                        and after[1].mnemonic == 'beq'
                        and after[1].operands[0].imm == code[n+1].operands[0].imm
                        and following.address < code[n+1].operands[0].imm):
                    hits.append(dict(base=p['value'], count=count))
    if len(hits) != 1:
        raise ValueError('No unique checked setting-ID table load')
    return hits[0] if row_bytes == 16 else dict(hits[0], row_bytes=row_bytes)


def flag_table_contract(view, code):
    """Keyed availability tables: the EXR II shape, then the X-Processor 4 shape."""
    try:
        return exr2_flag_table_contract(view, code)
    except ValueError:
        return xp4_flag_table_contract(view, code)


def exr2_flag_table_contract(view, code):
    """Keyed 12-byte table scan with a null row pointer and fixed-size value rows.

    X70 1.10 value rows are 96 bytes; X30 1.03 rows are 108; X100T 1.11 rows
    are 36 (ui_setting_value_passes_primary_flags 0x8b5328: add r0, r0, #0x24).
    The stride is read from the single row-advance instruction, never assumed."""
    menu_layout.require(code, r'^ldr \w+, \[\w+, #0xc\]!$',
        r'^ldr \w+, \[\w+, #0x14\]$', r'^cmn \w+, #0x80000002$')
    strides = {int(m.group(1), 16) for i in code
               if (m := re.fullmatch(r'\w+, \w+, #(0x[0-9a-f]+)', i.op_str)) and i.mnemonic in ('add', 'addne')}
    strides = {s for s in strides if s in (0x24, 0x60, 0x6c)}
    if len(strides) != 1:
        raise ValueError('Missing instruction contract: one value-row stride (0x24, 0x60 or 0x6c)')
    value_bytes = strides.pop()
    hits = set()
    by_address = {i.address: i for i in code}
    for p in menu_layout.materialized(code):
        if p['condition'] or p['sites'][-1] != p['sites'][0]+4:
            continue
        load = by_address.get(p['sites'][-1]+4)
        compare = by_address.get(p['sites'][-1]+8)
        if not load or not compare or load.mnemonic != 'ldr':
            continue
        if load.op_str != load.reg_name(load.operands[0].reg)+', ['+p['register']+', #8]':
            continue
        if compare.mnemonic == 'cmp' and compare.op_str == load.reg_name(load.operands[0].reg)+', #0':
            hits.add(p['value'])
    if len(hits) != 1:
        raise ValueError('No unique checked availability table scan')
    return dict(base=hits.pop(), value_bytes=value_bytes)


FLAG_ACCESSORS = ('ui_setting_value_passes_primary_flags', 'ui_setting_find_primary_value',
                  'ui_setting_value_passes_secondary_flags',
                  'ui_setting_count_available_flagged_values')


def xp4_flag_table_contract(view, code):
    """X-Processor 4: 8-byte rows and 28-byte value records.

    The stock scan loads the first row's key and value pointer, steps 8 bytes
    with a writeback halfword key load, reads the ranged byte at +2, and walks
    28-byte value records to the stock sentinel. Each checked piece must belong
    to one table: the row address, its ranged byte, the sentinel comparison and
    the value stride, with the same materialized base behind both key loads.
    """
    menu_layout.require(code,
        r'^ldr \w+, \[\w+, #4\]$', r'^ldrh \w+, \[\w+\]$',
        r'^ldr \w+, \[\w+, #0xc\]$', r'^ldrh \w+, \[\w+, #8\]!$',
        r'^add \w+, \w+, \w+, lsl #3$', r'^ldrb \w+, \[\w+, #2\]$',
        r'^cmn \w+, #0x80000002$', r'^addne \w+, \w+, #0x1c$',
        r'^add \w+, \w+, #0x1c$')
    by_address = {ins.address: ins for ins in code}
    constants = list(menu_layout.materialized(code))
    bases = set()
    for ins in code:
        match = re.fullmatch(r'(\w+), (\w+), \1, lsl #3', ins.op_str)
        if ins.mnemonic != 'add' or match is None:
            continue
        row, source = match.group(1), match.group(2)
        following = by_address.get(ins.address + 4)
        if (following is None or following.mnemonic != 'ldrb'
                or following.op_str != following.reg_name(following.operands[0].reg)
                + f', [{row}, #2]'):
            continue
        earlier = [p for p in constants if p['register'] == source and not p['condition']
                   and p['sites'][-1] < ins.address]
        if not earlier:
            continue
        base = earlier[-1]['value']
        # The same base must feed the first row's key and value-pointer loads.
        for entry in (r'^ldrh \w+, \[{0}\]$', r'^ldr \w+, \[{0}, #4\]$'):
            pattern = re.compile(entry.format(re.escape(source)))
            if not any(p['value'] == base and p['register'] == source
                       and (load := by_address.get(p['sites'][-1] + 4)) is not None
                       and pattern.fullmatch(load.mnemonic + ' ' + load.op_str)
                       for p in constants):
                break
        else:
            bases.add(base)
    if len(bases) != 1:
        raise ValueError('No unique checked X-Processor 4 availability table scan')
    return dict(base=bases.pop(), row_bytes=8, key_bytes=2, ranged_offset=2,
                ranged_bytes=1, pointer_offset=4, value_bytes=28)


def masked_sites(corpus, pattern, mask):
    """Aligned instruction sites whose word matches under a register mask."""
    import struct as _struct
    sites = []
    for base, data in corpus.regions:
        for index, (word,) in enumerate(_struct.iter_unpack('<I', data[:len(data)//4*4])):
            if word & mask == pattern:
                sites.append(base + index*4)
    return sites


def checked_accessor(corpus, names, contract, minimum):
    hits, proofs = {}, []
    for name in names:
        def probe(view, entry):
            from .service_session import inspect
            code = inspect(view).code(entry)
            result = dict(unit=view.unit, **contract(view, code))
            return result, dict(function=menu_layout.witness(view, entry, len(code)*4))
        try:
            value, proof = corpus.verified_any_unit(name, probe)
        except ValueError:
            continue
        identity = tuple(sorted(value.items()))
        hits.setdefault(identity, set()).add(proof['entry'])
        proofs.append(proof)
    if (not hits and names == ('ui_setting_lookup_code',) and contract is code_table_contract
            and corpus.arch == 'arm32' and menu_layout.processor(corpus) in ('X-Processor 4', 'X-Processor Pro')):
        from .service_session import inspect
        # The indexed load nominates a function; the complete checked
        # instruction and branch contract still decides whether it qualifies.
        xpp = menu_layout.processor(corpus) == 'X-Processor Pro'
        opcode, size = ('00919ce7', 0xe0) if xpp else ('00e19ce7', 0x9c)
        for site in inspect(corpus).patterns(bytes.fromhex(opcode)):
            if site % 4:
                continue
            try:
                entry, end = corpus.function_at(site)
                if site != entry + 0x1c or end < entry + size:
                    continue
                code = corpus.instructions(entry, size)
                value = dict(unit=corpus.unit, **contract(corpus, code))
                proof = dict(entry=entry, function=menu_layout.witness(corpus, entry, size))
            except (ValueError, IndexError):
                continue
            hits.setdefault(tuple(sorted(value.items())), set()).add(entry)
            proofs.append(proof)
    if (not any(len(entries) >= minimum for entries in hits.values())
            and names == FLAG_ACCESSORS and contract is flag_table_contract
            and corpus.arch == 'arm32'
            and menu_layout.processor(corpus) == 'X-Processor 4'):
        from .service_session import inspect
        # The writeback key load nominates a function; the complete row,
        # ranged-byte and value-stride contract still decides.
        for site in masked_sites(corpus, 0x01f000b8, 0x0ff00fff):
            try:
                entry = corpus.function_at(site)[0]
                code = inspect(corpus).code(entry)
                value = dict(unit=corpus.unit, **contract(corpus, code))
                proof = dict(entry=entry, function=menu_layout.witness(corpus, entry, len(code)*4))
            except (ValueError, IndexError):
                continue
            hits.setdefault(tuple(sorted(value.items())), set()).add(entry)
            proofs.append(proof)
    qualified = [dict(identity) for identity, entries in hits.items() if len(entries) >= minimum]
    if len(qualified) != 1:
        raise ValueError('No unique independently checked menu table accessor')
    corpus.diagnostics.append(dict(locator='menu_data.tables', accessors=proofs))
    return qualified[0]


def tables(corpus):
    def locate():
        result = dict(code={}, flags={}, errors={})
        try:
            contract = checked_accessor(corpus, ('ui_setting_lookup_code',), code_table_contract, 1)
            view = corpus.in_unit(contract['unit'])
            result.update(unit=contract['unit'], code_base=contract['base'])
            row_bytes = contract.get('row_bytes', 16)
            if row_bytes != 16:
                result['code_row_bytes'] = row_bytes
            for key, pointer in enumerate(view.words(contract['base'], contract['count'])):
                if not pointer:
                    continue
                for n in range(1025):
                    row = view.words(pointer+n*row_bytes, row_bytes//4)
                    terminator_words = contract.get('terminator_words', 3)
                    if row[:terminator_words] == (0xffff,)*terminator_words:
                        break
                    if n == 1024:
                        raise ValueError('Unterminated setting conversion rows')
                result['code'][str(key)] = dict(address=pointer, slot=contract['base']+key*4,
                    count=n, sha256=menu_layout.digest(view.read(pointer, (n+1)*row_bytes)))
        except ValueError as error:
            result['errors']['code'] = str(error)
            result['code'] = {}
        try:
            contract = checked_accessor(corpus, FLAG_ACCESSORS, flag_table_contract, 2)
            view = corpus.in_unit(contract['unit'])
            result.update(unit=contract['unit'], flags_base=contract['base'])
            row_bytes = contract.get('row_bytes', 12)
            key_bytes = contract.get('key_bytes', 4)
            ranged_offset = contract.get('ranged_offset', 4)
            ranged_bytes = contract.get('ranged_bytes', 4)
            pointer_offset = contract.get('pointer_offset', 8)
            value_bytes = contract.get('value_bytes', 96)
            for n in range(4097):
                row = contract['base']+n*row_bytes
                key = int.from_bytes(view.read(row, key_bytes), 'little')
                ranged = int.from_bytes(view.read(row+ranged_offset, ranged_bytes), 'little')
                pointer = view.words(row+pointer_offset, 1)[0]
                if not pointer:
                    break
                if n == 4096 or str(key) in result['flags'] or ranged not in (0, 1):
                    raise ValueError('Unbounded, duplicate-key or malformed availability table')
                count = 3
                if not ranged:
                    for count in range(1025):
                        if view.words(pointer+count*value_bytes, 1)[0] == 0x7ffffffe:
                            count += 1
                            break
                    else:
                        raise ValueError('Unterminated availability values')
                result['flags'][str(key)] = dict(address=pointer, slot=row+pointer_offset,
                    ranged=ranged, count=count,
                    sha256=menu_layout.digest(view.read(pointer, count*value_bytes)))
        except ValueError as error:
            result['errors']['flags'] = str(error)
            result['flags'] = {}
        corpus.diagnostics.append(dict(locator='menu_data.table_ranges', errors=result['errors'],
            code_rows=len(result['code']), flag_rows=len(result['flags'])))
        return result
    return corpus.cached('menu symbol tables', locate)


def table_bindings(source_graph, target_graph, source, target, address, source_names=None, target_names=None):
    """Table rows keyed by setting ID, paired through the menu graph's paths.

    A setting no shared path reaches pairs by its name instead (the 2013
    bodies, whose menus share no paths with X70's: X20 1.03 names FILM
    SIMULATION 159 and its bracket choices 161-163 by caption, X70 410 and
    413-415)."""
    source_ids, target_ids = _names_by_id(source_names or {}), _names_by_id(target_names or {})

    def contradicted(left, right):
        """Menu-item IDs are per body: X70 REC/22 is FILM SIMULATION, X100S REC/22 SHARPNESS."""
        ours, theirs = source_ids.get(left['setting']), target_ids.get(right['setting'])
        return bool(ours and theirs and not ours & theirs)

    settings = {}
    for path, left in source_graph['nodes'].items():
        right = target_graph['nodes'].get(path)
        if right and compatible(left, right) and not contradicted(left, right):
            settings.setdefault(str(left['setting']), set()).add(str(right['setting']))
    if source_names and target_names:
        by_name = {}
        for value, names in target_ids.items():
            for name in names:
                by_name.setdefault(name, set()).add(str(value))
        for value, names in source_ids.items():
            if str(value) not in settings:
                named = set().union(*(by_name.get(name, set()) for name in names))
                if named:
                    settings[str(value)] = named
    rows = []
    for table in ('code', 'flags'):
        for key, left in source[table].items():
            mapped = settings.get(key, set())
            if len(mapped) != 1:
                continue
            target_key = next(iter(mapped))
            right = target[table].get(target_key)
            if not right or (table == 'flags' and left['ranged'] != right['ranged']):
                continue
            for field in ('address', 'slot'):
                if left[field] == address:
                    rows.append(dict(address=right[field], unit=target['unit'], reference_address=address,
                        kind='data', grade='semantic-data', fact='menu_symbol_tables',
                        field=f'{table}.{target_key}.{field}', reference_field=f'{table}.{key}.{field}'))
    for field in ('code_base', 'flags_base'):
        if source.get(field) == address and field in target:
            rows.append(dict(address=target[field], unit=target['unit'], reference_address=address,
                kind='data', grade='semantic-data', fact='menu_symbol_tables', field=field, reference_field=field))
    return rows


# Settings whose X70 reference nodes are recorded in the X70 menu_data_graph fact,
# so the loader can verify a renumbered binding (decomp/tools/mod_symbols.py).
SETTING_FALLBACK_NAMES = frozenset({'UI_SETP_FILM_SIM', 'UI_SETP_QUALITY', 'UI_SETP_NR',
                                    'UI_SETP_HIGHLIGHT', 'UI_SETP_SHADOW', 'UI_SETP_STILLCOLOR',
                                    'UI_SETP_SHARPNESS', 'UI_SETP_PIXEL'})


def setting_bindings(source, target, source_names, target_names, address):
    """Bind one node by menu context, kind, row count and setting name.

    Parent row keys are per-body menu-item IDs (X70 REC/22 is X30 REC/21),
    so this fallback ignores the path and requires the named setting instead.
    """
    source_names, target_names = _names_by_id(source_names), _names_by_id(target_names)
    rows = []
    for path, left in sorted(source['nodes'].items()):
        name = source_names.get(left['setting'])
        if not name or not name & SETTING_FALLBACK_NAMES:
            continue
        for field in ('address', 'children', 'records'):
            if left[field] != address or not name:
                continue
            for target_path, right in sorted(target['nodes'].items()):
                if (right[field] and compatible(left, right) and right['row_count'] == left['row_count']
                        and target_names.get(right['setting']) == name):
                    rows.append(dict(address=right[field], unit=target['unit'], reference_address=address,
                        kind='data', grade='semantic-data', fact='menu_data_graph',
                        field=f'nodes.{target_path}.{field}', reference_field=f'nodes.{path}.{field}'))
    return rows


def resolve(source, target, address):
    left, right = graph(source), graph(target)
    source_names, target_names = setting_names(source), setting_names(target)
    rows = graph_bindings(left, right, address, source_names, target_names)
    if not rows:
        rows = table_bindings(left, right, tables(source), tables(target), address, source_names, target_names)
    if not rows:
        rows = setting_bindings(left, right, source_names, target_names, address)
    identities = {(r['unit'], r['address']) for r in rows}
    target.diagnostics.append(dict(locator='menu_data.resolve', reference_address=address, candidates=rows))
    if len(identities) != 1:
        raise ValueError(f'{len(identities)} checked graph/table identities; unique target required')
    return rows[0]


def setting_names(corpus):
    """Setting IDs from the selected image's checked conditional string returns.

    EXR II updates without the strings (the 2013 UI generation) name their
    setting IDs through the reference nodes their caption paths bind
    (menu_captions.setting_names).
    """
    try:
        return menu_layout.enum_names(corpus,'UI_SETP_NONE')
    except ValueError as error:
        from . import menu_captions
        if (corpus.entry['id']==menu_captions.REFERENCE
                or menu_layout.processor(corpus)!='EXR Processor II'):
            raise
        from .corpus import Corpus
        reference=corpus.cached('caption reference',lambda:Corpus(menu_captions.REFERENCE,families=corpus.families))
        try:
            return menu_captions.setting_names(corpus,reference)
        except ValueError as caption_error:
            raise ValueError(f'{error}; captions: {caption_error}') from caption_error


def collect(corpus, *, include_graph=True):
    """Publish checked catalog contracts and explicit unresolved values."""
    from .facts import fact
    values={}
    operations=dict(tables=tables,setting_names=setting_names)
    selected=[('menu_symbol_tables','tables'),('menu_setting_names','setting_names')]
    if include_graph:
        operations['graph']=graph
        selected.insert(0,('menu_data_graph','graph'))
    for name,operation in selected:
        identity='menu_data.'+operation
        try:value=operations[operation](corpus)
        except (ValueError,KeyError,OSError) as error:
            corpus.diagnostics.append(dict(locator=identity,failure=str(error)))
            value=None
        if value is not None:
            value=dict(value)
            for key in ('refused','errors'):
                if key in value:
                    corpus.diagnostics.append(dict(locator=identity,**{key:value.pop(key)}))
            if operation=='tables':
                for key in ('code','flags'):
                    value[key]={name:{k:v for k,v in row.items() if k!='sha256'}
                                for name,row in value[key].items()}
        values[name]=fact(value,identity)
    return values
