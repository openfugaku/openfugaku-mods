"""The controls' rows by the control each one binds.

The build reserves the records of a computed list by place, and which control
stands at a place differs by body. Guides, documentation and checks know a
row by its control, so the linked control catalog names each record here:
`bindings_row_<control>` for a control's row, and on the page the controls
with positions share, `bindings_action_row` for FUNCTION and
`bindings_position_<n>` for a position. A place this body has no row for,
and the half of a place's two records its control does not use, is never
shown.
"""
import struct
from dataclasses import dataclass

LIST = 'controls__rows__'
BUTTONS = 'control_buttons__rows__'  # the controls a body lists outside its page of dials
HEADING = 'controls_item'
CONTRACT = '.x70mod.walkthrough_binding_apply'
MAGIC, VERSION = 0x78574241, 3
HEADER = struct.Struct('<4I')
CONTROL_BYTES = 20  # struct FM_Control: name, label, kind, position count, position labels
KIND_POSITION = 2
# Row handles of controls/menu.c: the high half of a row's action id.
ROW_HANDLE, PAGE_HANDLE, PAGE_STRIDE = 1, 0x100, 32


def place_of(function_item):
    """The place of the control whose FUNCTION row has this handle."""
    if function_item < PAGE_HANDLE:
        return function_item - ROW_HANDLE
    return (function_item - PAGE_HANDLE) // PAGE_STRIDE


@dataclass(frozen=True)
class Control:
    place: int
    stored: int | None  # its place in the binding store (fujimod_bindings), when the build says
    name: str
    label: str
    positions: int  # zero for a control whose row is its function
    button: int | None = None  # its place among the controls listed outside the page of dials

    @property
    def record(self):
        if self.button is not None:
            return f'{BUTTONS}row{self.button}_item'
        return f'{LIST}row{self.place}_page_item' if self.positions else f'{LIST}row{self.place}_item'

    @property
    def row(self):
        return 'bindings_row_' + self.name

    @property
    def function_item(self):
        return PAGE_HANDLE + self.place * PAGE_STRIDE if self.positions else ROW_HANDLE + self.place


@dataclass(frozen=True)
class ControlRows:
    callback: int
    controls: tuple[Control, ...]
    names: dict[str, tuple[str, str]]  # record symbol: (name, label)
    unused: frozenset[str]             # records this body never shows


def _contract(inventory, count):
    """(the rows' shared writer, each control's place in the binding store)."""
    section = inventory.elf.get_section_by_name(CONTRACT)
    if section is None or section['sh_flags'] & 2 or section['sh_size'] < HEADER.size:
        raise ValueError('Rebuild controls: binding apply metadata is missing or loaded')
    data = section.data()
    magic, version, callback, listed = HEADER.unpack_from(data)
    if magic != MAGIC or version != VERSION or listed != count or len(data) != HEADER.size + 4 * count:
        raise ValueError('Invalid binding apply metadata header or size')
    stored = struct.unpack_from(f'<{count}I', data, HEADER.size)
    if len(set(stored)) != count:
        raise ValueError('Binding apply metadata repeats a control')
    return callback, stored


def read(inventory, *, contract=True):
    """The linked controls and their records, or None without the controls'
    rows. `contract` reads the EXR II build's metadata of the rows' writer."""
    symbols = {symbol.name: symbol for symbol in inventory.elf.iter_symbols()
               if symbol.name and symbol['st_shndx'] != 'SHN_UNDEF'}
    records = {name for name in symbols if name.startswith((LIST, BUTTONS)) and name.endswith('_item')}
    if not records:
        return None
    needed = 'fujimod_control_catalog', 'fujimod_control_catalog_count', 'FM_controlRowCatalog'
    if any(name not in symbols for name in needed):
        raise ValueError('Rebuild controls: the linked control catalog is missing')
    catalog, size, listed = (symbols[name]['st_value'] for name in needed)
    places = inventory.elf.read(listed, symbols['FM_controlRowCatalog']['st_size'])
    if not places or len(set(places)) != len(places) or max(places) >= inventory.word(size):
        raise ValueError('The controls\' rows name a control outside the linked catalog')
    # The page of dials reserves a place for each of them; the buttons follow in the catalog's order.
    dials = len(places) - sum(name.startswith(BUTTONS) for name in records)
    callback, stored = _contract(inventory, len(places)) if contract else (0, (None,) * len(places))
    controls = []
    for place, (entry, number) in enumerate(zip(places, stored)):
        name, label, kind, positions = (inventory.word(catalog + entry * CONTROL_BYTES + offset)
                                        for offset in (0, 4, 8, 12))
        controls.append(Control(place, number, inventory.string(name), inventory.string(label),
                                positions if kind == KIND_POSITION else 0, place - dials if place >= dials else None))
    names = {control.record: (control.row, control.label) for control in controls}
    names[HEADING] = ('bindings_dial_setting' if dials < len(places) else 'bindings_unlocked_heading', None)
    rows = max(control.positions for control in controls)
    if rows:
        names[f'{LIST}page_item'] = ('bindings_control_page', 'CONTROL')
        names.update({f'{LIST}page_row{row + 1}_item': (f'bindings_position_{row}', 'POSITION')
                      for row in range(rows)})
    # FUNCTION's record also stands for the choices every control offers.
    if rows or contract:
        names[f'{LIST}page_row0_item'] = ('bindings_action_row', 'FUNCTION')
    missing = names.keys() - records - {HEADING}
    if missing or HEADING not in symbols:
        raise ValueError('The controls\' rows reserve fewer records than the body has controls: '
                         + ', '.join(sorted(missing)))
    unused = records - names.keys()
    if not rows:
        unused = unused | {f'{LIST}page_row0_item'} & records
    return ControlRows(callback, tuple(controls), names, frozenset(unused))


def publish_names(rows, symbols, constants):
    """Give each control's row its name in the menu manifest: guides and documentation know the rows by control."""
    for record, (name, _) in (rows.names if rows else {}).items():
        symbols[name] = symbols[record]
        if (kind := constants.get('FM_menu_kind_' + record)) is not None:
            constants['FM_menu_kind_' + name] = kind


def choice_counts(inventory, rows, functions, values):
    """{record address: how many choices it lists}: every row that binds a
    function lists `functions`, and a position the values a function can have."""
    counts = {}
    for record, (name, _) in rows.names.items():
        address = inventory.symbols[record]
        if not inventory.items[address]['choice_capacity']:
            continue
        counts[address] = values if name.startswith('bindings_position_') else functions
    return counts
