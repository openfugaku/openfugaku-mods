#!/usr/bin/env python3
"""Write fm_menu_abi.h, the EXR II stock menu node and cursor ABI that
x70_menu_types.h compiles, from the selected body's located facts.

The node comes from the `menu_tree` descriptor: the five leading words keep
their X70 offsets, the parent, children and records pointers and the value
halfword follow at the located parent offset, and the words between are
padding. The cursor comes from `mod_layouts.MENU_CURSOR_CLASSIFIER`: the
status words end where the backup position before the saved keys starts, the
saved keys cover SAVED_COUNT roots, the position history fills the space up
to the depth word, and the active word follows. A body whose menu event codes
differ from X70's maps them in target-facts/<firmware>.json. A missing or unsupported fact
is a target-input refusal that names it.

Run by the build as `generate.py --out OUT --target TARGET --inputs RECEIPT`
(decomp/tools/modassets.py, "generate").
"""
from hashlib import sha256
import json
from pathlib import Path

from tools import stock_facts
from tools import firmware_registry as registry
from decomp.mods.lib.resources.stock_choice_inputs import StockInputError, run_generator

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[5]

OUTPUT = 'fm_menu_abi.h'
# Stock's check box artwork: ICO_CHECK and ICO_UNCHECK. The X70's resource IDs
# are 0x3c5 and 0x665; the X100T's name lookup compares 0xff0002d1 (cmp at
# 0x008ee894) and 0xff000b9f (0x008fb8b8).
CHECK_ICONS = {'x100t-111': (0x2d1, 0xb9f)}
X70_CHECK_ICONS = (0x3c5, 0x665)
# x70_menu_types.h's node: five words, then parent_14, children_18, records_1c
# (pointers) and value_20 (a halfword padded to a word).
LEADING = dict(menu_id=0x00, type_code=0x04, setting_id=0x08, rows_per_page=0x0c, flags_word=0x10)
X70_PARENT = 0x14
END_KEY = 0x7ffffffe  # X70_MENU_CHILD_END_KEY, INT_MAX - 1
# x70_menu_types.h's cursor: status_20 starts at +0x20, a 16-byte backup
# position precedes the saved keys, 16-byte history positions, then the
# depth and value_1364 words.
STATUS = 0x20
POSITION = 0x10
CURSOR = ('NODE_OFFSET', 'START_OFFSET', 'SAVED_OFFSET', 'SAVED_STRIDE', 'SAVED_COUNT',
          'DEPTH_OFFSET', 'ACTIVE_OFFSET')


