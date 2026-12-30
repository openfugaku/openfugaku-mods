"""AArch64 stock menu tree: node layout, row and record strides, and the roots.

X-Processor 5 keeps the EXR II menu node shape compiled for LP64: five words
(index, kind, setting, rows per page, flags), four bytes of padding, then the
parent, child-table and record-table pointers and a halfword ordinal. Child rows
are `{int key; node *child}` (16 bytes) and end with key 0x7ffffffe and a null
child. There is no root table: the menu code loads each root with ADRP+ADD.

Everything is derived from code and checked against the image:
- the child-table offset and row size come from the cursor navigator, which
  scales the row index by 16 and loads the key from the node's child table;
- the record stride comes from the code that loads the record-table pointer
  (child-table offset + 8) and multiplies a row index by a constant;
- each root is an ADRP+ADD constant whose node has a null parent and whose
  walk stays inside mapped, well-formed nodes; most child rows point back to
  their node through the parent field (shared nodes keep one parent).

Nothing is executed. The returned tree is the static image; the camera's live
RAM must match it before a mod attaches.
"""
import hashlib
import struct
from collections import Counter, deque

import numpy as np
from capstone import CS_ARCH_ARM64, CS_MODE_ARM, Cs
from capstone.arm64 import ARM64_OP_MEM

END_KEY = 0x7ffffffe
CHILD_BYTES = 16
POINTER_BYTES = 8
NODE_WORDS = 5
MAX_ROWS = 1024
MAX_NODES = 8192
RECORD_WINDOW = 0x20000
NAVIGATOR_WINDOW = 0x200
MIN_ROOT_NODES = 3
MIN_PARENT_AGREEMENT = 0.8


def _digest(data):
    return hashlib.sha256(data).hexdigest()


def child_layout(corpus, navigator):
    """Child-table offset from the navigator's `ldr xT, [xNode, #off]; ubfiz xI, xI, #4, #0x20; ... ldr wK, [xT, xI]`.

    The navigator's stepping tail follows its early returns, so the window is
    fixed rather than the indexed function extent.
    """
    code = corpus.instructions(navigator, NAVIGATOR_WINDOW)
    offsets = set()
    for position, scale in enumerate(code):
        if scale.mnemonic != 'ubfiz' or not scale.op_str.endswith(', #4, #0x20'):
            continue
        index = scale.reg_name(scale.operands[0].reg)
        for key in code[position + 1:position + 4]:
            ops = key.operands
            if key.mnemonic != 'ldr' or len(ops) != 2 or ops[1].type != ARM64_OP_MEM or not ops[1].mem.index:
                continue
            if key.reg_name(ops[1].mem.index) != index:
                continue
            table = key.reg_name(ops[1].mem.base)
            for load in reversed(code[max(position - 4, 0):position]):
                lops = load.operands
                if (load.mnemonic == 'ldr' and len(lops) == 2 and lops[1].type == ARM64_OP_MEM
                        and not lops[1].mem.index and load.reg_name(lops[0].reg) == table):
                    offsets.add(lops[1].mem.disp)
                    break
    if len(offsets) != 1:
        raise ValueError(f'Menu navigator scales {len(offsets)} child tables by 16-byte rows')
    return offsets.pop()


def record_stride(corpus, records_offset, anchor):
    """The one constant multiplied with a row index after loading node + records_offset."""
    # Clamp the window to the mapped region holding the anchor: the anchor can
    # sit near a segment start (xh2-520), where a fixed window leaves the image.
    region = next(((base, len(data)) for base, data in corpus.regions
                   if base <= anchor < base + len(data)), None)
    if region is None:
        raise ValueError(f'Menu navigator {anchor:#x} is outside the mapped image')
    base, size = region
    lo = max(anchor - RECORD_WINDOW, base)
    hi = min(anchor + RECORD_WINDOW, base + size)
    decoder = Cs(CS_ARCH_ARM64, CS_MODE_ARM)
    decoder.detail = True
    decoder.skipdata = True
    code = list(decoder.disasm(corpus.read(lo, hi - lo), lo))
    strides = Counter()
    sites = {}
    for position, load in enumerate(code):
        if load.mnemonic != 'ldr':  # also skips SKIPDATA bytes, which carry no operands
            continue
        ops = load.operands
        if (len(ops) != 2 or ops[1].type != ARM64_OP_MEM or ops[1].mem.index
                or ops[1].mem.disp != records_offset or not load.reg_name(ops[0].reg).startswith('x')):
            continue
        following = code[position + 1:position + 7]
        constants = {}
        for ins in following:
            if ins.mnemonic in ('mov', 'movz') and len(ins.operands) == 2 and ins.operands[1].type == 2:
                constants[ins.reg_name(ins.operands[0].reg)] = ins.operands[1].imm
            elif ins.mnemonic in ('umaddl', 'smaddl', 'madd', 'mul', 'umull', 'smull'):
                used = [ins.reg_name(op.reg) for op in ins.operands[1:3]]
                for name in used:
                    if name in constants:
                        strides[constants[name]] += 1
                        sites.setdefault(constants[name], []).append(ins.address)
    if not strides:
        raise ValueError('No record-table index scaling found near the menu navigator')
    (stride, count), *rest = strides.most_common()
    if rest and rest[0][1] * 2 >= count:
        raise ValueError(f'Record strides disagree: {dict(strides)}')
    return stride, sorted(sites[stride])


