"""Append contract for one located stock menu list, from the selected body's facts.

Bindings name a menu_tree role; the generated header gives that body's stock
node, tables, row count and the first key above every stock key.
"""
from hashlib import sha256
from pathlib import Path
import sys

from decomp.mods.lib.resources.stock_choice_inputs import StockInputError

APPEND_CAPACITY = 32
# Reviewed bodies whose UI_MENU_KIND names have no SETUP_BUTTON_SETTING, so no
# BUTTON/DIAL root exists; button bindings join SET-UP (X30 root 65, X100T
# root 66). A merely missing role on any other body still refuses.
SETUP_BUTTON_BODIES = frozenset({'x30-103', 'x100t-111'})


def buttons_in_setup(firmware):
    return firmware.firmware_id in SETUP_BUTTON_BODIES


# A body whose stock menu has no SAVE DATA SET-UP root keeps the same rows on
# SET-UP. That page already hosts other anchors (HDMI OUTPUT on X100T 1.11), so
# the save-data rows take a later key range in the one SET-UP binding.
REUSED_PAGE_KEY_STEP = 0x800

# Node kinds the stock cursor treats as a plain row list, by processor
# generation. The cursor's selection handler steps into a level by itself for
# other kinds (X70 5 and 7). X-Processor 5 is X-H2S 7.30, the one body of that
# generation whose stock node compiles as x70_menu_types.h: the handler at
# 0x2d1c850 special-cases kinds 4 and 0xf only, and BUTTON/DIAL (182) and SAVE
# DATA (184) are kind 10. Camera reads in a normal-mode menu show the cursor row
# count equal to their child rows (19, 8) and DOWN moving the row 0 -> 1, as on
# the kind-0 SET UP list (119). X-Processor 4 is X-T30 2.01: the SET-UP section
# list (0x13930b4) is kind 0 and BUTTON/DIAL (0x137e39c, 16 rows) is kind 4.
# The dispatcher 0x1b06324 reads type_code as the +2 byte and passes it to
# 0x1b05fec, which special-cases only kinds 6 and 10; kind 4 takes the same
# generic path as kind 0, and the cursor walk 0x1b05b84 reads no kind at all.
PLAIN_LIST_KINDS = {
    'exr2': frozenset({0}),
    'xp4': frozenset({0, 4}),
    'xp5': frozenset({0, 10}),
}


def plain_list_kinds(firmware):
    """The plain-list node kinds of the target's processor generation."""
    from decomp.tools import mod
    generation = mod._catalog_soc_id(firmware.firmware_id)
    if generation not in PLAIN_LIST_KINDS:
        raise StockInputError(f'{firmware.firmware_id}: no checked plain menu list kinds for {generation}')
    return PLAIN_LIST_KINDS[generation]


def _stock_rows(firmware, children, descriptor):
    """(key, child) rows of one located list, read from ROM to its terminator.
    The child pointer follows the key at the located pointer width."""
    child_bytes, end_key = descriptor['child_bytes'], descriptor['end_key']
    width = descriptor.get('pointer_bytes', 4)
    rows = []
    for index in range(256):
        key = firmware.word(children + index * child_bytes)
        child = int.from_bytes(firmware.read(children + index * child_bytes + width, width), 'little')
        if key == end_key:
            return rows
        rows.append((key, child))
    raise StockInputError('Located menu list has no terminator')