def node_abi(descriptor):
    """{parent, size, record_words}: the checked ILP32 node layout."""
    if not isinstance(descriptor, dict):
        raise StockInputError('menu_tree lacks a node descriptor')
    fields = descriptor.get('fields')
    if not isinstance(fields, dict) or any(type(v) is not int for v in fields.values()):
        raise StockInputError('menu_tree descriptor lacks its node fields')
    if descriptor.get('pointer_bytes', 4) != 4:
        raise StockInputError('menu_tree descriptor is not an ILP32 node')
    if any(width != 4 for width in descriptor.get('field_bytes', {}).values()):
        raise StockInputError('menu_tree descriptor packs a node field narrower than a word')
    if any(fields.get(name) != offset for name, offset in LEADING.items()):
        raise StockInputError('menu_tree node does not lead with the five X70 words')
    parent = fields.get('parent_pointer')
    if type(parent) is not int or parent < X70_PARENT or (parent - X70_PARENT) % 4:
        raise StockInputError('menu_tree node parent is not a word after the leading words')
    if (fields.get('item_array') != parent + 4 or fields.get('handlers_pointer') != parent + 8
            or descriptor.get('children_offset', parent + 4) != parent + 4
            or descriptor.get('records_offset', parent + 8) != parent + 8):
        raise StockInputError('menu_tree node children and records do not follow its parent')
    if descriptor.get('size') != parent + 16:
        raise StockInputError('menu_tree node does not end with the value word after its records')
    if descriptor.get('child_bytes') != 8 or descriptor.get('end_key') != END_KEY:
        raise StockInputError('menu_tree child rows are not key/node pairs ending at INT_MAX - 1')
    record = descriptor.get('record_bytes')
    if type(record) is not int or record <= 0 or record % 4:
        raise StockInputError('menu_tree records are not whole words')
    return dict(parent=parent, size=parent + 16, record_words=record // 4)


def cursor_abi(layout):
    """{status, roots, history, padding, active}: the checked cursor layout."""
    if not isinstance(layout, dict) or layout.get('status') != 'reviewed':
        raise StockInputError('no reviewed mod_layouts.MENU_CURSOR_CLASSIFIER fact')
    constants = layout.get('constants')
    if not isinstance(constants, dict) or any(type(constants.get(n)) is not int for n in CURSOR):
        raise StockInputError('mod_layouts.MENU_CURSOR_CLASSIFIER lacks a cursor offset')
    c = constants
    if c['NODE_OFFSET'] != 0 or c['START_OFFSET'] != 8 or c['SAVED_STRIDE'] != 4:
        raise StockInputError('menu cursor node, start or saved-key stride differs from x70_menu_types.h')
    status = c['SAVED_OFFSET'] - POSITION - STATUS
    if status < 0 or status % 4:
        raise StockInputError('menu cursor saved keys do not follow whole status words')
    history = c['DEPTH_OFFSET'] - (c['SAVED_OFFSET'] + 4 * c['SAVED_COUNT'])
    if c['SAVED_COUNT'] <= 0 or history <= 0 or history % POSITION:
        raise StockInputError('menu cursor depth does not follow whole history positions')
    padding = c['ACTIVE_OFFSET'] - (c['DEPTH_OFFSET'] + 8)
    if padding < 0 or padding % 4:
        raise StockInputError('menu cursor active word does not follow its depth')
    return dict(status=status // 4, roots=c['SAVED_COUNT'], history=history // POSITION,
                padding=c['DEPTH_OFFSET'] + 8, padding_words=padding // 4, active=c['ACTIVE_OFFSET'])


def code_macro(codes):
    """X70_MENU_CODE for an event code map; refuses a code the map lacks."""
    identity = codes.get('identity_through') if isinstance(codes, dict) else None
    ranges = codes.get('ranges') if isinstance(codes, dict) else None
    if type(identity) is not int or identity < 0 or not isinstance(ranges, list):
        raise StockInputError('menu_event_codes lacks identity_through or ranges')
    last = identity
    for item in ranges:
        if (not isinstance(item, dict) or not all(type(item.get(k)) is int for k in ('first', 'last', 'shift'))
                or item['first'] <= last or item['last'] < item['first']
                or item['first'] + item['shift'] <= 0):
            raise StockInputError('menu_event_codes ranges must ascend above identity_through')
        last = item['last']
    if not ranges:
        return '#define X70_MENU_CODE(code) (code)'
    value = '(code)'
    for item in ranges:
        value = f'((code) >= {item["first"]:#x} ? (code) - {-item["shift"]} : {value})' \
            if item['shift'] < 0 else f'((code) >= {item["first"]:#x} ? (code) + {item["shift"]} : {value})'
    valid = ' || '.join([f'(code) <= {identity:#x}'] + [
        f'((code) >= {item["first"]:#x} && (code) <= {item["last"]:#x})' for item in ranges])
    return ('#define X70_MENU_CODE(code) \\\n'
            f'    ({value} \\\n'
            f'     + 0 * sizeof(char[({valid}) ? 1 : -1]))')


def header(firmware_id, descriptor, layout, codes=None):
    node, cursor = node_abi(descriptor), cursor_abi(layout)
    check, uncheck = CHECK_ICONS.get(firmware_id, X70_CHECK_ICONS)
    shift = node['parent'] - X70_PARENT
    node_padding = ' '.join(f'int unknown_{X70_PARENT + 4 * n:x};' for n in range(shift // 4))
    cursor_padding = ' '.join(f'int unknown_{cursor["padding"] + 4 * n:x};'
                              for n in range(cursor['padding_words']))
    lines = [
        f'/* Generated by generate.py for {firmware_id} from its menu_tree descriptor and',
        ' * mod_layouts.MENU_CURSOR_CLASSIFIER facts. */',
        '#ifndef X70_MENU_ABI_H', '#define X70_MENU_ABI_H', '',
        *([code_macro(codes)] if codes is not None else []),
        '#include "fm_menu_abi_codes.h"', '',
        '#define X70_MENU_POINTER_BYTES 4',
        f'#define X70_MENU_NODE_TARGET_FIELDS {node_padding}'.rstrip(),
        f'#define X70_MENU_NODE_BYTES {node["size"]:#x}',
        f'#define X70_MENU_RECORD_WORDS {node["record_words"]}',
        f'#define X70_MENU_CURSOR_STATUS_WORDS {cursor["status"]}',
        f'#define X70_MENU_CURSOR_ROOTS {cursor["roots"]}',
        f'#define X70_MENU_CURSOR_HISTORY {cursor["history"]}',
        f'#define X70_MENU_CURSOR_TARGET_FIELDS {cursor_padding}'.rstrip(),
        f'#define X70_MENU_CURSOR_ACTIVE {cursor["active"]:#x}',
        f'#define X70_MENU_CHECK_ICON {check:#x}u',
        f'#define X70_MENU_UNCHECK_ICON {uncheck:#x}u', '',
        '/* A stock node word named by its X70 field offset (parent_14 or later). */',
    ]
    if shift:
        lines += [
            '#define X70_MENU_NODE_WORD(node, offset, value, expected, phase) \\',
            f'    _Static_assert((offset) >= 0x14 && (offset) <= 0x20, "{firmware_id} node word offset"); \\',
            f'    FM_HOOK_WORD_AT((unsigned int)&node + offset, (unsigned int)&node + offset + {shift}, \\',
            '                     value, expected, phase)',
        ]
    else:
        lines += [
            '#define X70_MENU_NODE_WORD(node, offset, value, expected, phase) \\',
            '    FM_HOOK_WORD((unsigned int)&node + offset, value, expected, phase)',
        ]
    lines += ['', '#endif']
    return '\n'.join(lines) + '\n'


def facts(firmware_id, inputs=None):
    """(menu_tree descriptor, MENU_CURSOR_CLASSIFIER layout) of one firmware."""
    entry = registry.load(firmware_id)
    path = stock_facts.firmware_file(entry, 'facts.json')
    if not path.is_file():
        raise StockInputError(f'{firmware_id}: no facts document')
    data = path.read_bytes()
    if inputs is not None:
        inputs[str(path.relative_to(ROOT))] = sha256(data).hexdigest()
    document = json.loads(data)
    if (document.get('firmware_id') != firmware_id
            or document.get('firmware_sha256') != entry['source']['sha256']):
        raise StockInputError(f'{firmware_id}: stock inputs fact identity differs')
    found = document.get('facts') if isinstance(document.get('facts'), dict) else {}

    def value(name):
        item = found.get(name)
        if not isinstance(item, dict) or item.get('value') is None or not item.get('locator'):
            raise StockInputError(f'{firmware_id}: no {name} fact')
        return item['value']

    tree = value('menu_tree')
    layouts = value('mod_layouts')
    fields = layouts.get('fields') if isinstance(layouts, dict) else None
    return (tree.get('descriptor') if isinstance(tree, dict) else None,
            fields.get('MENU_CURSOR_CLASSIFIER') if isinstance(fields, dict) else None)


def event_codes(firmware_id, inputs=None):
    """The body's menu_event_codes map, or None where the X70 codes hold."""
    path = HERE / 'target-facts' / f'{firmware_id}.json'
    if not path.is_file():
        return None
    data = path.read_bytes()
    if inputs is not None:
        inputs[str(path.relative_to(ROOT))] = sha256(data).hexdigest()
    document = json.loads(data)
    if document.get('firmware_id') != firmware_id:
        raise StockInputError(f'{firmware_id}: menu ABI target facts identity differs')
    item = document.get('facts', {}).get('menu_event_codes')
    if not isinstance(item, dict) or item.get('value') is None:
        raise StockInputError(f'{firmware_id}: no menu_event_codes fact')
    return item['value']


def generate(out, firmware_id):
    inputs = {}
    descriptor, layout = facts(firmware_id, inputs)
    codes = event_codes(firmware_id, inputs)
    try:
        text = header(firmware_id, descriptor, layout, codes)
    except StockInputError as error:
        raise StockInputError(f'{firmware_id}: {error}') from None
    out.mkdir(parents=True, exist_ok=True)
    (out / OUTPUT).write_text(text)
    return inputs


if __name__ == '__main__':
    run_generator(generate)
