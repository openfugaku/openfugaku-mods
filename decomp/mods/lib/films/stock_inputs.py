"""Located compatibility inputs for the selected film extension target."""
from hashlib import sha256
from functools import cached_property, lru_cache
import json
from pathlib import Path
import re
import struct
import sys

from decomp.mods.lib.resources.stock_choice_inputs import ROOT, StockInputs, StockInputError, run_generator
from decomp.tools import stock_code


@lru_cache(maxsize=None)
def selected_stock(firmware_id):
    return StockInputs(firmware_id)


def located_field(stock, name):
    """Constants of one reviewed `mod_layouts` field of the selected body."""
    field = stock.fact('mod_layouts')['fields'].get(name) or {}
    if field.get('status') != 'reviewed':
        raise StockInputError(f'{stock.firmware_id}: film field {name} is not located: '
                              + str(field.get('reason') or 'not published'))
    return field['constants']


def compatibility_shape(stock):
    """Rule rows, key columns and settings-field input count of the body's film
    compatibility resolver, or None where film choices follow only the per-mode
    availability records (FILM_COMPATIBILITY, tools/bringup/locators/film_settings.py:
    two rows on the X70 and X30, one on the X100T 1.11, none on the 2013 bodies)."""
    field = located_field(stock, 'FILM_COMPATIBILITY')
    if not field['RESOLVER']:
        return None
    return field['ROWS'], field['COLUMNS'], field['INPUTS']


def compatibility_table(firmware_id):
    """Stock keys and every rule row at the target's column count, or None
    where the body has no film compatibility resolver."""
    stock = selected_stock(firmware_id)
    path = Path(__file__).resolve()
    stock.inputs[str(path.relative_to(ROOT))] = sha256(path.read_bytes()).hexdigest()
    shape = compatibility_shape(stock)
    if shape is None:
        return None
    rows, columns, inputs = shape
    def words(name, row):
        return list(struct.unpack(f'<{columns}I', stock.read(stock.symbol(name)+row*columns*4, columns*4)))
    keys = words('ui_film_compatibility_keys', 0)
    if keys[0] != 0 or any(not 0 < value < 0x80 for value in keys[1:inputs]):
        raise StockInputError('Film compatibility keys lack checked setting-field indexes')
    rules = [words('ui_film_compatibility_rules', row) for row in range(rows)]
    return keys, rules, inputs, stock.inputs


def record_film_field(firmware_id):
    """Settings offset compared by the located film record accessor."""
    stock = selected_stock(firmware_id)
    entry = stock.symbol('record_setting_8c_changed')
    loads = [stock_code.instruction(stock.read, entry+at) for at in (8, 12)]
    matches = [re.fullmatch(rf'{dest}, \[{base}, #(0x[0-9a-f]+|\d+)\]', ins.op_str) if ins.mnemonic == 'ldr' else None
               for ins, dest, base in zip(loads, ('r3', 'r0'), ('r0', 'r1'))]
    if not all(matches) or matches[0][1] != matches[1][1] or int(matches[0][1], 0) % 4:
        raise StockInputError('Film record accessor lacks one compared settings field')
    return int(matches[0][1], 0)


# Located bracket conversion slots per stock layout: X70 points two slots per
# bracket mode (413-418) at one table and stores through one two-argument
# setter; X30 and the 2013 bodies have one slot per mode (X30 405-407, X20
# 161-163), each with its own one-argument setter (FILM_BRACKET_STORES).
BRACKET_LAYOUTS = {6: 'paired', 3: 'per-mode'}

# Native conversion rows per body (conversion_layouts.json). The film
# setting's located code table names every native film once in its UI and its
# image-processing code column. X70 orders both by row; the X-T1 and the 2013
# bodies keep their image-processing codes in menu order, so the row index and
# the columns differ. A listed body pins the whole table and both columns.
CONVERSION_LAYOUTS_PATH = Path(__file__).resolve().parent/'conversion_layouts.json'
CONVERSION_LAYOUTS = json.loads(CONVERSION_LAYOUTS_PATH.read_text())['targets']
CODE_TERMINATOR, CODE_UNSET = 0xffff, 0x7ffffffe