class _Image:
    """Bounded reads of LP64 menu nodes and child tables."""
    def __init__(self, corpus, layout):
        self.corpus = corpus
        self.layout = layout
        self.size = layout['records_offset'] + POINTER_BYTES + 8

    def read(self, address, size):
        try:
            return self.corpus.read(address, size)
        except ValueError:
            return None

    def node(self, address):
        data = self.read(address, self.size)
        if data is None:
            return None
        words = struct.unpack_from('<5i', data)
        parent, children, records = struct.unpack_from('<3Q', data, self.layout['parent_offset'])
        ordinal, = struct.unpack_from('<H', data, self.layout['records_offset'] + POINTER_BYTES)
        return dict(address=address, node_index=words[0], kind=words[1], setting=words[2],
                    rows_per_page=words[3], flags=words[4], parent=parent, children=children,
                    records=records, ordinal=ordinal)

    def rows(self, table):
        rows = []
        for row in range(MAX_ROWS + 1):
            data = self.read(table + row * CHILD_BYTES, CHILD_BYTES)
            if data is None:
                return None
            key, pad, child = struct.unpack('<iIQ', data)
            if key == END_KEY:
                return rows if child == 0 else None
            if pad:
                return None
            rows.append((key, child))
        return None


def walk(image, root, known=frozenset()):
    """Every node reachable from root and not in `known`, or None when the walk
    leaves well-formed nodes. Known nodes were checked by an earlier walk."""
    nodes, order, queue = {}, [], deque([(root, 0)])
    agree = total = 0
    while queue:
        address, depth = queue.popleft()
        if address in nodes or address in known:
            continue
        node = image.node(address)
        if node is None:
            return None
        rows = image.rows(node['children']) if node['children'] else []
        if rows is None:
            return None
        node['rows'] = rows
        node['depth'] = depth
        nodes[address] = node
        order.append(address)
        if len(nodes) > MAX_NODES:
            return None
        for _, child in rows:
            if not child:
                continue
            target = image.node(child)
            if target is None:
                return None
            total += 1
            agree += target['parent'] == address
            queue.append((child, depth + 1))
    return nodes, order, agree, total


