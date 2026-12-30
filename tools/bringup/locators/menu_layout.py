"""Locate stock menu contracts from each update's instructions and ROM tables.

Names and corpus families are search hints. A result needs checked instructions
and bounded tables in the selected image. Nothing here executes guest code.
"""
import collections
import re
import struct

from tools import code_shape

from .facts import fact
from .menu_core import (ENUM_EXITS, MENU_ROLE_KINDS, MAX_ENUM_BYTES, cstring, digest, enum_block, enum_case,
                        enum_chain, enum_exit, enum_names, equal_branches, materialized, require,
                        witness)
from .service_session import inspect


def accessor(corpus, name, patterns):
    def instructions(view,entry):
        if name.startswith('ov48b_bitmap_'):
            from .identity import routine
            code=routine(view,entry,0x100)
            if not code or (code[-1].mnemonic,code[-1].op_str)!=('bx','lr'):
                raise ValueError('Bitmap getter lacks its bounded leaf return')
            if any(i.mnemonic in ('bl','blx') for i in code):raise ValueError('Bitmap getter is not a leaf')
            return code
        return inspect(view).code(entry)
    def probe(view, entry):
        code=instructions(view,entry)
        require(code,*patterns)
        if name=='menu_tree_copy_record':record_size(code)
        return dict(unit=view.unit,entry=entry),dict(proof=witness(view,entry,len(code)*4))
    try:value,_=corpus.verified_any_unit(name,probe)
    except ValueError:
        if name=='menu_tree_copy_record':
            hits=[]
            for words in ((0xe0831281,0xe3a02020),(0xe0831101,0xe3a02014)):
                for site in inspect(corpus).patterns(struct.pack('<2I',*words)):
                    try:entry,_=corpus.function_at(site)
                    except ValueError:continue
                    hits.append(dict(key=dict(unit=corpus.unit,address=entry),family='record-copy-instructions'))
            value,_=corpus.verify_candidates(name+' structural copy',hits,probe)
            view=corpus.in_unit(value['unit'])
            return view,instructions(view,value['entry'])
        if not name.startswith('ov48b_bitmap_'):raise
        from tools import firmware_registry as registry
        # An indexed name may be absent even when the compiler's getter body
        # is present. The prologue/add bytes are only candidates; the complete
        # getter contracts below still check fields, bounds and table arithmetic.
        prefix=struct.pack('<I',0xe2803401)
        hits=[]
        for unit in registry.unit_names(corpus.entry):
            for base,data in registry.regions(corpus.entry,unit):
                offset=0
                while (offset:=data.find(prefix,offset))>=0:
                    if not (base+offset)%4:
                        hits.append(dict(key=dict(unit=unit,address=base+offset),family='bitmap-getter-instructions'))
                    offset+=4
        value,_=corpus.verify_candidates(name+' structural getter',hits,probe)
    view=corpus.in_unit(value['unit'])
    return view,instructions(view,value['entry'])


def record_size(code):
    """Check the row-index arithmetic and the immediately following copy size."""
    text='\n'.join(i.mnemonic+' '+i.op_str for i in code)
    shapes={
        32: r'^add r1, r3, r1, lsl #5\nmov r2, #0x20\nbl ',
        20: r'^add r1, r1, r1, lsl #2\n(?:mov|cpy) r0, r2\nadd r1, r3, r1, lsl #2\nmov r2, #0x14\nbl ',
    }
    matches=[size for size,pattern in shapes.items() if re.search(pattern,text,re.MULTILINE)]
    if len(matches)!=1:raise ValueError('Record copy lacks a unique checked stride and size')
    return matches[0]


def validate_node_header(words, root_count):
    if words[0]>=root_count:raise ValueError('Root has an unbounded node index')
    if words[3]>1024:raise ValueError('Invalid menu descriptor')


def field_offset(code, mnemonic, destination, base):
    found={i.operands[1].mem.disp for i in code
           if i.mnemonic==mnemonic and len(i.operands)==2 and i.operands[1].type==3
           and i.reg_name(i.operands[0].reg)==destination
           and i.reg_name(i.operands[1].mem.base)==base and not i.operands[1].mem.index}
    if len(found)!=1:raise ValueError(f'Ambiguous {mnemonic} {destination} field of {base}')
    return next(iter(found))


