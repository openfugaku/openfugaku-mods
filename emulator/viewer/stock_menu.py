"""Stock menu tables read with a firmware-located descriptor layout.

These are passive host reads. A menu occurrence is its own descriptor and row
key; setting IDs do not identify an occurrence. No X70 layout or root number
is a default for another firmware.
"""
from collections import defaultdict
from dataclasses import dataclass
from hashlib import sha256
import struct


FIELDS = ('menu_id', 'type_code', 'setting_id', 'rows_per_page', 'flags_word',
          'parent_pointer', 'item_array', 'handlers_pointer')


@dataclass(frozen=True)
class MenuLayout:
    size: int
    fields: dict
    row_size: int
    row_key: int
    row_child: int
    caption_words: int
    sentinel: int
    max_kind: int
    nowrap_flags: int

    @classmethod
    def checked(cls, data):
        if not isinstance(data, dict) or set(data) != set(cls.__dataclass_fields__):
            raise ValueError('Menu layout requires the firmware descriptor and row fields')
        value = cls(**data)
        if (type(value.size) is not int or not 32 <= value.size <= 256 or value.size % 4
                or not isinstance(value.fields, dict) or set(value.fields) != set(FIELDS)
                or any(type(v) is not int or v % 4 or not 0 <= v <= value.size-4
                       for v in value.fields.values())
                or len(set(value.fields.values())) != len(FIELDS)
                or type(value.row_size) is not int or not 8 <= value.row_size <= 256 or value.row_size % 4
                or any(type(v) is not int or v % 4 or not 0 <= v <= value.row_size-4
                       for v in (value.row_key, value.row_child)) or value.row_key == value.row_child
                or type(value.caption_words) is not int or not 1 <= value.caption_words <= 64
                or type(value.sentinel) is not int or not 0 <= value.sentinel <= 0xffffffff
                or type(value.max_kind) is not int or not 0 <= value.max_kind <= 255
                or type(value.nowrap_flags) is not int or not 0 <= value.nowrap_flags <= 0xffffffff):
            raise ValueError('Invalid firmware menu descriptor layout')
        return value


def read_exact(read, address, size):
    if type(address) is not int or not 0 < address < address+size <= 1 << 32:
        raise ValueError('Menu read is outside its bounded address space')
    data = bytes(read(address, size))
    if len(data) != size:
        raise ValueError('Truncated stock menu table')
    return data


def descriptor(read, pointer, layout, *, root_count, max_items=1024, verified_root_type=None):
    if type(root_count) is not int or not 1 <= root_count <= 4096:
        raise ValueError('Menu root count must come from the firmware table')
    if type(max_items) is not int or not 1 <= max_items <= 1024:
        raise ValueError('Menu row bound must be between 1 and 1024')
    raw = read_exact(read, pointer, layout.size)
    result = {name:struct.unpack_from('<I', raw, offset)[0] for name,offset in layout.fields.items()}
    if verified_root_type is not None and (type(verified_root_type) is not int
            or result['type_code'] != verified_root_type):
        raise ValueError('Stock root descriptor type differs from its verified value')
    if (result['menu_id'] >= root_count
            or (result['type_code'] > layout.max_kind and verified_root_type is None)
            or result['rows_per_page'] > max_items):
        raise ValueError('Not a bounded stock menu descriptor')
    rows=[]
    if result['item_array']:
        for index in range(max_items+1):
            raw = read_exact(read, result['item_array']+index*layout.row_size, layout.row_size)
            key,child=(struct.unpack_from('<I',raw,offset)[0] for offset in (layout.row_key,layout.row_child))
            if (key,child)==(layout.sentinel,0):break
            if index==max_items:raise ValueError('Stock menu row list lacks its bounded terminator')
            rows.append(dict(index=index,value=key,child_pointer=child))
    result.update(pointer=pointer,raw_items=rows,wraps_navigation=result['flags_word']!=layout.nowrap_flags)
    return result