def adrp_add_constants(corpus):
    """Addresses formed by ADRP xd + ADD xd, xd, #imm12 anywhere in the mapped image."""
    found = Counter()
    for base, data in corpus.regions:
        words = np.frombuffer(data, dtype='<u4', count=len(data) // 4).astype(np.int64)
        first, second = words[:-1], words[1:]
        register = first & 31
        hit = (((first & 0x9f000000) == 0x90000000) & ((second & 0xffc00000) == 0x91000000)
               & (((second >> 5) & 31) == register) & ((second & 31) == register))
        index = np.nonzero(hit)[0]
        word = first[index]
        page = ((((word >> 5) & 0x7ffff) << 2) | ((word >> 29) & 3)) << 12
        page = np.where(page & (1 << 32), page - (1 << 33), page)
        pc = base + index * 4
        found.update(((pc & ~0xfff) + page + ((second[index] >> 10) & 0xfff)).tolist())
    return found


def roots(corpus, image, constants=None):
    """Code-loaded nodes with a null parent whose walks are well formed."""
    result = []
    constants = adrp_add_constants(corpus) if constants is None else constants
    for address, references in sorted(constants.items()):
        node = image.node(address)
        if (node is None or node['parent'] or not node['children']
                or not 0 <= node['node_index'] < 0x10000):
            continue
        walked = walk(image, address)
        if walked is None:
            continue
        nodes, _, agree, total = walked
        if len(nodes) < MIN_ROOT_NODES or total == 0 or agree < MIN_PARENT_AGREEMENT * total:
            continue
        result.append(dict(address=address, node_index=node['node_index'], references=references,
                           node_count=len(nodes), parent_agreement=[agree, total]))
    indexes = [root['node_index'] for root in result]
    if 0 not in indexes:
        raise ValueError('No menu root with node index 0')
    if len(set(indexes)) != len(indexes):
        raise ValueError(f'Menu roots repeat node indexes: {indexes}')
    return sorted(result, key=lambda root: root['node_index'])


def registry(corpus, image, constants, root):
    """The menu-id registry: a code-loaded table of `{int id; node *node}` rows whose
    first row is `{0, root}` and which ends at the first null node."""
    head = struct.pack('<iIQ', 0, 0, root)
    tables = [address for address in constants if image.read(address, CHILD_BYTES) == head]
    if len(tables) != 1:
        raise ValueError(f'{len(tables)} code-loaded menu registries start with root 0')
    table = tables[0]
    rows = []
    for row in range(MAX_NODES + 1):
        data = image.read(table + row * CHILD_BYTES, CHILD_BYTES)
        if data is None:
            raise ValueError('Menu registry leaves the mapped image')
        key, pad, node = struct.unpack('<iIQ', data)
        if node == 0:
            break
        if pad or image.node(node) is None:
            raise ValueError(f'Menu registry row {row} is not an id and a node')
        rows.append(dict(id=key, node=node))
    else:
        raise ValueError('Menu registry lacks its null end row')
    ids = [row['id'] for row in rows]
    if len(set(ids)) != len(ids):
        raise ValueError('Menu registry repeats ids')
    return dict(address=table, rows=rows)


def roles(corpus, table):
    """Named menus (menu_core.MENU_ROLE_KINDS) by registry id: the UI_MENU_KIND
    enum value of each, which must be a registry id. An unrecovered enum leaves
    no roles, as on ILP32 bodies."""
    from .menu_core import MENU_ROLE_KINDS, enum_names
    try:
        kinds = enum_names(corpus, 'UI_MENU_KIND_SETUP')
    except ValueError as error:
        corpus.diagnostics.append(dict(locator='menu_tree64.roles', rejected=str(error)))
        return {}
    ids = {row['id'] for row in table['rows']}
    found = {role: kinds[name] for role, name in MENU_ROLE_KINDS.items() if name in kinds}
    outside = sorted(role for role, menu in found.items() if menu not in ids)
    if outside:
        raise ValueError('Menu roles name ids outside the registry: ' + ', '.join(outside))
    return found


def tree(corpus):
    """The AArch64 menu tree contract (fact `menu_tree`)."""
    if corpus.arch != 'aarch64':
        raise ValueError('menu_tree64 reads LP64 menu nodes only')

    def locate():
        from .menu_node64 import node_layout
        cursor = node_layout(corpus)
        children_offset = child_layout(corpus, cursor['navigator'])
        parent_offset = children_offset - POINTER_BYTES
        records_offset = children_offset + POINTER_BYTES
        if parent_offset != (NODE_WORDS * 4 + POINTER_BYTES - 1) & ~(POINTER_BYTES - 1):
            raise ValueError('Child table does not follow five words and an aligned parent pointer')
        record_bytes, record_sites = record_stride(corpus, records_offset, cursor['navigator'])
        layout = dict(parent_offset=parent_offset, children_offset=children_offset,
                      records_offset=records_offset)
        image = _Image(corpus, layout)
        constants = adrp_add_constants(corpus)
        found = roots(corpus, image, constants)
        table = registry(corpus, image, constants, found[0]['address'])
        by_root = {root['node_index']: root['address'] for root in found}
        for row in table['rows']:
            if row['id'] in by_root and by_root[row['id']] != row['node']:
                raise ValueError(f"Registry id {row['id']} names another node than root {row['id']}")
        starts = [root['address'] for root in found] + [row['node'] for row in table['rows']]
        nodes, seen = {}, set()
        for start in starts:
            if start in seen:
                continue
            walked = walk(image, start, seen)
            if walked is None:
                raise ValueError(f'Registry node {start:#x} leads outside well-formed nodes')
            walked, order, _, _ = walked
            for address in order:
                node = walked[address]
                seen.add(address)
                rows = node.pop('rows')
                node['row_count'] = len(rows)
                node['rows'] = [dict(key=key, child=child) for key, child in rows]
                node['node_sha256'] = _digest(image.read(address, image.size))
                if node['children']:
                    node['children_sha256'] = _digest(image.read(node['children'], (len(rows) + 1) * CHILD_BYTES))
                if node['records'] and rows:
                    node['records_sha256'] = _digest(image.read(node['records'], len(rows) * record_bytes))
                nodes[f'{address:#x}'] = node
        corpus.diagnostics.append(dict(locator='menu_tree64.tree', navigator=cursor['navigator'],
                                       record_sites=record_sites[:8], roots=found))
        return dict(
            cursor_address=cursor['base'], cursor_offset=cursor['cursor_offset'],
            roots=found, registry=table, roles=roles(corpus, table), nodes=nodes,
            descriptor=dict(size=image.size, pointer_bytes=POINTER_BYTES, children_offset=children_offset,
                            records_offset=records_offset, child_bytes=CHILD_BYTES, record_bytes=record_bytes,
                            end_key=END_KEY,
                            fields=dict(menu_id=0, type_code=4, setting_id=8, rows_per_page=12, flags_word=16,
                                        parent_pointer=parent_offset, item_array=children_offset,
                                        handlers_pointer=records_offset, ordinal=records_offset + POINTER_BYTES)))
    return corpus.cached('menu tree contract (lp64)', locate)


def fact_value(contract):
    """The published `menu_tree` value: descriptor, roots, the registry and its nodes
    (the pages a menu id names), without row lists or record hashes. The walk below
    them stays in the locator, which mod builds call directly."""
    keep = {f"{row['node']:#x}" for row in contract['registry']['rows']}
    nodes = {address: {key: value for key, value in node.items() if key not in ('rows', 'records_sha256')}
             for address, node in contract['nodes'].items() if address in keep}
    return dict(contract, nodes=nodes)