def contract(firmware, role, label, *, fallback=False):
    tree = firmware.fact('menu_tree')
    if tree['descriptor']['end_key'] != 0x7ffffffe:
        raise StockInputError(f'{label} menu terminator differs from compiled menu ABI')
    roles = tree.get('roles')
    if roles is None:
        raise StockInputError(f'{label} menu tree has no located roles')
    root = roles.get(role)
    descriptor = tree['descriptor']
    if root is not None:
        if descriptor.get('pointer_bytes') == 8:
            roots = firmware.graph.roots
            located = tree['nodes'].get(f'{roots[root]:#x}' if 0 <= root < len(roots) and roots[root] else '')
            if located is None:
                raise StockInputError(f'{label} menu role names no registry node')
        else:
            located = tree['nodes'][str(root)]
        pointer = located['address']
    elif fallback and role == 'button_dial' and 'setup' in roles:
        # Bodies without a BUTTON/DIAL root (X30) keep that list inside SET-UP:
        # the row whose node's every non-terminator child points to one same
        # node (the per-button assignment list).
        setup = tree['nodes'][str(roles['setup'])]
        pointer = None
        for _, child in _stock_rows(firmware, setup['children'], descriptor):
            if not child:
                continue
            children = firmware.native_node(child)[6]
            if not children:
                continue
            rows = _stock_rows(firmware, children, descriptor)
            targets = {target for _, target in rows}
            if len(rows) >= 2 and len(targets) == 1 and all(target for _, target in rows):
                if pointer is not None:
                    raise StockInputError(f'{label} menu role is ambiguous inside SET-UP')
                pointer = child
        if pointer is None:
            raise StockInputError(f'{label} menu role unavailable')
    else:
        raise StockInputError(f'{label} menu role unavailable')
    node = firmware.native_node(pointer)
    located_rows = None
    if root is not None:
        # graph verifies the located node, child and record hashes against ROM.
        try:
            graph = firmware.graph
        except (StockInputError, ValueError, KeyError) as error:
            # Bodies whose packed node fields the viewer's MenuLayout refuses
            # (X-T30 type_code at +2) cannot build that graph yet. The located
            # fact carries the same hashes; verify them directly instead of
            # the graph walk, but only for an array tree publishing no
            # menu_roots fact. Every other graph refusal (keyed layout, a
            # menu_roots unit mismatch, bad root tables) keeps propagating.
            if (tree.get('roots_layout') != 'array'
                    or firmware.optional_fact('menu_roots') is not None):
                raise
            if (firmware.word(tree['roots_address'] + root * 4) != pointer
                    or node[0] != located.get('node_index')):
                raise StockInputError(f'{label} menu root differs from located node') from error
            for address, size, expected in (
                    (pointer, descriptor['size'], located.get('node_sha256')),
                    (located['children'], (located['row_count'] + 1) * descriptor['child_bytes'],
                     located.get('children_sha256')),
                    (located['records'], located['row_count'] * descriptor['record_bytes'],
                     located.get('records_sha256'))):
                if not expected or sha256(firmware.read(address, size)).hexdigest() != expected:
                    raise StockInputError(f'{label} menu tables differ from located list') from error
            located_rows = _stock_rows(firmware, node[6], descriptor)
            if (not located_rows or len(located_rows) != located['row_count']
                    or node[1] not in plain_list_kinds(firmware)
                    or node[6:8] != (located['children'], located['records'])):
                raise StockInputError(f'{label} menu tables differ from located list') from error
        else:
            if pointer != graph.roots[root] or node[0] != located.get('node_index'):
                raise StockInputError(f'{label} menu root differs from located node')
            graph_rows = graph.nodes[pointer]['rows']
            if (not graph_rows or len(graph_rows) != located['row_count']
                    or node[1] not in plain_list_kinds(firmware)
                    or node[6:8] != (located['children'], located['records'])):
                raise StockInputError(f'{label} menu tables differ from located list')
    rows = located_rows if located_rows is not None else _stock_rows(firmware, node[6], descriptor)
    if not rows:
        raise StockInputError(f'{label} menu has no rows')
    keys = [key for key, _ in rows]
    if len(set(keys)) != len(keys) or any(not 0 <= key < 0x7ffffffe for key in keys):
        raise StockInputError(f'{label} menu keys are ambiguous')
    modes = firmware.fact('ui_modes')
    if any(type(modes.get(name)) is not int or not 0 <= modes[name] < 32
           for name in ('rec', 'setup_rec')):
        raise StockInputError(f'{label} menu input modes unavailable')
    if max(keys) + APPEND_CAPACITY >= tree['descriptor']['end_key']:
        raise StockInputError(f'{label} menu has no append key range')
    return dict(NODE=pointer, CHILDREN=node[6], RECORDS=node[7], STOCK_ROWS=len(rows),
                FIRST_KEY=max(keys) + 1, CAPACITY=APPEND_CAPACITY,
                # The X-T30 descriptor omits the offsets; they are the
                # item_array/handlers_pointer fields of the same descriptor.
                CHILDREN_OFFSET=descriptor.get('children_offset', descriptor['fields']['item_array']),
                RECORDS_OFFSET=descriptor.get('records_offset', descriptor['fields']['handlers_pointer']),
                UI_MODES=(1 << modes['rec']) | (1 << modes['setup_rec']))


def save_data(firmware):
    """The list that carries SAVE DATA rows, and the symbol lib/menu binds.

    X100T 1.11 has no SAVE DATA SET-UP root: SET-UP lists FORMAT and the other
    card settings directly. A body whose target compiles lib/menu-setup reuses
    that binding, as X30's BUTTON/DIAL rows do; everyone else appends to the
    located SAVE DATA SET-UP page.
    """
    tree = firmware.fact('menu_tree')
    roles = tree.get('roles')
    if roles is None:
        raise StockInputError('SAVE DATA SET-UP menu tree has no located roles')
    root = roles.get('save_data')
    located = tree['descriptor'].get('pointer_bytes') != 8 and str(root) in tree['nodes']
    if root is not None and (located or tree['descriptor'].get('pointer_bytes') == 8):
        return contract(firmware, 'save_data', 'SAVE DATA SET-UP'), 'ui_save_data_menu_node', False
    target_libs = firmware.json('decomp/mods/lib/menu-save-data/lib.json').get('target_libs', {})
    if 'menu-setup' not in target_libs.get(firmware.firmware_id, []):
        raise StockInputError('SAVE DATA SET-UP menu role unavailable')
    value = contract(firmware, 'setup', 'SET-UP')
    if firmware.symbol('ui_setup_menu_node') != value['NODE']:
        raise StockInputError('SET-UP menu symbol differs from the located list')
    value['FIRST_KEY'] += REUSED_PAGE_KEY_STEP
    if value['FIRST_KEY'] + APPEND_CAPACITY >= tree['descriptor']['end_key']:
        raise StockInputError('SET-UP menu has no reused append key range')
    return value, 'ui_setup_menu_node', True


def header(name, prefix, constants):
    guard = f'FUJIMOD_{name.upper()}_TARGET_H'
    return ('/* Generated from the selected firmware menu_tree and ui_modes facts. */\n'
            f'#ifndef {guard}\n#define {guard}\n'
            + ''.join(f'#define {prefix}_{key} {value:#x}u\n' for key, value in constants.items())
            + '#endif\n')