class StockMenus:
    def __init__(self,image,symbols,catalog,*,verified_root_types=None):
        self.image,self.symbols,self.catalog=image,symbols,catalog
        spec=catalog.data['menus']
        # thaw mappings supplied by the immutable checked catalog.
        from emulator.boards.profile import thaw
        self.layout=MenuLayout.checked(thaw(spec['layout']))
        count=spec['root_count']
        if type(count) is not int or not 1<=count<=4096:raise ValueError('Invalid menu root table count')
        self.roots=struct.unpack('<'+'I'*count,read_exact(image.read,symbols[spec['roots_symbol']],count*4))
        self.nodes,self.incoming={},defaultdict(list)
        pending=list(dict.fromkeys(p for p in self.roots if p))
        roots=set(pending)
        verified_root_types = {} if verified_root_types is None else verified_root_types
        if not isinstance(verified_root_types, dict):
            raise ValueError('Verified root types must identify actual root pointers')
        for pointer,proof in verified_root_types.items():
            if (pointer not in roots or not isinstance(proof, tuple) or len(proof) != 2
                    or type(proof[0]) is not int or not 0 <= proof[0] <= 0xffffffff
                    or not isinstance(proof[1], str) or len(proof[1]) != 64
                    or any(char not in '0123456789abcdef' for char in proof[1])):
                raise ValueError('Verified root types must identify actual root pointers and descriptor hashes')
            if sha256(read_exact(image.read,pointer,self.layout.size)).hexdigest() != proof[1]:
                raise ValueError('Verified root descriptor hash differs from stock bytes')
        while pending:
            pointer=pending.pop()
            if pointer in self.nodes:continue
            proof=verified_root_types.get(pointer)
            try:node=descriptor(image.read,pointer,self.layout,root_count=count,
                                verified_root_type=proof[0] if proof else None)
            except ValueError:
                if pointer in roots:raise
                continue  # FUNCTION children may be scalar operation values.
            if len(self.nodes)>=4096:raise ValueError('Stock menu graph exceeds its descriptor bound')
            rows=[]
            for row in node['raw_items']:
                key,child=row['value'],row['child_pointer']
                width=self.layout.caption_words
                record=(struct.unpack('<'+'I'*width,read_exact(image.read,
                    node['handlers_pointer']+row['index']*width*4,width*4))
                    if node['handlers_pointer'] else (0,)*width)
                rows.append(dict(key=key,child=child,record=record))
                if child:
                    self.incoming[child].append((pointer,key));pending.append(child)
            self.nodes[pointer]=dict(pointer=pointer,code=node['menu_id'],kind=node['type_code'],
                setting=node['setting_id'],page_size=node['rows_per_page'],parent=node['parent_pointer'],rows=rows)

    def pointer(self,menu,via=None):
        if via is not None:
            if via.key is None:raise ValueError('via must identify an opening row with key=')
            parent=self.pointer(via.menu,via.via)
            pointer=self.row(parent,via.key)['child']
            expected=menu if type(menu)is int else self.nodes.get(self.symbols.get(menu),{}).get('code')
            if pointer not in self.nodes or self.nodes[pointer]['code']!=expected:
                raise ValueError('via does not open the referenced menu')
            return pointer
        pointer=(self.roots[menu] if 0<=menu<len(self.roots) else 0) if type(menu)is int else self.symbols.get(menu,0)
        if pointer not in self.nodes:raise ValueError(f'Unknown stock menu: {menu!r}')
        return pointer

    def row(self,pointer,key):
        matches=[r for r in self.nodes[pointer]['rows'] if r['key']==key]
        if len(matches)!=1:
            node=self.nodes[pointer]
            raise ValueError(f'Unknown or ambiguous stock menu row: key {key!r} in menu {node["code"]:#x} '
                             f'(node {pointer:#x}, {len(matches)} matches; keys '
                             f'{[r["key"] for r in node["rows"]]})')
        return matches[0]

    def reference(self,pointer,_seen=()):
        """Name an occurrence through its opening row when its code is shared."""
        from fujimod.walkthroughs.text import MenuReference
        if pointer not in self.nodes:raise ValueError('Unknown stock menu occurrence')
        if pointer in _seen:raise ValueError('Stock menu opening-row cycle')
        code=self.nodes[pointer]['code']
        if 0<=code<len(self.roots) and self.roots[code]==pointer:
            return MenuReference(code)
        opener=self.opener(pointer)
        if opener is None:raise ValueError('Stock menu occurrence has no opening row')
        parent,key=opener
        opening=self.reference(parent,(*_seen,pointer))
        return MenuReference(code,via=MenuReference(opening.menu,key,via=opening.via))

    @property
    def root_routes(self):
        return self.catalog.root_routes

    def opener(self,pointer):
        parent=self.nodes[pointer]['parent']
        choices=[pair for pair in self.incoming[pointer] if pair[0]==parent] or self.incoming[pointer]
        code=self.nodes[pointer]['code']
        if code in self.root_routes and 0<=code<len(self.roots) and self.roots[code]==pointer:return None
        if len(choices)>1:raise ValueError('Shared stock menu has multiple openers; supply via=')
        return choices[0] if choices else None