def code_table(stock, slot_symbol):
    """Bytes, row count and row words of the code table one setting slot names.

    menu_symbol_tables locates every setting's code table: its row count, the
    native film count for FILM SIMULATION (X70 14, X20 13), and the width of
    the body's rows (code_row_bytes: X20 three words; four where absent, X70).
    The bytes continue through the 0xffff terminator row and must equal the
    located table's digest where the fact records one."""
    tables = stock.fact('menu_symbol_tables')
    slot = stock.symbol(slot_symbol)
    located = [row for row in tables['code'].values() if row['slot'] == slot]
    if len(located) != 1 or stock.word(slot) != located[0]['address']:
        raise StockInputError(f'{stock.firmware_id}: {slot_symbol} lacks one located code table')
    row, row_bytes = located[0], tables.get('code_row_bytes', 16)
    if row_bytes not in (12, 16):
        raise StockInputError(f'{stock.firmware_id}: setting code rows of {row_bytes} bytes are not checked')
    data = stock.read(row['address'], (row['count']+1)*row_bytes)
    if 'sha256' in row and sha256(data).hexdigest() != row['sha256']:
        raise ValueError('Native conversion layout changed')
    return data, row['count'], row_bytes//4


def conversion_rows(data, count, words):
    """The stock rows of one code table: each code column (row words 0 and 2)
    names every native code 0..count-1 once, and the terminator row follows.

    A changed table is a generator fault, not missing target evidence: it
    raises ValueError so the build stops instead of disabling the film library."""
    if len(data) != 4*words*(count+1):
        raise ValueError('Native conversion layout changed')
    rows = [list(struct.unpack(f'<{words}I', data[4*words*i:4*words*(i+1)])) for i in range(count+1)]
    if rows[-1][:3] != [CODE_TERMINATOR]*3 or any(sorted(r[c] for r in rows[:-1]) != list(range(count)) for c in (0, 2)):
        raise ValueError('Native conversion layout changed')
    return rows[:-1]


def native_conversion_rows(firmware_id, data, count, words):
    """The stock FILM SIMULATION conversion rows, checked against the body's committed layout where it has one."""
    rows = conversion_rows(data, count, words)
    layout = CONVERSION_LAYOUTS.get(firmware_id)
    if layout is not None and (sha256(data).hexdigest() != layout['sha256']
                               or [[r[0], r[2]] for r in rows] != layout['rows']):
        raise ValueError('Native conversion layout changed')
    return rows


def extended_conversion(native, words, first, added, cards):
    """Native rows, then the rows of the added films (IDs from `first`) and card films, then the terminator.

    Film IDs are stable across bodies (lib/films/names.c), and the stock
    lookup can key a row by its index, so an added film keeps the row its ID
    names: a body with fewer native films than `first` (X20 13, no CLASSIC
    CHROME) gets unset rows in between. Rows hold the ID in both code columns;
    the secondary code (row word 1) continues the native one where the body
    fills it (X70 0..10, so ID - 3) and stays unset where it does not (X20,
    every bracket table). Row words past the third stay unset."""
    if len(native) > first:
        raise StockInputError(f'FILM SIMULATION has {len(native)} native films; lib/films adds films from ID {first}')
    secondary = [row[1] for row in native if row[1] != CODE_UNSET]
    shift = first - (max(secondary) + 1) if secondary else None
    def row(value):
        return [value, CODE_UNSET if shift is None else value - shift, value, CODE_UNSET][:words]
    return (native + [[CODE_UNSET]*words for _ in range(first - len(native))] + [row(v) for v in added]
            + [row(u) for u in cards] + [[CODE_TERMINATOR]*words])


REFERENCE = 'x70-110'
MAX_PICKER_ROWS = 64
# X70 film values whose availability flags an added film takes, in preference order.
ADDED_FLAGS_FROM = (13, 12)   # CLASSIC CHROME, PRO Neg. Hi
# Bitmap descriptor fields and payload digest that make two stock bitmaps one image.
BITMAP_IDENTITY = ('width', 'height', 'kind', 'payload_size', 'payload_sha256')