def root_count(corpus, roots):
    def probe(view, entry):
        code=inspect(view).code(entry)
        found=set()
        for n,ins in enumerate(code[:-1]):
            if (ins.mnemonic!='ldr' or ins.op_str.split(',')[0]!='r3'
                    or ins.operands[1].type!=3 or ins.reg_name(ins.operands[1].mem.base)!='pc'):continue
            following=code[n+1]
            if (following.mnemonic!='add' or not following.op_str.startswith('ip, r3, #')):continue
            literal=ins.address+8+ins.operands[1].mem.disp
            start=view.words(literal,1)[0]
            end=start+following.operands[2].imm
            tail=code[n+2:]
            require(tail,r'^ldr r2, \[r3, #4\]!$',r'^cmp r3, ip\nbne ')
            if (start-roots)%4 or (end+4-roots)%4 or not 0<=start-roots<end+4-roots<=4096*4:
                raise ValueError('Reset loop is not a bounded range of this root table')
            found.add((end+4-roots)//4)
        if len(found)!=1:raise ValueError('Reset lacks one checked root-table end')
        return found.pop(),dict(reset=witness(view,entry,len(code)*4))
    for name in ('ui_menu_reset_secondary_root_values','ui_menu_reset_all_root_values'):
        try:return corpus.verified_any_unit(name,probe)[0]
        except ValueError:pass
    def report_probe(view,entry):
        # The empty current-menu report writes MENU_KIND_MAX and MENU_TYPE_MAX
        # before testing the current node. Their values are target instructions,
        # not copied enum numbers from the reference firmware.
        aliases={'r0'};stores={}
        for ins,before,after in view.dataflow(entry,0x100):
            ops=ins.operands
            if ins.mnemonic in ('bl','blx'):break
            # A conditional return does not restore registers on the path
            # continuing through the report initialization.
            if ins.mnemonic.startswith('pop') and ins.mnemonic!='pop':continue
            if ins.mnemonic=='str' and len(ops)==2 and ops[1].type==3:
                mem=ops[1].mem
                if ins.reg_name(mem.base) in aliases and not mem.index:
                    value=before.get(ins.reg_name(ops[0].reg))
                    if value is not None:stores[mem.disp]=value[0]
            copied=((ins.mnemonic=='mov' and len(ops)==2 and ops[1].type==1
                     and ins.reg_name(ops[1].reg) in aliases)
                    or (ins.mnemonic in ('add','adds','sub','subs') and len(ops)==3
                        and ops[1].type==1 and ins.reg_name(ops[1].reg) in aliases
                        and ops[2].type==2 and ops[2].imm==0))
            for reg in ins.regs_access()[1]:aliases.discard(ins.reg_name(reg))
            if copied:aliases.add(ins.reg_name(ops[0].reg))
        if (stores.get(0)!=1 or not 1<=stores.get(4,0)<=4096
                or not 1<=stores.get(8,0)<=32 or not all(stores.get(i)==0 for i in range(12,44,4))):
            raise ValueError('Current-menu report lacks checked empty-node enum sentinels')
        return stores[4],dict(report=witness(view,entry,0x100),empty_report=stores)
    return corpus.verified_any_unit('ui_menu_collect_current_report',report_probe)[0]


def roots(corpus):
    """Keep independently proved root counts when later layout checks refuse."""
    if processor(corpus)=='X-Processor Pro':
        return corpus.cached('menu roots contract',lambda:xpp_roots(corpus))
    if processor(corpus)=='X-Processor 4':
        return corpus.cached('menu roots contract',lambda:xp4_roots(corpus))
    def locate():
        view,describe=accessor(corpus,'menu_tree_describe_child',[
            r'^ldr r6, \[r3, r0, lsl #2\]$',
            r'^add r4, r3, r7, lsl #3$',r'^ldr r4, \[r4, #4\]$',r'^ldr r0, \[r6, #8\]$'])
        children_offset=field_offset(describe,'ldr','r3','r6')
        constants=[v['value'] for v in materialized(describe)
                   if v['register']=='r3' and v['condition']=='']
        if len(constants)!=1:raise ValueError('Root accessor lacks one table base')
        roots_base=constants[0]
        try:
            kinds=enum_names(corpus,'UI_MENU_KIND_SETUP')
            count=kinds['UI_MENU_KIND_MAX']
        except ValueError as error:
            kinds={};corpus.diagnostics.append(dict(locator='menu_layout.root_names',rejected=str(error)))
            count=root_count(corpus,roots_base)
        if not 1<=count<=4096:raise ValueError('Unbounded root table')
        roles={role:kinds[name] for role,name in MENU_ROLE_KINDS.items() if name in kinds}
        try:
            tab,tab_proof=tab_roles(view,roots_base,count,children_offset)
        except ValueError as error:
            tab=None
            corpus.diagnostics.append(dict(locator='menu_layout.tab_roles',rejected=str(error)))
        if tab is not None:
            for role,index in tab.items():
                if role in roles and roles[role]!=index:
                    raise ValueError(f'Tab root {role} role conflicts with the menu kind enum')
            roles.update(tab)
            corpus.diagnostics.append(dict(locator='menu_layout.tab_roles',**tab_proof))
        # A named kind whose root table entry is null is not a menu this body
        # has. X100T 1.11 names UI_MENU_KIND_SETUP_SAVE but lists FORMAT on
        # SET-UP and registers no SAVE DATA SET-UP page.
        unbound=[role for role,index in roles.items()
                 if not 0 <= index < count or view.words(roots_base+index*4,1)[0]==0]
        for role in unbound:
            del roles[role]
        if unbound:
            corpus.diagnostics.append(dict(locator='menu_layout.roots',unbound_roles=sorted(unbound)))
        if 'quick_menu' in roles:
            if not 0 <= roles['quick_menu'] < count:
                raise ValueError('Quick menu root is outside the checked root table')
            pointer, = view.words(roots_base+roles['quick_menu']*4,1)
            if not pointer or view.words(pointer,1)[0] != roles['quick_menu']:
                raise ValueError('Quick menu root differs from its named node index')
        # Empty roots of a function-view kind: no stock menu reaches them and
        # stock's root dispatcher treats every FUNC_* kind alike, so a card
        # page may lease one. Ids stay ascending; the lease order and the
        # cursor floor are mod policy, not firmware evidence.
        page_roots = []
        if kinds:
            by_id = {index: name for name, index in kinds.items()
                     if name.startswith('UI_MENU_KIND_')}
            for index in range(count):
                pointer, = view.words(roots_base + index * 4, 1)
                if not pointer and by_id.get(index, '').startswith('UI_MENU_KIND_FUNC_'):
                    page_roots.append(index)
        corpus.diagnostics.append(dict(locator='menu_layout.roots',root_table=witness(view,roots_base,count*4)))
        return dict(unit=view.unit,roots_address=roots_base,root_count=count,roles=roles,
            children_offset=children_offset,child_bytes=8,
            role_names_resolved=bool(kinds),page_roots=page_roots)
    return corpus.cached('menu roots contract',locate)


# X-Processor 4 bodies (xt4-212, xt3-511, xe4-201, xt30-201 and the other XP4
# updates) carry no family-index name for their child reader, so it is proved by
# shape. menu_tree_describe_child stores the empty-row sentinel 0x80000001 with
# `mvn r2, #0x80000001`, reads its child list at node+0x14 as 8-byte rows, and
# its first call is the keyed root search. That search walks {u16 kind, u32 node}
# pairs at 8-byte stride from one table base.
XP4_CHILDREN_OFFSET = 0x14
XP4_ROOT_STRIDE = 8
XP4_ROOT_END = 0xffff
XP4_SENTINEL_WORD = 0xe3e02106  # mvn r2, #0x80000001


def xp4_root_lookup(view, target):
    """The keyed root search: its table base from the one unconditional MOVW/MOVT pair."""
    code = inspect(view).code(target)
    require(code, r'^ldrh r3, \[r3\]$', r'^ldr r2, \[r3, #4\]$', r'^cmp r3, r0$',
            r'^ldrh r1, \[r3, #8\]!$', r'^cmp r1, r0$', r'^ldr r2, \[r3, #0xc\]$')
    bases = {v['value'] for v in materialized(code)
             if v['register'] == 'r3' and v['condition'] == ''}
    if len(bases) != 1:
        raise ValueError('XP4 root search lacks one table base')
    return bases.pop(), witness(view, target, len(code) * 4)


def xp4_describe_probe(view, entry):
    code = inspect(view).code(entry)
    text = [i.mnemonic + ' ' + i.op_str for i in code]
    require(code, r'^mvn r2, #0x80000001$', r'^ldrh \w+, \[\w+, #4\]$')
    loads = {m.group(1) for t in text
             for m in [re.fullmatch(r'ldr (\w+), \[\w+, #' + hex(XP4_CHILDREN_OFFSET) + r'\]', t)] if m}
    # The node's own child list is the one whose register indexes 8-byte rows;
    # the child's +0x14 load in the same body feeds no row index.
    children = {reg for reg in loads
                if any(re.fullmatch(r'add \w+, ' + reg + r', \w+, lsl #3', t) for t in text)}
    if len(children) != 1:
        raise ValueError('XP4 child reader lacks one child list at +0x14')
    children_reg, = children
    calls = [i for i in code if i.mnemonic == 'bl' and i.operands[0].type == 2]
    if not calls:
        raise ValueError('XP4 child reader has no root search call')
    target = calls[0].operands[0].imm
    base, lookup = xp4_root_lookup(view, target)
    value = dict(unit=view.unit, entry=entry, root_search=target, roots_address=base,
                 children_offset=XP4_CHILDREN_OFFSET)
    return value, dict(proof=witness(view, entry, len(code) * 4), root_search=lookup)


def xp4_describe(corpus):
    """menu_tree_describe_child on XP4, located by the sentinel store and proved by shape."""
    hits = []
    for site in corpus.patterns(struct.pack('<I', XP4_SENTINEL_WORD)):
        try:entry, _ = corpus.function_at(site)
        except ValueError:continue
        hits.append(dict(key=dict(unit=corpus.unit, address=entry), family='xp4-child-sentinel'))
    value, _ = corpus.verify_candidates('menu_tree_describe_child XP4 structural', hits, xp4_describe_probe)
    return corpus.in_unit(value['unit']), value


def xp4_roots(corpus):
    """The XP4 root table: one {u16 kind, u32 node} pair per UI_MENU_KIND, keyed by kind."""
    view, describe = xp4_describe(corpus)
    base = describe['roots_address']
    kinds = enum_names(corpus, 'UI_MENU_KIND_SETUP')
    # The keyed table holds kinds 0..n-1 and ends at a 0xffff key; the enum's
    # UI_MENU_KIND_MAX names more kinds than this table carries.
    nodes = {}
    for index in range(4097):
        if index == 4096:
            raise ValueError('XP4 root table lacks a bounded terminator')
        key, node = view.words(base + index * XP4_ROOT_STRIDE, 2)
        if key == XP4_ROOT_END:
            break
        if key != index:
            raise ValueError('XP4 root table key differs from its kind index')
        # The node's +0 word packs its menu index in the low half and a setting in the high half.
        if node and view.words(node, 1)[0] & 0xffff != index:
            raise ValueError('XP4 root node index differs from its kind')
        nodes[index] = node
    count = index
    if not 1 <= count <= 4096:
        raise ValueError('Unbounded root table')
    roles = {role: kinds[name] for role, name in MENU_ROLE_KINDS.items() if name in kinds}
    unbound = [role for role, index in roles.items() if not nodes.get(index)]
    for role in unbound:
        del roles[role]
    if unbound:
        corpus.diagnostics.append(dict(locator='menu_layout.roots', unbound_roles=sorted(unbound)))
    by_id = {index: name for name, index in kinds.items() if name.startswith('UI_MENU_KIND_')}
    page_roots = [index for index in range(count)
                  if not nodes[index] and by_id.get(index, '').startswith('UI_MENU_KIND_FUNC_')]
    corpus.diagnostics.append(dict(locator='menu_layout.roots',
                                   root_table=witness(view, base, count * XP4_ROOT_STRIDE),
                                   describe=describe))
    return dict(unit=view.unit, roots_address=base, root_count=count, roles=roles,
                roots_layout='keyed',
                descriptor=dict(kind_offset=0, kind_bytes=2, table_offset=4, table_bytes=4,
                                stride=XP4_ROOT_STRIDE),
                children_offset=XP4_CHILDREN_OFFSET, child_bytes=8,
                role_names_resolved=True, page_roots=page_roots)


XP4_NODE_BYTES = 0x20
XP4_PARENT_OFFSET = 0x10
XP4_RECORDS_OFFSET = 0x18
XP4_RECORD_BYTES = 0x30
XP4_END_KEY = 0x7ffffffe
XP4_MAX_ROWS = 1024
XP4_MAX_ROWS_PER_PAGE = 256
# The published menu_tree fields of the 0x20-byte header (see xp4_menu_tables.FIELDS).
XP4_FIELDS = dict(menu_id=0x00, type_code=0x02, setting_id=0x04, rows_per_page=0x08,
                  flags_word=0x0c, parent_pointer=XP4_PARENT_OFFSET, item_array=XP4_CHILDREN_OFFSET,
                  handlers_pointer=XP4_RECORDS_OFFSET)


def xp4_records(corpus, root_search):
    """Record table of a menu node: node+0x18 indexed by row at a 0x30 stride.

    The record accessors are the callers of the keyed root search that load
    node+0x18, multiply a constant by the row and index the table by the product.
    At least one accessor must exist, and every accessor must agree.
    """
    accessors = []
    shapes = set()
    for start, data in corpus.regions:
        for offset in range(0, len(data) - 3, 4):
            word = int.from_bytes(data[offset:offset + 4], 'little')
            if (word & 0x0f000000) != 0x0b000000 or word >> 28 == 0xf:
                continue  # not a bl with a condition
            imm = word & 0xffffff
            imm -= (imm & 0x800000) << 1
            site = start + offset
            if site + 8 + imm * 4 != root_search:
                continue
            text = [i.mnemonic + ' ' + i.op_str for i in corpus.instructions(site + 4, 0x60)]
            for k, line in enumerate(text):
                load = re.fullmatch(r'ldr (\w+), \[\w+, #(0x[0-9a-f]+)\]', line)
                if not load or int(load.group(2), 16) != XP4_RECORDS_OFFSET:
                    continue
                window = text[k + 1:k + 12]
                stride = [re.fullmatch(r'mov (\w+), #(0x30)', w) for w in window]
                stride = [m.group(1) for m in stride if m]
                for reg in stride:
                    if any(re.fullmatch(r'mla \w+, %s, \w+, %s' % (reg, re.escape(load.group(1))), w)
                           for w in window):
                        accessors.append(site)
                        shapes.add((XP4_RECORDS_OFFSET, XP4_RECORD_BYTES))
    if not accessors or len(shapes) != 1:
        raise ValueError('X-Processor 4 record accessors lack one checked +0x18 stride')
    return XP4_RECORDS_OFFSET, XP4_RECORD_BYTES, [witness(corpus, site, 0x60) for site in accessors]


def xp4_cursor(corpus, children_offset, parent_offset):
    """The menu cursor: node pointer at +0, selected row at +8, and a parent walk over node+parent.

    A candidate base is a movw/movt address whose window loads the node at +0,
    reads the child list and parent of that node, reads the row at +8, and walks
    up through the parent field until it is zero. Exactly one base must pass.
    """
    loads, walks = {}, set()
    for start, data in corpus.regions:
        for offset in range(0, len(data) - 7, 4):
            low = struct.unpack_from('<I', data, offset)[0]
            if (low & 0x0ff00000) != 0x03000000:
                continue
            rd = (low >> 12) & 0xf
            high = struct.unpack_from('<I', data, offset + 4)[0]
            if (high & 0x0ff00000) != 0x03400000 or (high >> 12) & 0xf != rd:
                continue
            value = (((low >> 4) & 0xf000) | (low & 0xfff)) | ((((high >> 4) & 0xf000) | (high & 0xfff)) << 16)
            site = start + offset
            # Prefilter: some ldr through the base register in the next 24 words.
            window = [struct.unpack_from('<I', data, offset + 4 * k)[0]
                      for k in range(24) if offset + 4 * k + 4 <= len(data)]
            if not any((w & 0x0ff00000) in (0x05100000, 0x05900000) and (w >> 16) & 0xf == rd for w in window):
                continue
            base = 'r%d' % rd
            text = [i.mnemonic + ' ' + i.op_str for i in corpus.instructions(site, 0x60)]
            found = [m for m in (re.fullmatch(r'ldr (\w+), \[%s\]' % base, t) for t in text) if m]
            if not found:
                continue
            n = found[0].group(1)
            # Capstone prints offsets below ten in decimal, so the row offset is `#8`.
            if (any(re.fullmatch(r'ldr \w+, \[%s, #8\]' % base, t) for t in text)
                    and any(re.fullmatch(r'ldr \w+, \[%s, #%s\]' % (n, hex(children_offset)), t) for t in text)
                    and any(re.fullmatch(r'ldr \w+, \[%s, #%s\]' % (n, hex(parent_offset)), t) for t in text)):
                loads.setdefault(value, []).append(site)
            # The upward walk: a self-loading parent field tested against zero, then a loop branch.
            for k, t in enumerate(text[:-2]):
                step = re.fullmatch(r'ldr (\w+), \[\1, #%s\]' % hex(parent_offset), t)
                if step and re.fullmatch(r'cmp %s, #0' % step.group(1), text[k + 1]) and text[k + 2].startswith('bne '):
                    walks.add(value)
    bases = {value: sites for value, sites in loads.items() if value in walks}
    if len(bases) != 1:
        raise ValueError(f'X-Processor 4 menu cursor: {len(bases)} checked bases')
    base, sites = next(iter(bases.items()))
    return base, [witness(corpus, site, 0x60) for site in sites]


def xp4_walk(view, roots, children_offset):
    """Every node reached from the roots, with the nodes that list it, and each node's rows."""
    listers, rows, seen = {}, {}, set()
    stack = [root for root in roots if root]
    seen.update(stack)
    while stack:
        node = stack.pop()
        children = view.words(node + children_offset, 1)[0]
        rows[node] = []
        if not children:
            continue
        for index in range(XP4_MAX_ROWS + 1):
            if index == XP4_MAX_ROWS:
                raise ValueError('XP4 menu rows lack a bounded terminator')
            key, child = view.words(children + index * 8, 2)
            if key == XP4_END_KEY:
                if child:
                    raise ValueError('XP4 menu row terminator carries a child')
                break
            if key > XP4_END_KEY or child % 4:
                raise ValueError('XP4 menu row is not a key/pointer pair')
            if not child:
                continue
            rows[node].append((key, child))
            listers.setdefault(child, set()).add(node)
            if child not in seen:
                seen.add(child)
                stack.append(child)
    return listers, rows


def xp4_tree(corpus):
    """X-Processor 4 menu tree: 0x20-byte headers reached from the keyed root table.

    The header is {u16 menu id, u8 type code, u8 flags, u16 setting, u16 reserved,
    u32 rows per page, u32 flags word, u32 parent, u32 rows, u32 records, u32 id}.
    Each proof is an accessor's instructions or the node graph of this image; a
    failed proof raises ValueError.
    """
    roots_table = roots(corpus)
    view = corpus.in_unit(roots_table['unit'])
    base, count = roots_table['roots_address'], roots_table['root_count']
    _, describe = xp4_describe(corpus)
    children_offset = describe['children_offset']
    if children_offset != XP4_CHILDREN_OFFSET:
        raise ValueError('X-Processor 4 child reader and roots disagree on the child list')
    records_offset, record_bytes, record_proof = xp4_records(corpus, describe['root_search'])
    cursor, cursor_proof = xp4_cursor(corpus, children_offset, XP4_PARENT_OFFSET)
    pointers = [view.words(base + index * 8 + 4, 1)[0] for index in range(count)]
    listers, rows = xp4_walk(view, pointers, children_offset)
    reached = set(rows)
    # The node size is the header's stride: no two reached headers overlap, and the
    # most common gap between them is one header.
    addresses = sorted(reached)
    gaps = collections.Counter(b - a for a, b in zip(addresses, addresses[1:]))
    if not gaps or min(gaps) < XP4_NODE_BYTES or gaps.most_common(1)[0][0] != XP4_NODE_BYTES:
        raise ValueError('X-Processor 4 menu headers do not pack at the 0x20-byte stride')
    nodes = {}
    for index, pointer in enumerate(pointers):
        if not pointer:
            continue
        words = view.words(pointer, XP4_NODE_BYTES // 4)
        if words[0] & 0xffff != index:
            raise ValueError('XP4 menu root index differs from its kind')
        if words[2] > XP4_MAX_ROWS_PER_PAGE:
            raise ValueError('XP4 menu header has an unbounded page size')
        if ((words[0] >> 16) & 0xff) > 0xf:
            raise ValueError('XP4 menu header has a type code outside the proved range')
        children, records = words[children_offset // 4], words[records_offset // 4]
        if bool(children) != bool(records):
            raise ValueError('XP4 menu header names one of its child list and record table')
        node_rows = rows[pointer]
        record_data = view.read(records, len(node_rows) * record_bytes) if records and node_rows else b''
        nodes[str(index)] = dict(address=pointer, node_index=words[0] & 0xffff, kind=(words[0] >> 16) & 0xff,
            setting=words[1] & 0xffff, rows_per_page=words[2], flags_word=words[3],
            parent=words[XP4_PARENT_OFFSET // 4], children=children, records=records,
            table_id=words[7], row_count=len(node_rows), rows=[dict(key=k, child=c) for k, c in node_rows],
            node_sha256=digest(view.read(pointer, XP4_NODE_BYTES)),
            children_sha256=digest(view.read(children, (len(node_rows) + 1) * 8)) if children else None,
            records_sha256=digest(record_data))
    # A child header's parent is one of the headers that list it; a root's parent is zero or reached.
    roots_reached = set(pointers)
    for node in reached:
        parent = view.words(node + XP4_PARENT_OFFSET, 1)[0]
        if node in roots_reached:
            if parent and parent not in reached:
                raise ValueError('XP4 menu root names a parent outside the reached graph')
        elif parent not in listers.get(node, ()):
            raise ValueError('XP4 menu header names a parent that does not list it')
    corpus.diagnostics.append(dict(locator='menu_layout.xp4_tree', records=record_proof,
                                   cursor=cursor_proof, node_gaps=dict(gaps), reached=len(reached)))
    return dict(roots_address=base, root_count=count, cursor_address=cursor, roles=roots_table['roles'],
        roots_layout='keyed', nodes=nodes,
        descriptor=dict(size=XP4_NODE_BYTES, children_offset=children_offset, records_offset=records_offset,
            child_bytes=8, record_bytes=record_bytes, end_key=XP4_END_KEY, fields=XP4_FIELDS))


def tab_roles(view, roots_base, count, children_offset):
    """Name the three stock tab groups when the firmware omits menu-kind names.

    Root zero is the top tab page. Its rows are contiguous groups pointing to
    the shooting, playback and setup roots. Every group pointer must be one
    checked root-table entry, and that node's menu id must equal its index.
    """
    pointer=view.words(roots_base,1)[0]
    if not pointer:raise ValueError('Tab root is null')
    words=view.words(pointer,children_offset//4+1)
    if words[0]!=0:raise ValueError('Tab root is not root zero')
    children=words[children_offset//4]
    if not children:raise ValueError('Tab root has no child rows')
    groups=[];current=None;row=0
    for row in range(1025):
        key,child=view.words(children+row*8,2)
        if (key,child)==(0x7ffffffe,0):break
        if row==1024:raise ValueError('Tab root rows lack a bounded terminator')
        if not child:raise ValueError('Tab root row has no child')
        if current is None or current[0]!=child:
            if current is not None:groups.append(current)
            current=[child,0]
        current[1]+=1
    if current is not None:groups.append(current)
    if len(groups)!=3:
        raise ValueError(f'Tab root has {len(groups)} child groups, not shooting/playback/setup')
    pointers=list(view.words(roots_base,count))
    indices=[]
    for child,_ in groups:
        hits=[index for index,value in enumerate(pointers) if value==child]
        if len(hits)!=1:raise ValueError('Tab group child is not one root-table entry')
        index=hits[0]
        if view.words(child,1)[0]!=index:
            raise ValueError('Tab group child menu id differs from its root index')
        indices.append(index)
    if indices[0]!=1:raise ValueError('Tab root shooting group is not root one')
    roles=dict(shooting=indices[0],playback=indices[1],setup=indices[2])
    return roles,dict(tab_root=witness(view,pointer,children_offset+4),
                      rows=witness(view,children,(row+1)*8),groups=indices)


XPP_TABLE_BYTES = 0x1c
XPP_RECORD_BYTES = 0x30


def processor(corpus):
    return corpus.entry.get('generation', {}).get('processor')


def xpp_kind_lookup(corpus):
    """X-Processor Pro: the menu-kind lookup over its {u8 kind, u32 table} list.

    The list ends at a null table word; the search compares byte keys 8 bytes
    apart. One function in the image must have this shape and one list base.
    """
    p=inspect(corpus)
    found={}
    # X-T20/X-T2 compare u8 kinds (ldrb); X-H1 2.15 compares u16 kinds
    # (ldrh r1,[r3,#8]! = 0xe1f310b8) over the same 8-byte-stride list.
    # Accept both encodings; the descriptor parser still reads the low kind byte.
    for word in (0xe5f31008,0xe1f310b8):
      for site in p.patterns(struct.pack('<I',word)):
        for entry in range(site-4,max(0,site-0x60),-4):
            if corpus.words(entry,2)!=(0xe52db004,0xe28db000):continue
            code=corpus.instructions(entry,0x80)
            try:require(code,r'^ldr r2, \[r3, #4\]$',r'^cmp r2, #0$',r'^ldr[hb] r3, \[r3\]$',r'^cmp r3, r0$',
                        r'^ldr[hb] r1, \[r3, #8\]!$',r'^cmp r1, r0$',r'^ldr r2, \[r3, #0xc\]$')
            except ValueError:break
            bases={v['value'] for v in materialized(code) if v['register']=='r3' and v['condition']==''}
            if len(bases)==1:found[entry]=(bases.pop(),code)
            break
    if len(found)!=1:raise ValueError(f'X-Processor Pro menu kind lookup: {len(found)} checked functions')
    entry,(base,code)=next(iter(found.items()))
    return entry,base,witness(corpus,entry,len(code)*4)


def xpp_record_stride(corpus, lookup):
    """A caller of the kind lookup indexes the table's +0x14 records by row * 48."""
    p=inspect(corpus)
    callers=[]
    offsets=set()
    for start,data in corpus.regions:
        for offset in range(0,len(data)-3,4):
            word=int.from_bytes(data[offset:offset+4],'little')
            if word&0xff000000!=0xeb000000:continue
            address=start+offset
            if address+8+(((word&0xffffff)^0x800000)-0x800000)*4!=lookup:continue
            code=corpus.instructions(address+4,0x80)
            text='\n'.join(i.mnemonic+' '+i.op_str for i in code)
            # X-H1 2.15 menu tables carry one extra word: records at +0x18,
            # children at +0x14 and table id at +0x1c, rather than +0x14/+0x10/+0x18.
            found=re.search(r'^ldr r3, \[r0, #0x(14|18)\]$',text,re.MULTILINE)
            if found is None:continue
            try:require(code,r'^add (\w+), \1, \1, lsl #1$',r'^add r1, r3, \w+, lsl #4$')
            except ValueError:continue
            offsets.add(int(found.group(1),16))
            callers.append(witness(corpus,address,0x84))
    if not callers:raise ValueError('No caller indexes X-Processor Pro menu records')
    if len(offsets)!=1:raise ValueError('X-Processor Pro menu record offsets disagree')
    return XPP_RECORD_BYTES,callers,offsets.pop()


def xpp_cursor(corpus, children_offset):
    """The menu cursor: node at +0, selected row at +8, rows at node+0x10 in 8-byte pairs."""
    p=inspect(corpus)
    bases={}
    for site in p.patterns(struct.pack('<I',0xe0830182)):  # add r0, r3, r2, lsl #3
        code=corpus.instructions(site-0x40,0x60)
        try:require(code,r'^ldr r4, \[r3\]$',r'^ldr r2, \[r3, #8\]$',
                    r'^ldr r3, \[r4, #%#x\]$'%children_offset,r'^add r0, r3, r2, lsl #3$')
        except ValueError:continue
        for v in materialized(code):
            if v['register']=='r3' and v['condition']=='':bases.setdefault(v['value'],[]).append(site)
    if len(bases)!=1:raise ValueError(f'X-Processor Pro menu cursor: {len(bases)} checked bases')
    base,sites=next(iter(bases.items()))
    return base,[witness(corpus,site-0x40,0x60) for site in sites]


def xpp_tree(corpus):
    """X-Processor Pro menus: 28-byte tables reached by kind through a keyed list.

    Root entries are `{u8 kind, padding, table pointer}`. Each pointed-to table has a
    u16 menu index, u16 setting, rows-per-page, flags, parent, rows (`{key, child}`
    pairs ending in key 0x7ffffffe), 48-byte resource records, and table ID.
    """
    lookup,base,lookup_proof=xpp_kind_lookup(corpus)
    record_bytes,record_proof,records_offset=xpp_record_stride(corpus,lookup)
    shift=records_offset-0x14
    # X-H1 2.15 carries one extra leading word: the true setp id sits in the
    # second word and rows-per-page in the third, while the older XPP layout
    # packs the setp id into the high half of word 0. Publish the located field,
    # never the flags half, so consumers like film_parts see the real id.
    extra_word=shift//4
    children_offset=records_offset-4
    table_bytes=records_offset+8
    cursor,cursor_proof=xpp_cursor(corpus,children_offset)
    kinds=enum_names(corpus,'UI_MENU_KIND_SETUP')
    roles={role:kinds[name] for role,name in dict(
        shooting='UI_MENU_KIND_REC_TAB_IMAGE',setup='UI_MENU_KIND_SETUP').items() if name in kinds}
    if set(roles)!={'shooting','setup'}:
        raise ValueError('X-Processor Pro shooting/setup menu roles are unresolved')
    nodes={}
    for index in range(4097):
        if index==4096:raise ValueError('Menu kind list lacks a bounded terminator')
        key=corpus.read(base+index*8,1)[0];pointer=corpus.words(base+index*8+4,1)[0]
        if not pointer:break
        words=corpus.words(pointer,table_bytes//4)
        if words[0]&0xff!=key:raise ValueError(f'Menu table {pointer:#x} does not hold its kind {key:#x}')
        if str(key) in nodes:raise ValueError('Menu kind list repeats a kind')
        rows=[]
        children,records=words[children_offset//4],words[records_offset//4]
        if children:
            for row in range(1025):
                if row==1024:raise ValueError('Menu rows lack a bounded terminator')
                row_key,child=corpus.words(children+row*8,2)
                if row_key==0x7ffffffe:break
                rows.append(dict(key=row_key,child=child))
        record_data=corpus.read(records,len(rows)*record_bytes) if records and rows else b''
        nodes[str(key)]=dict(address=pointer,node_index=words[0]&0xffff,kind=key,
            setting=(words[0]>>16) if not extra_word else (words[1]&0xffff),
            rows_per_page=words[1] if not extra_word else words[2],
            parent=words[(0xc+shift)//4],children=children,records=records,
            row_count=len(rows),rows=rows,table_id=words[table_bytes//4-1],node_sha256=digest(corpus.read(pointer,table_bytes)),
            children_sha256=digest(corpus.read(children,(len(rows)+1)*8)) if children else None,
            records_sha256=digest(record_data))
    # SETUP sub-pages named by the firmware's own kind enum. Each must be a located
    # node whose parent is the SETUP page, so a renumbered or absent page stays unbound.
    setup_node=nodes.get(str(roles['setup']))
    for role,name in dict(button_dial='UI_MENU_KIND_SETUP_BUTTON_SETTING',save_data='UI_MENU_KIND_SETUP_SAVE',
                          edit_quick_menu='UI_MENU_KIND_SETUP_Q_SET').items():
        node=nodes.get(str(kinds.get(name)))
        if setup_node and node and node['row_count'] and node['parent']==setup_node['address']:
            roles[role]=kinds[name]
    corpus.diagnostics.append(dict(locator='menu_layout.xpp_tree',lookup=lookup_proof,records=record_proof,
                                   cursor=cursor_proof,kind_list=witness(corpus,base,(len(nodes)+1)*8)))
    return dict(roots_address=base,root_count=len(nodes),roots_layout='keyed',cursor_address=cursor,
        roles=roles,roots_descriptor=dict(kind_offset=0,kind_bytes=1,table_offset=4,table_bytes=4,
            stride=8,terminator_offset=4,terminator_value=0),nodes=nodes,
        descriptor=dict(size=table_bytes,children_offset=children_offset,records_offset=records_offset,child_bytes=8,
                        row_key_offset=0,row_child_offset=4,record_bytes=record_bytes,end_key=0x7ffffffe,
                        fields=dict(menu_id=0,setting_id=2+2*extra_word,
                            rows_per_page=4+4*extra_word,flags_word=8+shift,parent_pointer=0xc+shift,
                                    item_array=children_offset,handlers_pointer=records_offset,table_id=table_bytes-4),
                        field_bytes=dict(menu_id=2,setting_id=2)))


def xpp_roots(corpus):
    """Describe the X-Processor Pro root table without treating keyed rows as pointers."""
    graph=tree(corpus)
    return dict(unit=corpus.unit,roots_address=graph['roots_address'],root_count=graph['root_count'],
        roles=graph['roles'],roots_layout='keyed',descriptor=graph['roots_descriptor'],
        cursor_address=graph['cursor_address'])


def xpp_routes(corpus):
    """Bind the stock REC and SETUP pages through their actual tab rows."""
    graph=tree(corpus)
    kinds=enum_names(corpus,'UI_MENU_KIND_SETUP')
    items=enum_names(corpus,'UI_MENUCOM_ITEM_TAB_IMAGE')
    root_kind=kinds['UI_MENU_KIND_ROOT_REC']
    root=graph['nodes'].get(str(root_kind))
    if root is None:
        raise ValueError('X-Processor Pro REC tab root is absent')
    by_address={node['address']:int(key) for key,node in graph['nodes'].items()}
    item_keys={name:value for name,value in items.items()
        if name.startswith('UI_MENUCOM_ITEM_TAB_') and name.rsplit('_',1)[-1] in
        ('IMAGE','FOCUS','REC','FLASH','MOVIE','SETUP','MYMENU')}
    tabs={}
    for role,kind in graph['roles'].items():
        if role not in ('shooting','setup'):continue
        matches=[(index,row) for index,row in enumerate(root['rows'])
            if by_address.get(row['child'])==kind]
        if len(matches)!=1:
            raise ValueError(f'X-Processor Pro {role} page has {len(matches)} REC tab rows')
        index,row=matches[0]
        expected='UI_MENUCOM_ITEM_TAB_IMAGE' if role=='shooting' else 'UI_MENUCOM_ITEM_TAB_SETUP'
        if items.get(expected)!=row['key']:
            raise ValueError(f'X-Processor Pro {role} page is reached through an unexpected tab key')
        tabs[role]=dict(kind=kind,tab=row['key'],row=index,child=row['child'])
    tab_rows={}
    for index,row in enumerate(root['rows']):
        if row['key'] not in item_keys.values():
            continue
        child_kind=by_address.get(row['child'])
        tab_rows.setdefault(str(row['key']),[]).append(
            dict(root=root_kind,row=index,child=child_kind,address=row['child']))
    routes={
        str(tabs['shooting']['kind']):dict(entry='shooting_menu',tab=tabs['shooting']['tab']),
        str(tabs['setup']['kind']):dict(entry='setup_menu',tab=tabs['setup']['tab']),
    }
    return dict(root_routes=routes,tab_values={'shooting':[row['key'] for row in root['rows']
            if row['key'] in item_keys.values()]},tab_rows=tab_rows)


def xpp_date_editor(corpus):
    """X-Processor Pro calendar editor: year, month, day, hour, minute bytes after a u16 year.

    One function takes (year, month, day) in r0-r2 and stores them with
    register offsets k, k+2, k+3 from one base; another stores (hour, minute)
    at k+4, k+5 from the same base. Returns the year address.
    """
    def stores(code, base_reg='r3', offset_reg='r2'):
        """(mnemonic, value register, offset) for each store through base + MOVW offset."""
        offsets={};result=[]
        for ins in code:
            ops=ins.operands
            if ins.mnemonic=='movw' and ins.reg_name(ops[0].reg)==offset_reg:
                offsets[offset_reg]=ops[1].imm
            elif ins.mnemonic in ('strh','strb') and ins.op_str.endswith(f'[{base_reg}, {offset_reg}]'):
                result.append((ins.mnemonic,ins.reg_name(ops[0].reg),offsets.get(offset_reg)))
        return result
    p=inspect(corpus)
    found={}
    for site in p.patterns(struct.pack('<I',0xe18360b2)):  # strh r6, [r3, r2]
        code=corpus.instructions(site-8,0x20)
        if [s[:2] for s in stores(code)]!=[('strh','r6'),('strb','r5'),('strb','r4')]:continue
        k=stores(code)[0][2]
        if [s[2] for s in stores(code)]!=[k,k+2,k+3]:continue
        bases={v['value'] for v in materialized(corpus.instructions(site-0x10,0x10)) if v['register']=='r3'}
        if len(bases)!=1:continue
        base=bases.pop()
        # The arguments arrive in r0-r2 and are kept in r6, r5, r4.
        head=corpus.instructions(max(0,site-0xb0),0xb0)
        moves=[(i.mnemonic,i.op_str) for i in head]
        if not {('mov','r6, r0'),('mov','r5, r1'),('mov','r4, r2')}<=set(moves):continue
        # The clock pair follows within the next functions.
        tail=corpus.instructions(site+0x14,0x100)
        pair=[s for s in stores(tail) if s[0]=='strb']
        if [(r,o) for _,r,o in pair[:2]]!=[('r5',k+4),('r4',k+5)]:continue
        found[base+k]=dict(triplet=witness(corpus,site-8,0x20),pair=witness(corpus,site+0x14,0x100),base=base,offset=k)
    if len(found)!=1:raise ValueError(f'X-Processor Pro calendar editor: {len(found)} checked writers')
    address,proof=next(iter(found.items()))
    corpus.diagnostics.append(dict(locator='menu_layout.xpp_date_editor',**proof))
    return address


def record_layout(corpus, roots_base, children_offset):
    """Resolve the stock record table offset and record stride.

    Newer menu trees keep a copy helper; the EXR2 bodies omit it and expose
    the same fields through ui_menu_read_child_record_word. Both accessors
    must use this image's root table and the checked child offset.
    """
    try:
        _,copy=accessor(corpus,'menu_tree_copy_record',[
            r'^ldr r3, \[r3, r0, lsl #2\]$'])
        record_bytes=record_size(copy)
        copy_roots=[v['value'] for v in materialized(copy) if v['register']=='r3' and v['condition']=='']
        if copy_roots!=[roots_base]:raise ValueError('Record-copy and child accessors use different root tables')
        return field_offset(copy,'ldr','r3','r3'),record_bytes,dict(accessor='menu_tree_copy_record')
    except ValueError as error:
        copy_error=str(error)
    def probe(view,entry):
        code=inspect(view).code(entry)
        roots=[v['value'] for v in materialized(code) if v['register']=='r3' and v['condition']=='']
        if roots!=[roots_base]:raise ValueError('Record accessor uses another root table')
        require(code,r'^ldr r6, \[r3, r0, lsl #2\]$')
        fields={}
        for ins in code:
            if ins.mnemonic!='ldr' or len(ins.operands)!=2 or ins.operands[1].type!=3:continue
            mem=ins.operands[1].mem
            if ins.reg_name(mem.base)=='r6' and not mem.index:
                fields.setdefault(mem.disp,[]).append(ins)
        if children_offset not in fields:raise ValueError('Record accessor lacks the checked child field')
        records=[offset for offset in fields if offset>children_offset and offset<0x100]
        if len(records)!=1:raise ValueError('Record accessor lacks one record-table field')
        records_offset=records[0]
        load=fields[records_offset][0]
        records_reg=load.reg_name(load.operands[0].reg)
        returns=[ins for ins in code
                 if ins.mnemonic=='ldr' and len(ins.operands)==2
                 and ins.reg_name(ins.operands[0].reg)=='r0'
                 and ins.operands[1].type==3
                 and ins.reg_name(ins.operands[1].mem.base)=='sb'
                 and ins.operands[1].mem.disp<0]
        if len(returns)!=1:raise ValueError('Record accessor lacks one bounded record return')
        record_bytes=-returns[0].operands[1].mem.disp
        if not 4<=record_bytes<=0x100 or record_bytes%4:
            raise ValueError('Record accessor has an unbounded record size')
        text='\n'.join(i.mnemonic+' '+i.op_str for i in code)
        shifts={int(value) for value in re.findall(
            r'^add \w+, '+re.escape(records_reg)+r', \w+, lsl #(\d+)$',text,re.MULTILINE)
            if int(value)>=3}
        if shifts and (len(shifts)!=1 or 1<<next(iter(shifts))!=record_bytes):
            raise ValueError('Record accessor stride and return disagree')
        value=dict(unit=view.unit,entry=entry,records_offset=records_offset,record_bytes=record_bytes)
        return value,dict(proof=witness(view,entry,len(code)*4))
    try:
        value,details=corpus.verified_any_unit('ui_menu_read_child_record_word',probe)
    except ValueError as error:
        raise ValueError(f'Record layout: {copy_error}; {error}') from error
    return value['records_offset'],value['record_bytes'],dict(accessor='ui_menu_read_child_record_word',**value)


def _quick_menu_role(corpus, roots_base, count, view, nodes, roles):
    """Add the quick-menu root role from the checked stock Q-key fallback."""
    if 'quick_menu' in roles or processor(corpus) != 'EXR Processor II':
        return roles
    import json
    from tools import firmware_registry as registry
    try:
        path = corpus.entry['_dir'] / 'facts.json'
        document = json.loads(path.read_text())
        if document.get('firmware_sha256') != corpus.entry['source']['sha256']:
            raise ValueError('quick-menu role facts identify another firmware')
        from . import quick_root
        result = quick_root.locate(corpus, document['facts'])
        root = result['root']
        if any(index == root for role, index in roles.items()):
            raise ValueError(f'quick-menu fallback root {root} is another checked role')
        if not 0 <= root < count:
            raise ValueError(f'quick-menu fallback root {root} is outside the root table')
        node = nodes.get(str(root))
        if node is None or node.get('node_index') != root:
            raise ValueError('quick-menu fallback root is not a checked menu_tree node')
        pointer, = view.words(roots_base + 4 * root, 1)
        if pointer != node.get('address'):
            raise ValueError('quick-menu fallback root differs from the checked root-table pointer')
    except (ValueError, KeyError, OSError, registry.RegistryError) as error:
        corpus.diagnostics.append(dict(locator='menu_layout.quick_menu_role', rejected=str(error)))
        return roles
    corpus.diagnostics.append(dict(locator='menu_layout.quick_menu_role', root=root, proof=result['proof']))
    return dict(roles, quick_menu=root)


def tree(corpus):
    if processor(corpus)=='X-Processor Pro':
        return corpus.cached('menu tree contract',lambda:xpp_tree(corpus))
    if processor(corpus)=='X-Processor 4':
        return corpus.cached('menu tree contract',lambda:xp4_tree(corpus))
    def locate():
        root_table=roots(corpus)
        roots_base,count=root_table['roots_address'],root_table['root_count']
        view=corpus.in_unit(root_table['unit'])
        _,describe=accessor(corpus,'menu_tree_describe_child',[])
        children_offset=field_offset(describe,'ldr','r3','r6')
        records_offset,record_bytes,record_proof=record_layout(corpus,roots_base,children_offset)
        corpus.diagnostics.append(dict(locator='menu_layout.record_layout',**record_proof))
        _,counter=accessor(corpus,'menu_tree_count_children',[
            r'^cmn r4, #0x80000002$',
            r'^ldr r4, \[r4, #4\]$',r'^cmp r4, #0$',r'^add r3, r3, #8$'])
        if field_offset(counter,'ldr','r5','r1')!=children_offset:raise ValueError('Child accessors disagree')
        _,setter=accessor(corpus,'menu_cursor_set_node',[
            r'^str r0, \[r3\]$',r'^strh r2, \[r3, #4\]$'])
        node_size=(field_offset(setter,'ldrh','r2','r0')+2+3)&~3
        if not 32<=node_size<=256 or records_offset+4>node_size:raise ValueError('Invalid checked node extent')
        cursor=[v['value'] for v in materialized(setter) if v['register']=='r3']
        if len(cursor)!=1:raise ValueError('Cursor setter lacks one base')
        accessor(corpus,'menu_tree_summarize_node',[
            r'^ldr r3, \[r4, #0xc\]$',r'^ldr r3, \[r4, #0x10\]$',
            r'^ldr r3, \[r4\]$',r'^ldr r3, \[r4, #4\]$'])
        _,save=accessor(corpus,'menu_cursor_save_selection',[])
        parents={ins.operands[1].mem.disp for ins,compare,branch in zip(save,save[1:],save[2:])
            if ins.mnemonic=='ldr' and ins.op_str.startswith('r2, [r3, #')
            and (compare.mnemonic,compare.op_str)==('cmp','r2, #0') and branch.mnemonic=='bne'}
        if len(parents)!=1:raise ValueError('Selection save lacks a unique parent field')
        parent_offset=parents.pop()
        root_pointers=list(view.words(roots_base,count))
        nodes={}
        for index,pointer in enumerate(root_pointers):
            if not pointer:continue
            words=view.words(pointer,node_size//4)
            validate_node_header(words,count)
            rows=[]
            children,records=words[children_offset//4],words[records_offset//4]
            if children:
                for row in range(1025):
                    key,child=view.words(children+row*8,2)
                    if (key,child)==(0x7ffffffe,0):break
                    if row==1024:raise ValueError('Menu children lack bounded terminator')
                    rows.append(dict(key=key,child=child))
            record_data=view.read(records,len(rows)*record_bytes) if records and rows else b''
            nodes[str(index)]=dict(address=pointer,node_index=words[0],kind=words[1],setting=words[2],
                rows_per_page=words[3],parent=words[parent_offset//4],children=children,records=records,
                row_count=len(rows),rows=rows,node_sha256=digest(view.read(pointer,node_size)),
                children_sha256=digest(view.read(children,(len(rows)+1)*8)) if children else None,
                records_sha256=digest(record_data))
        roles = _quick_menu_role(corpus, roots_base, count, view, nodes, root_table['roles'])
        corpus.diagnostics.append(dict(locator='menu_layout.tree',root_table=witness(view,roots_base,count*4)))
        return dict(roots_address=roots_base,root_count=count,cursor_address=cursor[0],roles=roles,nodes=nodes,
            descriptor=dict(size=node_size,children_offset=children_offset,records_offset=records_offset,child_bytes=8,
                            record_bytes=record_bytes,end_key=0x7ffffffe,
                            fields=dict(menu_id=0,type_code=4,setting_id=8,rows_per_page=12,
                                flags_word=16,parent_pointer=parent_offset,item_array=children_offset,handlers_pointer=records_offset)))
    return corpus.cached('menu tree contract',locate)


def ui_symbol_hits(corpus):
    """How many UI_ symbol names the image carries, summed over every unit.

    The pre X-Trans III updates keep the whole UI_ family (4386 strings on X70
    1.10) while the older EXR II updates keep none of it, so an enum-name
    contract cannot resolve there however the anchors are spelled. Recording
    the count makes that a measurement of the image rather than of the anchors
    somebody happened to try, and returns None when the corpus cannot scan.
    """
    from tools import firmware_registry as registry
    try:
        units=list(registry.unit_names(corpus.entry))
        return sum(sum(data.count(b'UI_') for _,data in corpus.in_unit(unit).regions)
                   for unit in units)
    except (AttributeError,KeyError,OSError):
        return None


def tab_groups_from_page(graph):
    """Tab ids from root zero's child rows when the image carries no tab enum.

    Root zero is the top tab page. Its rows are the tabs themselves, kept in
    page order and grouped by the root each one opens; `tab_roles` proves those
    three groups are the shooting, playback and setup roots. Each group's keys
    are therefore that role's tab ids without needing a debug enum name. The
    rows stay the evidence and the group shape is checked, not assumed.
    """
    page=graph['nodes'].get('0')
    if not page or page['node_index']!=0:raise ValueError('Tab page root zero is missing')
    roles={role:graph['roles'][role] for role in ('shooting','playback','setup')
           if role in graph['roles']}
    if len(roles)!=3:raise ValueError('Tab roles are not all resolved')
    by_address={graph['nodes'][str(index)]['address']:role for role,index in roles.items()
                if str(index) in graph['nodes']}
    if len(by_address)!=3:raise ValueError('Tab role root is not a checked node')
    runs=[]
    for row in page['rows']:
        role=by_address.get(row['child'])
        if role is None:raise ValueError('Tab page row does not open a tab role root')
        if not runs or runs[-1][0]!=role:runs.append((role,[]))
        runs[-1][1].append(row['key'])
    if [role for role,_ in runs]!=['shooting','playback','setup']:
        raise ValueError('Tab page groups are not one shooting, playback and setup run')
    return {role:keys for role,keys in runs}


MENU_ENUM_ANCHORS = ('UI_MENUCOM_ITEM_REC_TAB1', 'UI_MENU_KIND_SETUP', 'UI_SETP_NONE')


def enum_anchor_hits(corpus, anchors=MENU_ENUM_ANCHORS):
    """Every mapped occurrence of each enum anchor, scanned in every unit.

    The route and setting-name contracts can only work through a named enum, so
    which bodies carry those strings is a fact about the image, not a tuning
    choice. Recording the scan keeps that refusal reproducible.
    """
    from tools import firmware_registry as registry
    units=list(registry.unit_names(corpus.entry))
    return {anchor:[dict(unit=unit,address=address)
                    for unit in units for address in corpus.in_unit(unit).strings(anchor)]
            for anchor in anchors}


def root_titles(corpus, roles):
    """The title resource stock draws in each root menu's header.

    The selection-tree renderer branches on the displayed root's code
    (`cmp rN, #root` then `beq` to its case, or `bne` past an unconditional
    `b` to it). The case draws its title with `mov r0, #9; mov r1, #1;
    mov r2, #resource; bl` before the case's next unconditional branch.
    """
    wanted=set(roles.values())
    def probe(view, entry):
        code=inspect(view).code(entry)
        index={ins.address:i for i,ins in enumerate(code)}
        cases={}
        for compare,branch,following in zip(code,code[1:],code[2:]):
            match=re.fullmatch(r'(r\d+), #(0x[0-9a-f]+|\d+)',compare.op_str)
            if compare.mnemonic!='cmp' or not match or int(match[2],0) not in wanted:continue
            if branch.mnemonic=='beq':target=branch.operands[0].imm
            elif branch.mnemonic=='bne' and following.mnemonic=='b':target=following.operands[0].imm
            else:continue
            cases.setdefault(int(match[2],0),set()).add(target)
        titles={}
        for root,targets in cases.items():
            found=set()
            for target in targets:
                for a,b,c,d in zip(*(code[index[target]+k:] for k in range(4))):
                    if a.mnemonic in ('b','bx','pop','ldm'):break
                    if ((a.mnemonic,a.op_str,b.mnemonic,b.op_str)==('mov','r0, #9','mov','r1, #1')
                            and c.mnemonic in ('mov','movw') and c.op_str.startswith('r2, #')
                            and d.mnemonic=='bl'):
                        found.add(c.operands[1].imm);break
            if len(found)==1:titles[str(root)]=found.pop()
        if not titles:raise ValueError('Renderer draws no root title')
        return titles,dict(proof=witness(view,entry,len(code)*4))
    value,_=corpus.verified_any_unit('overlay_draw_selection_tree',probe)
    return value


def routes(corpus):
    if processor(corpus)=='X-Processor Pro':
        return corpus.cached('menu routes contract',lambda:xpp_routes(corpus))
    graph=tree(corpus)
    groups={}
    anchors=enum_anchor_hits(corpus)
    if anchors['UI_MENUCOM_ITEM_REC_TAB1']:
        items=enum_names(corpus,'UI_MENUCOM_ITEM_REC_TAB1')
        for role,prefix in [('shooting','REC'),('playback','PLAY'),('setup','SETUP')]:
            values=[(int(name.rsplit('TAB',1)[1]),value) for name,value in items.items()
                    if re.fullmatch('UI_MENUCOM_ITEM_'+prefix+r'_TAB[0-9]+',name)]
            if values:groups[role]=[v for _,v in sorted(values)]
    else:
        # The EXR II updates before the X-Trans III app carry no UI_MENUCOM
        # tab strings at all, so the tab ids
        # come from the proven tab page instead of an unnameable enum.
        groups=tab_groups_from_page(graph)
        corpus.diagnostics.append(dict(locator='menu_layout.routes.tab_page',
            absent={anchor:len(hits) for anchor,hits in anchors.items()},
            ui_symbols=ui_symbol_hits(corpus),
            tab_groups={role:len(keys) for role,keys in groups.items()}))
    # A tab name alone is insufficient: the target must contain that key in
    # an actual terminated child table. Keep the binding and row as evidence.
    tabs={}
    for role,values in groups.items():
        for tab in values:
            matches=[dict(root=int(root),row=i,child=row['child'])
                for root,node in graph['nodes'].items() for i,row in enumerate(node['rows']) if row['key']==tab]
            tabs[str(tab)]=matches
    result={}
    for role in ('shooting','setup'):
        if role in graph['roles'] and role in groups:
            root=graph['roles'][role]
            result[str(root)]=dict(entry=role+'_menu',tab=groups[role][0])
    try:
        titles=root_titles(corpus,graph['roles'])
    except ValueError as error:
        titles={}
        corpus.diagnostics.append(dict(locator='menu_layout.root_titles',rejected=str(error)))
    return dict(root_routes=result,root_titles=titles,tab_values=groups,tab_rows=tabs)


def collect(corpus):
    if processor(corpus)=='X-Processor Pro':
        return collect_xpp(corpus)
    from .supplementary_resources import collect as supplementary
    values={};failures=[]
    for name,operation in [('menu_roots',roots),('menu_tree',tree),('menu_routes',routes),('menu_resources',resources)]:
        try:
            value=operation(corpus)
            if name=='menu_tree':
                value=dict(value,nodes={key:{k:v for k,v in node.items() if k!='rows'}
                                        for key,node in value['nodes'].items()})
            elif name=='menu_resources':
                value={k:v for k,v in value.items() if k!='records'}
        except (ValueError,KeyError,OSError) as error:
            value=None;failures.append(dict(locator=name,reason=str(error)))
        values[name]=fact(value,'menu_layout.'+operation.__name__)
    additional,unresolved=supplementary(corpus)
    values.update(additional);failures.extend(unresolved)
    from .menu_data import collect as menu_data_facts
    additional={name:item for name,item in menu_data_facts(corpus).items()
                if name!='menu_data_graph'}
    values.update(additional)
    failures.extend(dict(locator=name,reason="No verified menu data contract")
                    for name,item in additional.items() if item["value"] is None)
    return values,failures


def collect_xpp(corpus):
    """Publish the X-Processor Pro menu contracts supported by its keyed tables."""
    values={};failures=[]
    # menu_resources is the ov48b bitmap catalog, located and published as on every other
    # body; the keyed table layout is menu_tree's descriptor.
    operations=(('menu_roots',roots),('menu_tree',tree),('menu_routes',routes),
                ('menu_resources',resources))
    for name,operation in operations:
        try:
            value=operation(corpus)
            if name=='menu_tree':
                value=dict(value,nodes={key:{k:v for k,v in node.items() if k!='rows'}
                                        for key,node in value['nodes'].items()})
            elif name=='menu_resources':
                value={k:v for k,v in value.items() if k!='records'}
            values[name]=fact(value,'menu_layout.'+operation.__name__)
        except (ValueError,KeyError,OSError) as error:
            values[name]=fact(None,'menu_layout.'+operation.__name__)
            failures.append(dict(locator=name,reason=str(error)))
    from .supplementary_resources import collect as supplementary
    additional,unresolved=supplementary(corpus)
    values.update(additional);failures.extend(unresolved)
    from .menu_data import collect as menu_data_facts
    additional=menu_data_facts(corpus,include_graph=False)
    for name,item in additional.items():
        values[name]=item
        if item['value'] is None:
            failures.append(dict(locator=name,reason='No verified menu data contract'))
    return values,failures


def raw_resource_getter_layout(code_regions):
    """The reviewed A32 getter family (MUL/MLA or shift/add), without corpus nomination.

    Every instruction is checked; only the actual MOVW/MOVT constants vary.
    Four unique fields must agree on the same split table and unsigned domain.
    """
    def immediate(word):return (word & 0xfff) | ((word >> 4) & 0xf000)
    def rotated8(word):
        imm12=word & 0xfff;rot=((imm12>>8)&0xf)<<1;imm8=imm12&0xff
        return ((imm8>>rot)|(imm8<<(32-rot)))&0xffffffff if rot else imm8
    # A movw immediate, or a mov whose value fits a rotated 8-bit immediate.
    def low16(word):return immediate(word) if (word>>20)&0xff==0x30 else rotated8(word)&0xffff
    # A getter's 23 words with the immediates of its table addresses and bounds cleared: the multiply form and the two
    # shift/add forms (X-T2, X-T20) of each field.
    constants={3,7,8,10,11,12,13,15,16};mask=0x000f0fff
    forms={
        'width':{'b8973555e0cd9d59611dda1c365417ae771cc0cfddc29a4aafc62e7316286703',
            '9cb5e287a525561fbc20dcc4bde78c09024ccfd01a1c5fc3c23da43652ae91e9',
            '61bf62e03fa2643dec91e0c8b6f6246fc97023763b705f1d493668b77e41ff87'},
        'height':{'215352b88d43899d8ddc8b9150ba15813547863ce3e44dd0c5fd51f7eaeab375',
            '37059c5c8eb3d44cc726aae37d91fb758ff80d295b0087a59e29721fb1a7e1bc',
            'bd6221410e9f6661a719222e2d328b114a724107d435691772a4a6474970c64c'},
        'kind':{'b34dd79dcff18c49b41c8c2e3e19169ec3b4467b411c9a974124c70b84e3ffcb',
            'd8b47799d7fb9afc85a9ea69aff1a2122edc8b13e97cbe8b47d057f4ad7f4544',
            '8bbb165ef5ce8246f5e93b8d04b02588ef21bcee189c9132629aaba37d3e4a58'},
        'data':{'6a4acbdf18a03d897f8c88984f15274b660a32e2dfd7f3f1d2af442088cd5df7',
            'c9e365f8cbba26883858058c1b54596c6acca67206097e85128ddec7d4223b37',
            'c590b146a35e7d983ab542638c3b831d531fd62d57c04e0fd7238344d8283ee7'},
    }
    found={name:[] for name in forms}
    prefix=struct.pack('<3I',0xe52db004,0xe28db000,0xe2803401)
    for region in code_regions:
        body=region['data'];source=region['source'];offset=0
        if (not isinstance(body,bytes) or type(region['address']) is not int
                or not 0<=region['address']<region['address']+len(body)<=1<<32
                or source['size']!=len(body) or source['sha256']!=digest(body)):
            raise ValueError('Raw getter source/hash/initialized extent mismatch')
        while (offset:=body.find(prefix,offset))>=0:
            address=region['address']+offset
            if address%4 or offset+92>len(body):offset+=1;continue
            raw=body[offset:offset+92];words=list(struct.unpack('<23I',raw))
            form=code_shape.digest([word & ~mask if i in constants else word for i,word in enumerate(words)])
            for name,digests in forms.items():
                if form not in digests:continue
                bound=immediate(words[3]);final_key=low16(words[7]) | immediate(words[8])<<16
                first=final_key+1-0xff000000
                adjustment=immediate(words[12]) | immediate(words[13])<<16
                table=immediate(words[15]) | immediate(words[16])<<16
                final=immediate(words[10]) | immediate(words[11])<<16
                if not (0<first<=bound<=0xffff and adjustment==0x1000000-first
                        and table>0 and final>0 and not(table%4 or final%4)):
                    raise ValueError('Raw getter split table/domain constants disagree')
                layout=dict(table=table,final_table=final,last_index=bound,final_first_index=first)
                found[name].append((layout,dict(address=address,size=92,sha256=digest(raw),
                    source=region['source'])))
            offset+=4
    if any(len(rows)!=1 for rows in found.values()):
        raise ValueError('Expected exactly one complete raw getter per field')
    layouts=[rows[0][0] for rows in found.values()]
    if any(layout!=layouts[0] for layout in layouts[1:]):
        raise ValueError('Four raw getter views disagree')
    return dict(layouts[0],kind_bytes=1,getter_proofs={name:rows[0][1] for name,rows in found.items()})


def resource_getter_layout(corpus):
    """Four bounded getter views agree on target tables and index domains."""
    def locate():
        views=[]
        kind_bytes=None
        # The kind field is a word on the X70 and a byte on the X-T20 (ldrb).
        for name,load in [('width',re.escape('ldrh r0, [r2, r3]')),('height',re.escape('ldrh r0, [r2, #2]')),
                          ('kind',r'ldrb? r0, \[r2, #4\]'),('data',re.escape('ldr r0, [r2, #8]'))]:
            view,code=accessor(corpus,'ov48b_bitmap_'+name,[
                r'^add r3, r0, #0x1000000$',r'^cmp r3, (r2|#0x[0-9a-f]+)\nmovh[is] r0, #0\nbh[is] ',
                r'^add r3, r3, r3, lsl #1$',
                r'^lsl r3, r3, #2$' if name=='width' else r'^add r2, r2, r3, lsl #2$',
                '^'+load+'$'])
            if name=='kind':
                loads={i.mnemonic for i in code if i.op_str=='r0, [r2, #4]' and i.mnemonic in ('ldr','ldrb')}
                if len(loads)!=1:raise ValueError('Bitmap kind load width is ambiguous')
                kind_bytes=4 if loads=={'ldr'} else 1
            pairs=list(materialized(code))
            table=[p['value'] for p in pairs if p['register']=='r2' and p['condition']=='ls']
            last=[p['value'] for p in pairs if p['register']=='r2' and p['condition']=='hi']
            bounds=[i.operands[1].imm for i,next_ins in zip(code,code[1:])
                    if i.mnemonic=='movw' and i.op_str.startswith('r2, ')
                    and (next_ins.mnemonic,next_ins.op_str)==('cmp','r3, r2')]
            bounds += [i.operands[1].imm for i in code if i.mnemonic=='cmp'
                       and i.op_str.startswith('r3, #')]
            guard=[(ins.mnemonic,branch.mnemonic) for ins,branch in zip(code,code[1:])
                   if ins.mnemonic in ('movhi','movhs') and ins.op_str=='r0, #0']
            if guard not in ([('movhi','bhi')],[('movhs','bhs')]):
                raise ValueError('Bitmap bound return/branch conditions disagree')
            if guard==[('movhs','bhs')]:bounds=[v-1 for v in bounds]
            if len(table)!=1 or len(last)!=1 or len(bounds)!=1:raise ValueError('Bitmap getter bases/bound are ambiguous')
            final_indexes=[p['value'] for p in pairs if p['register']=='r3' and p['condition']=='hi']
            final_bounds=[p['value'] for p in pairs if p['register']=='r2' and p['condition']=='']
            if len(final_bounds)!=1:raise ValueError('Final bitmap namespace bound is ambiguous')
            first=final_bounds[0]+1-0xff000000
            if not 0<first<=bounds[0] or final_indexes!=[0x1000000-first]:
                raise ValueError('Final bitmap record index/bound arithmetic differs')
            views.append((table[0],last[0],bounds[0],first))
        if len(set(views))!=1:raise ValueError('Bitmap getter views disagree')
        table,last,bound,first=views[0]
        if not 0<bound<=0x10000:raise ValueError('Unbounded bitmap resource table')
        return dict(table=table,final_table=last,last_index=bound,final_first_index=first,kind_bytes=kind_bytes)
    try:return corpus.cached('menu bitmap getter layout',locate)
    except ValueError as error:
        from tools.bringup.resource_catalog import rooted_sources
        def raw_layout():
            # Without a registry entry there is no rooted loader table to read,
            # so the checked getter contract error stands instead of an
            # attribute error from the fallback.
            try:sources=rooted_sources(corpus.entry)
            except (AttributeError,KeyError):raise error
            return raw_resource_getter_layout(sources['code_regions'])
        return corpus.cached('menu raw bitmap getter layout',raw_layout)


def resource_sections(corpus):
    """Raw initialized sections declared by the rooted stock loader table."""
    # Only the raw getter fallback (it carries getter proofs) reads the rooted loader sections.
    if 'getter_proofs' in resource_getter_layout(corpus):
        from tools.bringup.resource_catalog import rooted_sources
        return [{k:v for k,v in section.items() if k!='data'}
                for section in rooted_sources(corpus.entry)['sections']]
    def locate():
        from tools import firmware_registry as registry
        from tools.firmware_bytes import read_inverted
        from tools.sd_boot import locate as sd_locate
        entry=corpus.entry
        raw=read_inverted(registry.source_path(entry),sha256=entry['source']['sha256'],size=entry['source']['size'])
        plan=sd_locate.locate_arm32(entry,raw)['facts']['ram_plans']['value']['full']
        return [dict(address=region['address'],size=region['source']['decoded_size'],source=region['source'])
                for region in plan['regions'] if region['source']['compression']=='raw']
    return corpus.cached('menu raw resource sections',locate)


def resources(corpus):
    """Locate four getter views, including the separately addressed final range."""
    def locate():
        getters=resource_getter_layout(corpus)
        if 'getter_proofs' in getters:
            from tools.bringup.resource_catalog import extract
            return extract(corpus.entry)
        table,last,bound,first=(getters[k] for k in ('table','final_table','last_index','final_first_index'))
        kind_bytes=getters['kind_bytes']
        from tools import firmware_registry as registry
        from tools.firmware_bytes import read_inverted
        from tools.sd_boot.image import source_bytes
        entry=corpus.entry
        raw=read_inverted(registry.source_path(entry),sha256=entry['source']['sha256'],size=entry['source']['size'])
        # Reuse the rooted loader section-table locator. Read only raw spans
        # needed by resource pointers; executable corpus maps omit this bank.
        sections=resource_sections(corpus)
        regions=[(region['address'],source_bytes(raw,region['source'])) for region in sections]
        def read(address,size):
            hits=[data[address-base:address-base+size] for base,data in regions
                  if base<=address and address+size<=base+len(data)]
            if len(hits)!=1:raise ValueError(f'Resource range has {len(hits)} raw section mappings: {address:#x}+{size:#x}')
            return hits[0]
        records=[]
        for index in range(bound+1):
            address=table+index*12 if index<first else last+(index-first)*12
            width,height,kind,pointer=struct.unpack('<HHII',read(address,12))
            if kind_bytes==1:kind&=0xff
            records.append(dict(id=0xff000000+index,address=address,width=width,height=height,
                kind=kind,pointer=pointer,descriptor_sha256=digest(read(address,12))))
        barriers=sorted({table,last,last+(bound-first+1)*12,table+first*12,
                         *[r['pointer'] for r in records if r['pointer']]})
        for row in records:
            pointer=row['pointer']
            ends=[p for p in barriers if p>pointer]
            if not pointer or not ends:continue
            size=ends[0]-pointer
            if not 0<size<=0x100000:continue
            try:data=read(pointer,size)
            except ValueError:continue
            row.update(payload_size=size,payload_sha256=digest(data))
        corpus.diagnostics.append(dict(locator='menu_layout.resources',table=table,last=last,last_index=bound,
            section_sources=[dict(address=r['address'],source=r['source']) for r in sections]))
        return dict(table=table,final_table=last,final_first_index=first,
            last_record=last+(bound-first)*12,last_index=bound,stride=12,
            layout=dict(width_offset=0,height_offset=2,kind_offset=4,data_offset=8,
                        width_bytes=2,height_bytes=2,kind_bytes=kind_bytes,data_bytes=4),records=records)
    return corpus.cached('menu bitmap table',locate)


_REFERENCE_RESOURCES={}


def reference_resources(corpus):
    from .corpus import Corpus
    key=id(corpus.families)
    if key not in _REFERENCE_RESOURCES:
        _REFERENCE_RESOURCES[key]=resources(Corpus('x70-110',families=corpus.families))
    return _REFERENCE_RESOURCES[key]


def role_resource(corpus, name, table, source_row):
    """The resource stock's own drawing calls name (menu_artwork), or None without a witness."""
    from . import menu_artwork
    from .corpus import Corpus
    reference=corpus.cached('artwork reference',lambda:Corpus(menu_artwork.REFERENCE,families=corpus.families))
    try:proof=menu_artwork.locate(corpus,reference,source_row['id'])
    except (ValueError,KeyError,StopIteration) as error:
        corpus.diagnostics.append(dict(locator='menu_artwork',field=name,rejected=str(error)))
        return None
    rows=[r for r in table['records'] if r.get('id')==proof['id']]
    if len(rows)!=1:raise ValueError('Call-witness resource ID is not one target resource')
    row=rows[0]
    if any(row.get(k)!=source_row.get(k) for k in ('width','height','kind')):
        raise ValueError('Call-witness resource shape differs from the reference')
    corpus.diagnostics.append(dict(locator='menu_artwork',field=name,proof=proof))
    return row


def reference_layout():
    import json
    from tools import firmware_registry as registry
    return json.loads((registry.ROOT/'decomp/firmwares/x70-110/mod-layout.json').read_text())


def callback_icons(corpus):
    from .menu_callback_icons import locate
    return locate(corpus)


def locate(corpus, names):
    """Verified mod-layout fields; missing names retain the caller's rejection."""
    from .layout_code import structures
    from . import menu_theme
    reference=reference_layout()
    output=structures(corpus,set(names)-menu_theme.FIELDS,reference)
    output.update(menu_theme.locate(corpus,names))
    from . import stock_screen
    output.update(stock_screen.layouts(corpus,names))
    for name in sorted(names):
        try:
            if name=='MENU_CALLBACK_ICONS':
                constants=callback_icons(corpus)
            elif name=='MENU_SELECTION_REQUEST':
                from . import menu_selection_request
                proof=menu_selection_request.locate(corpus)
                fields=proof['fields']
                constants=dict(SIZE=proof['size'],EVENT_OFFSET=fields['event'],
                    SETTING_OFFSET=fields['setting'],VALUE_OFFSET=fields['value'],
                    COLUMN_OFFSET=fields['column'],ROW_OFFSET=fields['row'],
                    BRACKETS_OFFSET=fields['brackets'],RESOURCE_OFFSET=fields['resource'])
                corpus.diagnostics.append(dict(locator='menu_selection_request',proof=proof))
            elif name in ('MENU_SETUP_NODE','MENU_SETUP_CHILDREN','MENU_SETUP_RECORDS'):
                graph=tree(corpus)
                if 'setup' not in graph['roles']:raise ValueError('SETUP root role is unresolved')
                root=graph['roles']['setup'];node=graph['nodes'][str(root)]
                base=node[{'MENU_SETUP_NODE':'address','MENU_SETUP_CHILDREN':'children','MENU_SETUP_RECORDS':'records'}[name]]
                # SOURCE_BASE labels a reference address, not a target value.
                from tools import firmware_registry as registry
                source=registry.number(next(f['constants']['SOURCE_BASE'] for f in reference['fields'] if f['name']==name))
                shape=graph['descriptor']
                constants=dict(SOURCE_BASE=source,BASE=base,STOCK_ROWS=node['row_count'],ROOT_INDEX=root,
                    NODE_BYTES=shape['size'],CHILDREN_OFFSET=shape['children_offset'],
                    RECORDS_OFFSET=shape['records_offset'],CHILD_BYTES=shape['child_bytes'],
                    RECORD_BYTES=shape['record_bytes'],END_KEY=shape['end_key'])
            elif re.fullmatch(r'MENU_RESOURCE_[0-9A-Fa-f]{6}',name):
                index=int(name.rsplit('_',1)[1],16)
                table=resources(corpus)
                reference_table=reference_resources(corpus)
                if index>reference_table['last_index']:raise ValueError('Resource outside the reference getter bound')
                source_row=reference_table['records'][index]
                if corpus.entry['id']=='x70-110':row=table['records'][index]
                else:
                    matches=[r for r in table['records'] if r.get('payload_sha256')
                        and all(r.get(k)==source_row.get(k) for k in
                            ('width','height','kind','payload_size','payload_sha256'))]
                    role=role_resource(corpus,name,table,source_row)
                    if role is not None:
                        # Stock's own call names the resource; identical payloads,
                        # where they exist, must include it.
                        if matches and role not in matches:raise ValueError('Resource call-site and payload witnesses disagree')
                        matches=[role]
                    if len(matches)!=1:raise ValueError(f'Resource has {len(matches)} identical target payload witnesses')
                    row=matches[0]
                if not row.get('payload_sha256'):raise ValueError('Resource payload has no bounded mapped span')
                constants=dict(ID=row['id'],PIXEL_WIDTH=row['width'],PIXEL_HEIGHT=row['height'],KIND=row['kind'])
                # Other constants (role-specific inset/placement) require their
                # own stock call-site witnesses, not just a matching resource ID.
                from tools import firmware_registry as registry
                keys=set(next(f['constants'] for f in reference['fields'] if f['name']==name))
                if keys!=set(constants):raise ValueError('Resource also requires unresolved placement constants')
                corpus.diagnostics.append(dict(locator='menu_layout.resource_identity',field=name,
                    reference=reference_resources(corpus)['records'][index],target=row))
            else:continue
        except (ValueError,KeyError,OSError,StopIteration) as error:
            corpus.diagnostics.append(dict(locator='menu_layout.locate',field=name,rejected=str(error)))
            continue
        output[name]=constants
        corpus.diagnostics.append(dict(locator='menu_layout.locate',field=name,constants=constants))
    return output


def report(corpus, names):
    values,failures=collect(corpus)
    constants=locate(corpus,names)
    reasons={item['field']:item['rejected'] for item in corpus.diagnostics
             if 'field' in item and 'rejected' in item}
    return dict(format_version=1,firmware_id=corpus.entry['id'],
        firmware_sha256=corpus.entry['source']['sha256'],analysis_only=True,counts_as_boot=False,
        facts=values,locator_failures=failures,
        fields={name:dict(constants=constants.get(name,{}),
            status='reviewed' if name in constants else 'incomplete',
            reason=None if name in constants else reasons.get(name,'No verified layout witness')) for name in sorted(names)},
        diagnostics=corpus.diagnostics)


def publish(corpus, values):
    """Merge only these locator facts into the current shared document."""
    import json
    path=corpus.entry['_dir']/'facts.json'
    document=json.loads(path.read_text())
    if (document['firmware_id']!=corpus.entry['id']
            or document['firmware_sha256']!=corpus.entry['source']['sha256']):
        raise ValueError('Facts identify another firmware')
    for name,value in values.items():
        previous=document['facts'].get(name,{})
        if previous.get('value')==value['value']:
            value=dict(value,emulator_confirmed=previous.get('emulator_confirmed',False))
        document['facts'][name]=value
    # A failure recorded by an older run is not evidence once this run publishes
    # the fact: keep only the failures for facts that are still unresolved.
    failures=document.get('locator_failures')
    if isinstance(failures,list):
        document['locator_failures']=[failure for failure in failures
            if failure.get('locator') not in values
            or document['facts'].get(failure.get('locator'),{}).get('value') is None]
    path.write_text(json.dumps(document,indent=2)+'\n')


def main(argv=None, *, families=None):
    import argparse
    import json
    from pathlib import Path
    from tools import corpus as family_tools
    from tools.bringup.firmware_batches import latest_exr2
    from .corpus import Corpus
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('firmware',nargs='?')
    parser.add_argument('--all-exr2',action='store_true')
    parser.add_argument('--index',type=Path,default=family_tools.INDEX)
    parser.add_argument('--out',type=Path,default=Path('tools/bringup/build/menu-layouts'))
    parser.add_argument('--write-facts',action='store_true')
    args=parser.parse_args(argv)
    if bool(args.firmware)==args.all_exr2:parser.error('Select a firmware or --all-exr2')
    index=families if families is not None else family_tools.open_index(args.index)
    names={f['name'] for f in reference_layout()['fields'] if f['name'].startswith('MENU_')}
    failed=False
    for fid in latest_exr2() if args.all_exr2 else [args.firmware]:
        corpus=Corpus(fid,families=index,index_path=args.index)
        result=report(corpus,names)
        directory=args.out/fid;directory.mkdir(parents=True,exist_ok=True)
        (directory/'result.json').write_text(json.dumps(result,indent=2)+'\n')
        if args.write_facts:publish(corpus,result['facts'])
        good=sum(f['status']=='reviewed' for f in result['fields'].values())
        print(json.dumps(dict(firmware=fid,verified_layouts=good,unresolved_layouts=len(names)-good,
            locator_failures=result['locator_failures'],report=str(directory/'result.json'))),flush=True)
        failed |= bool(result['locator_failures']) or good!=len(names)
    return 1 if failed else 0


if __name__=='__main__':raise SystemExit(main())