class LocatedMenus(StockMenus):
    """An LP64 stock menu graph (X-Processor 5) from a located tree contract.

    The contract (tools.bringup.locators.menu_tree64.tree) already walked every
    node with 8-byte pointers and 16-byte child rows. There is no root table:
    a menu id names its node through the registry, so `roots` is indexed by id
    and holds zero for an id the registry lacks. Record words are read here at
    the contract's record stride."""

    def __init__(self, image, contract, catalog):
        d = contract['descriptor']
        if (d.get('pointer_bytes') != 8 or d.get('child_bytes') != 16
                or type(d.get('record_bytes')) is not int or d['record_bytes'] % 4
                or not 4 <= d['record_bytes'] <= 256):
            raise ValueError('Located menu contract is not the LP64 node and row ABI')
        self.image, self.symbols, self.catalog, self.layout = image, {}, catalog, None
        rows = contract['registry']['rows']
        ids = [row['id'] for row in rows]
        if not rows or len(set(ids)) != len(ids) or any(type(i) is not int or not 0 <= i < 4096 for i in ids):
            raise ValueError('Located menu registry ids must be distinct and bounded')
        self.roots = [0] * (max(ids) + 1)
        for row in rows:
            self.roots[row['id']] = row['node']
        self.nodes, self.incoming = {}, defaultdict(list)
        words = d['record_bytes'] // 4
        for node in contract['nodes'].values():
            pointer = node['address']
            if pointer in self.nodes or len(self.nodes) >= 8192:
                raise ValueError('Located menu nodes repeat or exceed their bound')
            records = node['records']
            entries = []
            for index, row in enumerate(node['rows']):
                record = (struct.unpack('<' + 'I' * words, read_exact(image.read,
                          records + index * d['record_bytes'], d['record_bytes']))
                          if records else (0,) * words)
                entries.append(dict(key=row['key'], child=row['child'], record=record))
                if row['child']:
                    self.incoming[row['child']].append((pointer, row['key']))
            self.nodes[pointer] = dict(pointer=pointer, code=node['node_index'], kind=node['kind'],
                                       setting=node['setting'], page_size=node['rows_per_page'],
                                       parent=node['parent'], rows=entries)
        for row in rows:
            node = self.nodes.get(row['node'])
            if node is None or node['code'] != row['id']:
                raise ValueError('Located menu registry row does not name its node')


@dataclass(frozen=True)
class CursorLayout:
    size: int
    fields: dict
    status_offset: int
    status_stride: int
    status_width: int

    @classmethod
    def checked(cls, data):
        names = {'pointer','cursor','subcursor','visible_count','value_cursor','raw_count','filtered_count'}
        if not isinstance(data,dict) or set(data) != set(cls.__dataclass_fields__):
            raise ValueError('Menu cursor requires an explicit firmware layout')
        value = cls(**data)
        if (type(value.size) is not int or not 28 <= value.size <= 256 or value.size % 4
                or not isinstance(value.fields,dict) or set(value.fields) != names
                or any(type(v) is not int or v % 4 or not 0 <= v <= value.size-4 for v in value.fields.values())
                or len(set(value.fields.values())) != len(names)
                or type(value.status_offset) is not int or not value.size <= value.status_offset <= 4096
                or type(value.status_stride) is not int or not 1 <= value.status_stride <= 64
                or type(value.status_width) is not int or value.status_width not in (1,2,4)
                or value.status_stride < value.status_width):
            raise ValueError('Invalid firmware menu cursor layout')
        return value


def current_menu(read, base, cursor_layout, menu_layout, *, root_count):
    """Observe the live cursor with its firmware's descriptor and status geometry."""
    raw = read_exact(read,base,cursor_layout.size)
    state = {name:struct.unpack_from('<I',raw,offset)[0] for name,offset in cursor_layout.fields.items()}
    pointer = state['pointer']
    if not pointer:
        return dict(pointer=0,menu_id=None,type_code=None,setting_id=None,cursor=None,
            subcursor=None,visible_count=None,filtered_count=None,raw_count=None,
            selected_item=None,wraps_navigation=False,item_statuses=[],raw_items=[])
    result = descriptor(read,pointer,menu_layout,root_count=root_count)
    result.update(state)
    rows = result['raw_items']
    result['selected_item'] = dict(rows[state['cursor']]) if state['cursor'] < len(rows) else None
    result['item_statuses'] = [int.from_bytes(read_exact(read,
        base+cursor_layout.status_offset+i*cursor_layout.status_stride,cursor_layout.status_width),'little')
        for i in range(len(rows))]
    return result