class ReferenceWitness:
    """Byte witnesses pairing a body's stock picker words with X70 1.10's:
    English caption text (menu_captions) and bitmap payloads (menu_layout.resources)."""

    def __init__(self, firmware_id):
        self.firmware_id = firmware_id

    @cached_property
    def corpus(self):
        from tools.bringup.locators.corpus import Corpus
        return Corpus(self.firmware_id)

    @cached_property
    def _bitmaps(self):
        from tools.bringup.locators import menu_layout
        try:
            return menu_layout.resources(self.corpus)['records'], menu_layout.reference_resources(self.corpus)['records']
        except (ValueError, KeyError, OSError) as error:
            raise StockInputError(f'{self.firmware_id}: stock bitmap payloads unavailable: {error}') from error

    @cached_property
    def _captions(self):
        from decomp.mods.lib.resources import stock_text
        return stock_text.Captions(self.corpus)

    def _bitmap(self, records, resource):
        index = resource & 0xffffff
        row = records[index] if resource >> 24 == 0xff and index < len(records) else {}
        if not row.get('payload_sha256'):
            raise StockInputError(f'{self.firmware_id}: stock bitmap {resource:#x} has no bounded payload')
        return tuple(row[key] for key in BITMAP_IDENTITY)

    def same_bitmap(self, resource, reference):
        target, source = self._bitmaps
        return self._bitmap(target, resource) == self._bitmap(source, reference)

    def same_text(self, resource, reference):
        from decomp.mods.lib.resources.stock_text import _text
        captions = self._captions
        text = _text(captions.raw, captions.base, captions.table, resource)
        return bool(text) and text == _text(captions.ref_raw, captions.ref_base, captions.ref_table, reference)


@lru_cache(maxsize=None)
def reference_witness(firmware_id):
    return ReferenceWitness(firmware_id)


def record_words(stock):
    """Words of one menu record (menu_tree record_bytes: X70 32 bytes, X-T1 20, X20 16)."""
    width = stock.fact('menu_tree')['descriptor']['record_bytes']
    if width % 4 or not 4 <= width <= 32:
        raise StockInputError(f'{stock.firmware_id}: menu records of {width} bytes are not checked')
    return width // 4


def picker_rows(stock, children, records):
    """(child value, record words) of each row of one located picker table, through its END row."""
    words, base = record_words(stock), stock.symbol(children)
    keys = []
    for index in range(MAX_PICKER_ROWS + 1):
        key = stock.word(base + 8*index)
        if key == CODE_UNSET:
            break
        keys.append(key)
    else:
        raise StockInputError(f'{stock.firmware_id}: {children} is unterminated')
    data = stock.read(stock.symbol(records), 4*words*len(keys))
    return [(key, list(struct.unpack_from(f'<{words}I', data, 4*words*row))) for row, key in enumerate(keys)]


def native_films(stock, values, q_picker=None):
    """{picker value: X70 film value} of a body's stock films.

    Row v of the located FILM SIMULATION conversion table holds, in its code
    column, the X70 film value of native value v (X20 and X-T1 6 = PRO Neg. Hi,
    X70 12; the X70 is the identity). The map must be injective. Where the body
    has a Q picker, (children, records) symbols, each row's bitmap must be the
    X70 Q bitmap of the film the map names."""
    data, count, words = code_table(stock, 'ui_film_conversion_slot')
    rows = conversion_rows(data, count, words)
    if any(value >= len(rows) for value in values):
        raise StockInputError(f'{stock.firmware_id}: a film picker value has no conversion row')
    films = {value: rows[value][2] for value in values}
    if len(set(films.values())) != len(films):
        raise StockInputError(f'{stock.firmware_id}: film picker values share an X70 film')
    if q_picker is not None:
        reference = selected_stock(REFERENCE)
        source = dict(picker_rows(reference, 'ui_film_picker_3_children', 'ui_film_picker_3_records'))
        witness = reference_witness(stock.firmware_id)
        for value, record in picker_rows(stock, *q_picker):
            if value not in films or films[value] not in source:
                raise StockInputError(f'{stock.firmware_id}: Q film picker lists value {value} outside the film picker')
            if not witness.same_bitmap(record[0], source[films[value]][0]):
                raise StockInputError(f'{stock.firmware_id}: Q bitmap of film value {value} is not the X70 '
                                      f'bitmap of film {films[value]}')
    return films


def availability_rows(stock, table):
    """Value records of one located film availability table, and the flags an added film takes.

    The row count is the located one (menu_symbol_tables flags, through the
    END record); the record stride (X70 96, X30 and X20 108, X100T 36 bytes)
    is the one stride at which the value column lists distinct native films
    and ends with END at that row. The value column holds film codes, the
    conversion table's code column (X70 film values), not picker values: each
    X20 bracket table lists 0, 3, 1, 11, 12, 7, 9, 8, 10, 5, its ten films in
    X70 numbering (MONOCHROME 7, where its pickers list 11). An added film takes
    the flags of CLASSIC CHROME, else PRO Neg. Hi, which shares CLASSIC CHROME's
    flags in every X70 table."""
    base = stock.symbol(table)
    located = [row for row in stock.fact('menu_symbol_tables')['flags'].values() if row['address'] == base]
    if len(located) != 1 or located[0]['ranged']:
        raise StockInputError(f'{stock.firmware_id}: {table} lacks one located value table')
    count = located[0]['count']
    def column(stride):
        try:
            values = [stock.word(base+stride*i) for i in range(count)]
        except StockInputError:
            return None
        films = values[:-1]
        return values if values[-1] == CODE_UNSET and len(set(films)) == len(films) and max(films) < 0x100 else None
    strides = [s for s in range(0x24, 0x200, 4) if column(s)]
    if len(strides) != 1:
        raise StockInputError('Target availability records lack one checked value-row stride')
    stride = strides[0]
    rows = [list(struct.unpack(f'<{stride//4}I', stock.read(base+stride*i, stride))) for i in range(count)]
    for film in ADDED_FLAGS_FROM:
        template = [row for row in rows[:-1] if row[0] == film]
        if template:
            return rows, template[0][1:]
    raise StockInputError(f'{stock.firmware_id}: {table} lists neither CLASSIC CHROME nor PRO Neg. Hi')


def bracket_slots(stock):
    """Setting codes of the target's located bracket conversion slots, in order."""
    base = stock.symbol('ui_setting_code_tables')
    names = [f'ui_film_bracket_{n}_conversion_slot' for n in range(6)]
    count = sum(name in stock.rows for name in names)
    if count not in BRACKET_LAYOUTS or any(name not in stock.rows for name in names[:count]):
        raise StockInputError('Located film bracket slots match no checked bracket layout')
    return [(stock.symbol(name)-base)//4 for name in names[:count]]


# The leaf form of the scalar setter's tail after its input-state pointer pair
# (X20 ui_input_set_fsim 0x631394: str r0, [r3, #0x134]; frame-pointer return).
LEAF_SCALAR_RETURN = [('add', 'sp, fp, #0'), ('ldm', 'sp!, {fp}'), ('bx', 'lr')]


def store_fields(stock):
    """Observe only the scalar and three-word array written by paired setters.

    The scalar setter ends either `str r4, [r3, #off]; pop {r4, r5, fp, pc}`
    (X70, X30) or, as a leaf, `str r0, [r3, #off]` and LEAF_SCALAR_RETURN (X20)."""
    base = stock.symbol('ui_input_settings')
    results = []
    paired = BRACKET_LAYOUTS[len(bracket_slots(stock))] == 'paired'
    for name, size in [('ui_input_set_fsim',16)]+([('ui_input_set_film_simulation_bracket',28)] if paired else []):
        row = stock.rows.get(name)
        # `weak` setters are bound by their own $INPUT trace string (symbol_resolution);
        # the checked store/return tail below is what proves the observed field.
        if (not row or row['kind']!='function' or row.get('other_unit','main')!='main'
                or row['tier'] not in ('identical','same-code','call-site','weak')):
            raise StockInputError('Film observation requires its paired input setter: '+name)
        ranges = json.loads(row['other_ranges'])
        leaf = (name=='ui_input_set_fsim' and len(ranges)==1 and ranges[0][1]-ranges[0][0]>=4 and
                (lambda i: (i.mnemonic,i.op_str))(stock_code.instruction(stock.read,ranges[0][1]-4))==('bx','lr'))
        if leaf:
            size = 8+4+4*len(LEAF_SCALAR_RETURN)
        if len(ranges)!=1 or ranges[0][1]-ranges[0][0]<size:
            raise StockInputError('Film input setter lacks a complete contiguous tail')
        start = ranges[0][1]-size
        pointer = stock_code.mov_pointer(stock.read,start)
        if not pointer or pointer[:2]!=('mov-pair-14','3') or pointer[3]!=base:
            raise StockInputError('Film input setter tail does not use the mapped input state')
        pairs = [(i.mnemonic,i.op_str) for at in range(start+8,start+size,4)
                 for i in [stock_code.instruction(stock.read,at)]]
        if name=='ui_input_set_fsim':
            source, ret = ('r0', LEAF_SCALAR_RETURN) if leaf else ('r4', [('pop','{r4, r5, fp, pc}')])
            match = re.fullmatch(source+r', \[r3, #(0x[0-9a-f]+|\d+)\]',pairs[0][1])
            if pairs[0][0]!='str' or not match or pairs[1:]!=ret:
                raise StockInputError('Film scalar store/return tail differs')
            offset = int(match[1],0)
        else:
            additions = [re.fullmatch(r'r4, r4, #(0x[0-9a-f]+|\d+)',args)
                         if op=='add' else None for op,args in pairs[:2]]
            if not all(additions) or pairs[2:] != [('str','r5, [r3, r4, lsl #2]'),
                    ('sub','sp, fp, #0x10'),('pop','{r4, r5, r6, fp, pc}')]:
                raise StockInputError('Film bracket store/return tail differs')
            offset = sum(int(match[1],0) for match in additions)*4
        if not 0 < offset < 0x2000 or offset%4:
            raise StockInputError('Film observation field is outside the checked input-state window')
        results.append(base+offset)
    if not paired:
        stores = located_field(stock, 'FILM_BRACKET_STORES')
        if stores['COUNT'] != len(bracket_slots(stock)):
            raise StockInputError('Film bracket setters differ from the located bracket slots')
        results.append(base+stores['FIRST'])
    return results


def native_setting(firmware_id, node_symbol, bracket_index):
    stock = selected_stock(firmware_id)
    node = stock.symbol(node_symbol)
    descriptor = stock.menu_node(node)
    setting,parent = descriptor['setting_id'],descriptor['parent_pointer']
    base = stock.symbol('ui_setting_code_tables')
    main_setting = (stock.symbol('ui_film_conversion_slot')-base)//4
    scalar,brackets = store_fields(stock)
    if setting==main_setting:
        value = scalar
    else:
        slots = bracket_slots(stock)
        if setting not in slots or slots.index(setting)%3!=bracket_index:
            raise StockInputError('Film observation setting does not match its named bracket slot')
        value = brackets+bracket_index*4
    key = 0
    if parent:
        children = stock.menu_node(parent)['item_array']
        for index in range(256):
            key,child = struct.unpack('<2I',stock.read(children+index*8,8))
            if child==node:break
            if key==0x7ffffffe:
                raise StockInputError('Film observation node lacks its checked parent row')
        else:raise StockInputError('Film observation parent is unterminated')
    return dict(node=node,setting=setting,value=value,parent=parent,key=key)


def capture_film_offset(firmware_id):
    """The capture-object field the stock MakerNote FilmMode selector switches on.

    capture_selected_setting_code (called only by capture_store_selected_setting) checks the
    image mode, then loads the capture's native film with one
    ``ldr r3, [r0, #imm]`` and dispatches it through a jump table over films
    0-12: ``cmp r3, #0xc``, or on the X20 ``sub r3, r3, #1; cmp r3, #0xb`` with
    film 0 the default. The field moves between bodies (X70 0x50c, X-E2S
    0x51c, X20 0x5b8)."""
    stock = selected_stock(firmware_id)
    start = stock.symbol('capture_selected_setting_code')
    window = [(at, stock_code.instruction(stock.read, at)) for at in range(start, start+0xa0, 4)]
    found = []
    for index, (at, ins) in enumerate(window[:-2]):
        match = ins and ins.mnemonic == 'ldr' and re.fullmatch(r'r3, \[r0, #(0x[0-9a-f]+)\]', ins.op_str)
        following = [(i.mnemonic, i.op_str) for _, i in window[index+1:index+4] if i]
        dispatch = ('cmp', 'r3, #0xc') in following and ('ldrls', 'pc, [pc, r3, lsl #2]') in following or following == [
            ('sub', 'r3, r3, #1'), ('cmp', 'r3, #0xb'), ('ldrls', 'pc, [pc, r3, lsl #2]')]
        if match and dispatch:
            found.append(int(match[1], 16))
    if len(found) != 1 or not 0 < found[0] < 0x1000 or found[0] % 4:
        raise StockInputError('MakerNote film selector lacks one checked capture film load')
    path = Path(__file__).resolve()
    stock.inputs[str(path.relative_to(ROOT))] = sha256(path.read_bytes()).hexdigest()
    return found[0]
