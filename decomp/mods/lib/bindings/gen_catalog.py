#!/usr/bin/env python3
"""Generate lib/bindings' control and stock action tables from the catalog.

Reads the selected firmware control-mod.generated.json and control-observations.generated.json (discovery plus emulator
observations), stock_actions.def and the firmware's menu tree, and writes
bindings_catalog.h/.c:

- each bindable control: its kind, its notch keys (position) or step keys
  (turning), and for a position control the profile code its stock action
  writes at each notch, which places the virtual notch;
- each stock action, in the order of the saved binding names (after
  "stock"): its stock setting for virtual-dial reads. Choice ordering, values and
  special apply semantics belong to resources/qfn-stock.

Run as `python3 gen_catalog.py --out DIR` from this directory (assets.json).
"""
import argparse
from hashlib import sha256
import json
from pathlib import Path
import re
import struct

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[3]

ORDERINGS = ('DIRECTIONAL', 'CYCLIC')
CONTROL_LABELS = {
    'exposure_compensation_dial': 'EV DIAL', 'command_control': 'COMMAND CONTROL', 'control_ring': 'CONTROL RING',
    'auto_mode_selector_lever': 'AUTO LEVER', 'shutter_speed_dial': 'SHUTTER DIAL',
    'aperture_ring': 'APERTURE RING', 'focus_mode_selector': 'FOCUS MODE SELECTOR',
    'af_ae_lock_button': 'AE-L/AF-L', 'ae_lock_button': 'AE-L BUTTON', 'af_lock_button': 'AF-L BUTTON',
    'drive_button': 'DRIVE BUTTON', 'quick_menu_button': 'Q BUTTON', 'command_control_press': 'COMMAND PRESS',
    'fn1_button': 'Fn1', 'delete_button': 'DELETE BUTTON', 'selector_up_button': 'UP BUTTON', 'selector_right_button': 'RIGHT BUTTON',
    'selector_down_button': 'DOWN BUTTON', 'selector_left_button': 'LEFT BUTTON',
    'front_command_dial': 'FRONT COMMAND CONTROL', 'front_command_press': 'FRONT COMMAND PRESS',
    'iso_dial': 'ISO DIAL', 'drive_dial': 'DRIVE DIAL', 'metering_switch': 'METERING',
    'command_dial': 'COMMAND DIAL', 'command_dial_press': 'COMMAND DIAL PRESS',
    'mode_dial': 'MODE DIAL',
}

# A body whose stock BUTTON/DIAL SETTING list leaves a control label too
# little room before its value column. X-T10 1.31: the values start at LCD
# x 499 and FOCUS MODE SELECTOR spans LCD x 116..533 in the list font.
BODY_CONTROL_LABELS = {
    'xt10-131': {'focus_mode_selector': 'FOCUS SELECTOR'},
}


def binding_menu_rows(rows, capacity, firmware_id=None):
    """Every declared control gets the same curated ACTION picker."""
    from decomp.mods.lib.resources.stock_choice_inputs import StockInputError
    labels = {**CONTROL_LABELS, **BODY_CONTROL_LABELS.get(firmware_id, {})}
    result = []
    for row in rows:
        if row['id'] not in labels:
            raise StockInputError('Binding menu label unavailable: ' + row['id'])
        result.append((row, labels[row['id']]))
    if len(result) + 1 > capacity:
        raise StockInputError('Binding menu exceeds menu-buttons append capacity')
    return result


def position_defaults(actions, declarations):
    """Fixed default position rules per stock action (controls/DESIGN.md, UI):
    (mode, anchor, step, lo, hi, auto). Modes: 0 index order, 1 signed with
    0 on the middle notch, 2 upward from a base value."""
    declared = {}
    for kind, action, name in re.findall(r'^POSITION_(BASE|ZERO|AUTO)\(([A-Z][A-Z0-9_]*), "([^"]*)"\)',
                                         declarations, re.M):
        declared[(action.lower(), kind)] = name
    vocabulary = {action['id'].upper() for action in actions}
    unknown = {action.upper() for action, _ in declared} - vocabulary
    if unknown:
        raise ValueError('position_defaults.def names unknown actions: ' + ', '.join(sorted(unknown)))
    # Actions this firmware lacks have no defaults to declare.
    known = {action['id'] for action in actions}
    declared = {key: name for key, name in declared.items() if key[0] in known}
    result = {}
    for action in actions:
        values = action['values']
        names = [value['name'] for value in values]
        numbers = [value['number'] for value in values]

        def index_of(kind):
            name = declared.get((action['id'], kind))
            if name is None:
                return None
            # A firmware whose catalog lacks the declared value keeps index order.
            return names.index(name) if name in names else None
        auto = index_of('AUTO')
        auto = 0xff if auto is None else auto
        if len(values) > 0xfe:
            raise ValueError(action['id'] + ': too many values for position defaults')
        base, zero = index_of('BASE'), index_of('ZERO')
        if zero is None and action['ordering'] == 'DIRECTIONAL' and all(type(n) in (int, float) for n in numbers) \
                and min(numbers) < 0 < max(numbers) and numbers.count(0) == 1:
            zero = numbers.index(0)
        anchor = zero if zero is not None else base
        if anchor is None:
            continue
        lo = hi = anchor
        def plain(i):
            return i != auto and type(numbers[i]) in (int, float) and numbers[i] != 65535
        while lo > 0 and plain(lo - 1): lo -= 1
        while hi < len(values) - 1 and plain(hi + 1): hi += 1
        neighbor = anchor + 1 if anchor < hi else anchor - 1
        ascending = (numbers[neighbor] > numbers[anchor]) == (neighbor > anchor)
        result[action['id']] = (1 if zero is not None else 2, anchor, 1 if ascending else -1, lo, hi, auto)
    for (action, kind), name in declared.items():
        values = next(a['values'] for a in actions if a['id'] == action)
        if kind == 'AUTO' and action not in result and name in [v['name'] for v in values]:
            result[action] = (0, 0, 1, 0, len(values) - 1, [v['name'] for v in values].index(name))
    return result


def auto_lever_defaults(actions, declarations):
    """Resolve the declared pair against the native action catalog."""
    available = {action['id'].upper(): {value['name'] for value in action['values']}
                 for action in actions}
    pairs = {}
    for line in declarations.splitlines():
        if not line.startswith('POSITION_LEVER_PAIR'):
            continue
        match = re.fullmatch(r'POSITION_LEVER_PAIR\(([A-Z][A-Z0-9_]*), "([^"]+)", "([^"]+)"\)', line)
        if match is None:
            raise ValueError('Invalid Auto lever position pair: ' + line)
        action, auto, manual = match.groups()
        if action in pairs or auto == manual or not {auto, manual} <= available.get(action, set()):
            raise ValueError('Auto lever position pair must name two distinct native choices: ' + line)
        pairs[action] = (auto, manual)
    return pairs


def binding_position_count(rows):
    """Declare the complete notch range of the selected physical controls."""
    return max((len(row['keys']) for row in rows if row['kind']=='position'),default=0)


def control_companions(rows, names):
    """Locate native reports that accompany a control's directional keys."""
    companions = []
    for index, row in enumerate(rows):
        if row['id'] != 'control_ring':
            continue
        matching = [(key, name) for key, name in names.items()
                    if name.startswith('KEY_CTRLRING_')]
        if sum(name == 'KEY_CTRLRING_MF' for _, name in matching) != 1:
            raise ValueError('Control ring requires one located KEY_CTRLRING_MF companion')
        for key, _ in sorted(matching):
            if type(key) is not int or not 0 < key <= 0xffff:
                raise ValueError('Control companion key is outside the 16-bit event range')
            if key not in (row['decrease'], row['increase']):
                companions.append((key, index))
    return companions


def stock_actions(firmware_id):
    from decomp.mods.lib.resources.stock_choices import curated
    return curated(firmware_id)


def menu_values(firmware, setting):
    for pointer in firmware.graph.roots:
        if not pointer:continue
        node=firmware.native_node(pointer)
        if node[2]==setting:return [key for key,_,_ in stock_rows(firmware,node)]
    return None


def stock_node(firmware, setting, *, kind=None):
    """Select the requested native occurrence, not whichever root comes first."""
    from decomp.mods.lib.resources.stock_choice_inputs import StockInputError
    candidates=[]
    for pointer in firmware.graph.roots:
        if pointer:
            node=firmware.native_node(pointer)
            if node[2]==setting and (kind is None or node[1]==kind):
                candidates.append((pointer,node))
    if kind is None and candidates:return candidates[0]
    if len(candidates)!=1:
        raise StockInputError(f'No unique native kind {kind} node for setting {setting:#x}')
    return candidates[0]


def stock_rows(firmware, node):
    from decomp.mods.lib.resources.stock_choice_inputs import StockInputError
    end=firmware.fact('menu_tree')['descriptor']['end_key']
    rows=[]
    for index in range(1025):
        key,child=struct.unpack('<2I',firmware.read(node[6]+index*8,8))
        if (key,child)==(end,0):return rows
        if index==1024:raise StockInputError('Unbounded native binding rows')
        rows.append((key,child,struct.unpack('<8I',firmware.read(node[7]+index*32,32))))
    raise StockInputError('Unterminated native binding rows')


def exposure_icon():
    """EXPOSURE COMP.'s icon, drawn in icons/exposure_compensation.svg."""
    from tools.gvff_from_svg import compile_svg
    vector = compile_svg(Path(__file__).resolve().parent / 'icons/exposure_compensation.svg')
    width, height = (int(value) for value in vector.size)
    data = ','.join(str(value) for value in vector.serialize())
    return ['#include "x70_bitmaps.h"',
            'static const unsigned char exposure_icon_gvff[] __attribute__((aligned(4))) = {%s};' % data,
            'X70_BITMAP_RESOURCE(bindings_ring_exposure_icon) = {X70_BITMAP_RESOURCE_MAGIC, %d, %d, '
            'exposure_icon_gvff, sizeof exposure_icon_gvff};' % (width, height)]


def ring_menu_list(firmware, setting):
    """The CONTROL RING SETTING list a menu row opens: (pointer, node, row key).

    lib/bindings extends this occurrence (SHOOTING MENU > CONTROL RING
    SETTING). X70 opens its CTLRING_SET list there; X30's CTLRING_SET is a
    parentless popup of its control ring options button, and its SHOOTING
    MENU row opens a separate kind-0 list (REC_EXFUNC_CTLRING) of the same
    setting."""
    from decomp.mods.lib.resources.stock_choice_inputs import StockInputError
    reached = []
    for pointer in firmware.graph.roots:
        node = firmware.native_node(pointer) if pointer else None
        if node and node[2] == setting and node[5]:
            keys = [key for key, child, _ in stock_rows(firmware, firmware.native_node(node[5])) if child == pointer]
            if len(keys) == 1:
                reached.append((pointer, node, keys[0]))
    if len(reached) != 1:
        raise StockInputError(f'No unique menu row opens setting {setting:#x}')
    return reached[0]


def notch_codes(control, setting_name):
    """Profile code the control's stock action writes at each notch, in notch
    order. (Stock passes a dial's value to ui_apply_setting outside its
    arguments, so the profile write is the observable code.)"""
    notches = control.get('observed', {}).get('notches', {})
    codes = []
    for notch in control['notches']:
        value = notches.get(notch['name'], {}).get('written', {}).get(setting_name)
        if value is None:
            return None
        codes.append(value)
    return codes



def key_bindings(source=None):
    """The KEY_BINDING rows of key_bindings.def: (control id, label), in order."""
    from decomp.mods.lib.resources.stock_choice_inputs import StockInputError
    text = re.sub(r'/\*.*?\*/', '', (source or HERE / 'key_bindings.def').read_text(), flags=re.S)
    rows = []
    for line in filter(None, (line.strip() for line in text.splitlines())):
        match = re.fullmatch(r'KEY_BINDING\(([A-Z][A-Z0-9_]*), ("[^"\n]+")\)', line)
        if match is None:
            raise StockInputError('Malformed key binding: ' + line)
        control = match[1].lower()
        if control in (row[0] for row in rows):
            raise StockInputError('Duplicate key binding: ' + control)
        rows.append((control, json.loads(match[2])))
    return rows


def offered_keys(rows, stock_functions=()):
    """The KEY_BINDING rows a body offers: (control id, label) for each of its
    buttons whose function stock's own Fn list lacks (`stock_functions` names
    the ones it has, by control id)."""
    buttons = {row['id'] for row in rows if row['kind'] == 'button'}
    return [(control, label) for control, label in key_bindings()
            if control in buttons and control not in stock_functions]


def key_choices(rows, menu_rows=None, stock_functions=()):
    """(button row id, key control id) for each key binding a button row offers:
    every other button of the body offered_keys lists, in its order. `menu_rows`
    are the rows its menu shows, when they are not all of its controls."""
    return [(row['id'], control) for row in (rows if menu_rows is None else menu_rows) if row['kind'] == 'button'
            for control, _ in offered_keys(rows, stock_functions) if control != row['id']]


def key_binding_macros(rows, menu_rows, stock_functions=()):
    """The catalog header's key binding lists, for a body's controls and its menu rows."""
    return ['/* The buttons another button can act as: (binding, control, caption). */',
            '#define FUJIMOD_KEY_BINDINGS(X) ' + ' '.join(
                'X(AS_%s, %s, %s)' % (control.upper(), control.upper(), json.dumps(label))
                for control, label in offered_keys(rows, stock_functions)),
            "/* Each button row's key binding choices, for the walkthrough tools. */",
            '#define FUJIMOD_KEY_CHOICES(X) ' + ' '.join(
                'X(%s, AS_%s)' % (row.upper(), control.upper())
                for row, control in key_choices(rows, menu_rows, stock_functions))]


def generate(out, firmware_id, action_catalog=None):
    from decomp.mods.lib.resources.stock_choices import inputs
    from decomp.mods.lib.resources.stock_choice_inputs import StockInputError
    firmware=inputs(firmware_id)
    if firmware.target.get('backend')=='xpp':
        from decomp.mods.lib.bindings.xpp.catalog import generate as generate_xpp
        if action_catalog is None:
            raise StockInputError('XPP binding generation requires the selected action catalog')
        return generate_xpp(out, firmware, action_catalog)
    from decomp.mods.lib.menu_buttons import menu_buttons
    button_menu = menu_buttons.contract(firmware)
    button_source = HERE.parent / 'menu-buttons/menu_buttons.py'
    firmware.inputs[str(button_source.relative_to(ROOT))] = sha256(button_source.read_bytes()).hexdigest()
    defaults_source = HERE / 'position_defaults.def'
    declarations = defaults_source.read_text()
    firmware.inputs[str(defaults_source.relative_to(ROOT))] = sha256(defaults_source.read_bytes()).hexdigest()
    keys_source = HERE / 'key_bindings.def'
    firmware.inputs[str(keys_source.relative_to(ROOT))] = sha256(keys_source.read_bytes()).hexdigest()
    catalog=firmware.controls()
    profile=firmware.profile
    setting_names=firmware.setting_names
    setting_ids = {name: setting for setting, name in setting_names.items()}
    controls = {control['id']: control for control in catalog['controls']}
    from tools.bringup.control_mod import documents
    public_controls = list(documents(firmware_id, firmware.json)[0]['controls'])

    actions = stock_actions(firmware_id)
    for action in actions:
        if action['ordering'] not in ORDERINGS:
            raise SystemExit(f'{action["id"]}: unknown ordering {action["ordering"]}')
        action['setting'] = setting_ids[action['setting_name']]

    rows = []
    for identifier in profile['binding_controls']:
        if identifier not in controls:raise StockInputError(f'{firmware_id}: binding control unavailable: {identifier}')
        control = controls[identifier]
        if not control['bindable']:
            raise SystemExit(f'{identifier} is not bindable')
        row = dict(id=identifier, kind=control['kind'])
        row['input'] = public_controls.index(identifier) if identifier in public_controls else 0xff
        if control['kind'] == 'position':
            row['keys'] = [notch['key'] for notch in control['notches']]
            applied = {setting for observation in control.get('observed', {}).get('notches', {}).values()
                       for setting in observation.get('applied', [])}
            stock = [(index, action) for index, action in enumerate(actions)
                     if action['setting_name'] in applied and notch_codes(control, action['setting_name'])]
            if identifier in ('shutter_speed_dial', 'aperture_ring', 'focus_mode_selector'):
                row['stock_action'] = -1
                row['virtual_source'] = {'shutter_speed_dial': 'SHUTTER', 'aperture_ring': 'APERTURE', 'focus_mode_selector': 'FOCUS'}[identifier]
                row['stock_codes'] = [notch.get('value', index) for index, notch in enumerate(control['notches'])]
                rows.append(row)
                continue
            if identifier == 'auto_mode_selector_lever':
                # Virtual manual position, independent of the drive mode.
                row['stock_action'], row['stock_codes'], row['virtual_source'] = -1, [1, 0], 'MANUAL'
                rows.append(row)
                continue
            if len(stock) != 1:
                raise StockInputError(f'{identifier}: stock action not observed for every notch')
            row['stock_action'], action = stock[0]
            if row['stock_action'] > 127:
                raise StockInputError(f'{identifier}: stock action index exceeds the compiled control ABI')
            row['stock_codes'] = notch_codes(control, action['setting_name'])
        elif control['kind'] == 'button':
            row['decrease'], row['increase'], row['stock_action'] = 0, control['key'], -1
        else:
            row['decrease'], row['increase'] = control['decrease']['key'], control['increase']['key']
            row['stock_action'] = -1
        rows.append(row)

    has_ring = any(row['id'] == 'control_ring' for row in rows)
    from decomp.mods.lib.resources.stock_choices import curated_names
    legacy_control_names = curated_names()['mod']
    companions = []
    if has_ring:
        companions = control_companions(rows, {r['event']: r['name'] for r in firmware.control_ids['native_key_names']['rows']})
    if has_ring:
        # The control ring's stock assignment list, extended with the actions it
        # lacks (EXPOSURE COMP.): an exact copy of the stock rows, then ours, from
        # an ISO template row with no icon and the mod label (DESIGN.md).
        ring_setting = setting_ids['UI_SETP_CTLRING_SET']
        ring_pointer, ring_node, parent_key = ring_menu_list(firmware, ring_setting)
        # The named stock symbol ui_control_ring_menu_node is the CTLRING_SET
        # (kind 8) list; a kind-0 menu list is patched at boot through its menu row.
        runtime_node = ring_node[1] == 0
        ring_rows = stock_rows(firmware, ring_node)
        if ring_node[1] not in (0, 8):
            raise StockInputError(f'Unsupported control ring list kind {ring_node[1]}')
        # Kind 8 rows: word 1 wheel text, word 3 caption. Kind 0 rows: word 1 caption.
        caption_word = 3 if ring_node[1] == 8 else 1
        ring_extra_key = max(key for key, _, _ in ring_rows) + 1
        template = next(words for key, _, words in ring_rows if key == 2)

    positions = binding_position_count(rows)
    header = ['/* Generated by gen_catalog.py for %s. */' % firmware_id,
              '#ifndef BINDINGS_CATALOG_H', '#define BINDINGS_CATALOG_H', '#include "fujimod_bindings.h"',
              '#define FUJIMOD_CONTROL_COUNT %d' % len(rows),
              '#define FUJIMOD_CONTROL_COMPANIONS %d' % len(companions),
              '#define FUJIMOD_STOCK_ACTION_COUNT %d' % len(actions),
              '#define FUJIMOD_BINDING_VALUE_CHOICES %d' % max(24, max(len(action['values']) for action in actions)),
              '#define FUJIMOD_BINDING_POSITION_COUNT %d' % positions,
              '#define FUJIMOD_BINDING_POSITION_ROWS(X) ' + ' '.join('X(%d);' % index for index in range(positions)),
              'enum { FUJIMOD_CONTROL_POSITION = 1, FUJIMOD_CONTROL_TURNING = 2, FUJIMOD_CONTROL_BUTTON = 3 };',
              'enum { FUJIMOD_VIRTUAL_PROFILE = 0, FUJIMOD_VIRTUAL_MANUAL = 1, FUJIMOD_VIRTUAL_SHUTTER = 2, FUJIMOD_VIRTUAL_APERTURE = 3, FUJIMOD_VIRTUAL_FOCUS = 4 };',
              'struct fujimod_control { unsigned char kind; signed char profile_action; unsigned char count, virtual_source;',
              '                         const unsigned short *keys; const int *stock_codes;',
              '                         unsigned short decrease, increase; };',
              'struct fujimod_control_companion { unsigned short key, control; };',
              'extern const struct fujimod_control_companion fujimod_control_companions[];',
              'extern const unsigned short fujimod_stock_settings[FUJIMOD_STOCK_ACTION_COUNT];',
              'extern const struct fujimod_control fujimod_controls[FUJIMOD_CONTROL_COUNT];',
              'extern const unsigned char fujimod_control_input[FUJIMOD_CONTROL_COUNT];',
              'extern const signed char fujimod_control_directions[FUJIMOD_CONTROL_COUNT];',
              'extern const char *const *const fujimod_control_positions[FUJIMOD_CONTROL_COUNT];',
              'extern const signed char fujimod_control_auto_positions[FUJIMOD_CONTROL_COUNT];',
              'enum { FUJIMOD_POSITION_INDEX = 0, FUJIMOD_POSITION_SIGNED = 1, FUJIMOD_POSITION_BASE = 2 };',
              '/* Default position rule for an action, indexed by fujimod_binding_t.',
              ' * auto_value is the AUTO value index plus one, zero for none. */',
              'struct fujimod_position_default { unsigned char mode, anchor, lo, hi, auto_value; signed char step; };',
              'extern const struct fujimod_position_default fujimod_position_defaults[FUJIMOD_BINDING_COUNT];']
    header.append('#define FUJIMOD_CURATED_MOD_ACTIONS(X) ' + ' '.join(
        'X(%s)' % name.upper() for name in legacy_control_names))
    header.append('#define FUJIMOD_HAS_CONTROL_RING %d' % has_ring)
    header.append('#define FUJIMOD_SHUTTER_STEP_SETTING %#x' % setting_ids['UI_SETP_SHUTTER_STEP'])
    header.append('#define FUJIMOD_APERTURE_SETTING %#x' % setting_ids['UI_SETP_FNUMBER'])
    header.append('#define FUJIMOD_BINDING_MENU_FIRST_KEY %d' % button_menu['FIRST_KEY'])
    menu_rows = binding_menu_rows(rows, button_menu['CAPACITY'], firmware_id)
    # No body of this generation declares a stock Fn function for these keys.
    header += key_binding_macros(rows, [row for row, _ in menu_rows])
    header.append('#define FUJIMOD_BINDING_MENU_ROWS(X) ' + ' '.join(
        'X(%s, %s, %d, %s, %s)' % (row['id'], row['id'].upper(), index + 1, json.dumps(label), row['kind'].upper())
        for index, (row, label) in enumerate(menu_rows)))
    for index, row in enumerate(rows):
        header.append('#define FUJIMOD_CONTROL_%s %d' % (row['id'].upper(), index))
    header += ['#define FUJIMOD_CONTROL_FIELDS(X) ' + ' '.join('X(%s, %s)' % (row['id'].upper(), row['id']) for row in rows)]
    for kind in ('position', 'button', 'turning'):
        header += ['#define FUJIMOD_%s_FIELDS(X) ' % kind.upper() + ' '.join('X(%s, %s)' % (row['id'].upper(), row['id']) for row in rows if row['kind'] == kind and row['id'] != 'control_ring')]
    if 'auto_mode_selector_lever' in profile['binding_controls']:
        labels = profile['position_labels']['auto_mode_selector_lever']
        if sorted(labels) != ['AUTO', 'MANUAL']:
            raise StockInputError(f'{firmware_id}: Auto lever defaults require AUTO and MANUAL stops')
        header.append('#define FUJIMOD_AUTO_LEVER_DEFAULTS(X) ' + ' '.join(
            f'X({action}, {json.dumps(auto)}, {json.dumps(manual)})'
            for action, (auto, manual) in auto_lever_defaults(actions, declarations).items()))
    if has_ring:
        header += ['#include "fm_action_declarations.h"',
                   '#define FUJIMOD_RING_SETTING %#x' % ring_setting,
                   '#define FUJIMOD_RING_NODE %#x' % ring_pointer,
                   '#define FUJIMOD_RING_PARENT_NODE %#x' % ring_node[5],
                   '#define FUJIMOD_RING_PARENT_KEY %#x' % parent_key,
                   '#define FUJIMOD_RING_STOCK_ROWS %d' % len(ring_rows),
                   '#define FUJIMOD_RING_RUNTIME_NODE %d' % runtime_node,
                   '#define FUJIMOD_RING_STOCK_CHILDREN %#x' % ring_node[6],
                   '#define FUJIMOD_RING_STOCK_RECORDS %#x' % ring_node[7],
                   '#define FUJIMOD_RING_CAPTION_WORD %d' % caption_word,
                   '#define FUJIMOD_RING_EXPOSURE_KEY %d' % ring_extra_key,
                   '#define FUJIMOD_RING_MOD_KEY %d' % (ring_extra_key + 1),
                   '#define FUJIMOD_RING_MOD_ACTIONS FM_MOD_CONTROL_ACTION_COUNT',
                   'extern const char *const fujimod_ring_value_names[FUJIMOD_RING_MOD_ACTIONS + 1u];',
                   'extern fujimod_binding_t fujimod_ring_bindings[FUJIMOD_RING_MOD_ACTIONS];',
                   '#define FUJIMOD_RING_ROWS (FUJIMOD_RING_STOCK_ROWS + 1u + FUJIMOD_RING_MOD_ACTIONS)',
                   '#include "x70_menu.h"',
                   'extern const struct x70_menu_child fujimod_ring_children[FUJIMOD_RING_ROWS + 1u];',
                   'extern const struct x70_menu_record fujimod_ring_record_templates[];',
                   'extern const struct x70_menu_record fujimod_ring_action_template;']
    header.append('#endif')

    def array(name, values, ctype='unsigned short'):
        return 'static const %s %s[] = {%s};' % (ctype, name, ', '.join(('%#x' % value) if ctype != 'int' else str(value - 0x100000000 if value >= 0x80000000 else value) for value in values))
    source = ['/* Generated by gen_catalog.py for %s. */' % firmware_id,
              '#include "bindings_catalog.h"']
    source.append('const struct fujimod_control_companion fujimod_control_companions[] = {')
    source.extend('    {%#x, %d},' % (key, control) for key, control in companions)
    source.append('};')
    source.append('const unsigned short fujimod_stock_settings[FUJIMOD_STOCK_ACTION_COUNT] = {')
    for action in actions:
        source.append('    %#x, /* %s */' % (action['setting'], action['setting_name']))
    source.append('};')
    source.append('const unsigned char fujimod_control_input[FUJIMOD_CONTROL_COUNT] = {%s};' %
                  ', '.join(str(row['input']) for row in rows))
    for row in rows:
        if row['kind'] == 'position':
            source.append(array('keys_' + row['id'], row['keys']))
            source.append(array('stock_' + row['id'], row['stock_codes'], 'int'))
    source.append('const struct fujimod_control fujimod_controls[FUJIMOD_CONTROL_COUNT] = {')
    for row in rows:
        if row['kind'] == 'position':
            source.append('    {FUJIMOD_CONTROL_POSITION, %d, %d, FUJIMOD_VIRTUAL_%s, keys_%s, stock_%s, 0, 0}, /* %s */' % (
                row['stock_action'], len(row['keys']), row.get('virtual_source', 'PROFILE'), row['id'], row['id'], row['id']))
        else:
            source.append('    {FUJIMOD_CONTROL_%s, -1, 0, FUJIMOD_VIRTUAL_PROFILE, 0, 0, %#x, %#x}, /* %s */' % (
                'BUTTON' if row['kind'] == 'button' else 'TURNING', row['decrease'], row['increase'], row['id']))
    source.append('};')
    for row in rows:
        if row['kind'] == 'position':
            source.append('static const char *const names_%s[] = {%s};' % (row['id'], ', '.join(json.dumps(profile['position_labels'][row['id']][i]) for i, n in enumerate(controls[row['id']]['notches']))))
    source.append('const char *const *const fujimod_control_positions[FUJIMOD_CONTROL_COUNT] = {%s};' % ', '.join('names_' + row['id'] if row['kind'] == 'position' else '0' for row in rows))
    source.append('const signed char fujimod_control_directions[FUJIMOD_CONTROL_COUNT] = {%s};' % ', '.join(
        str(profile['position_directions'][row['id']] if row['kind'] == 'position' else 0) for row in rows))
    source.append('const signed char fujimod_control_auto_positions[FUJIMOD_CONTROL_COUNT] = {%s};' % ', '.join(
        str(profile['position_labels'][row['id']].index('AUTO'))
        if row['kind'] == 'position' and 'AUTO' in profile['position_labels'][row['id']] else '-1' for row in rows))
    defaults = position_defaults(actions, declarations)
    source.append('const struct fujimod_position_default fujimod_position_defaults[FUJIMOD_BINDING_COUNT] = {')
    for action in actions:
        if action['id'] in defaults:
            mode, anchor, step, lo, hi, auto = defaults[action['id']]
            source.append('    [FUJIMOD_BINDING_%s] = {%d, %d, %d, %d, %d, %d},' % (
                action['id'].upper(), mode, anchor, lo, hi, 0 if auto == 0xff else auto + 1, step))
    source.append('};')
    # Menu choices: stock behavior, then each stock action, valued by the
    # saved binding enum (lib/settings' fujimod_binding_t order).
    source.append('const struct x70_setting_choice fujimod_binding_choices[] = {')
    source.append('    {"stock", 0},')
    for index, action in enumerate(actions):
        source.append('    {"%s", FUJIMOD_BINDING_%s},' % (action['id'], action['id'].upper()))
    source.append('    {0, 0}};')
    header.insert(-1, 'extern const struct x70_setting_choice fujimod_binding_choices[];')
    if has_ring:
        source.append('#include "x70_resources.h"')
        source += exposure_icon()
        source.append('extern const struct x70_text_resource bindings_ring_exposure_label, bindings_ring_exposure_wheel;')
        source += ['#define FUJIMOD_RING_ACTION_SLOT(identifier, saved_name) FUJIMOD_RING_SLOT_##identifier,',
                   'enum {',
                   '    FM_MOD_CONTROL_ACTIONS(FUJIMOD_RING_ACTION_SLOT)',
                   # An image may link no mod that declares a control action.
                   '    FUJIMOD_RING_SLOT_COUNT',
                   '};',
                   '_Static_assert(FUJIMOD_RING_SLOT_COUNT == FUJIMOD_RING_MOD_ACTIONS, "One ring slot per control action");',
                   '#undef FUJIMOD_RING_ACTION_SLOT',
                   '#define FUJIMOD_RING_ACTION_CHILD(identifier, saved_name) {FUJIMOD_RING_MOD_KEY + FUJIMOD_RING_SLOT_##identifier, 0},',
                   'const struct x70_menu_child fujimod_ring_children[FUJIMOD_RING_ROWS + 1u] = {']
        for key, child, _ in ring_rows:
            source.append('    {%#x, (struct x70_menu_node *)%#x},' % (key, child))
        source.append('    {FUJIMOD_RING_EXPOSURE_KEY, 0},')
        source.append('    FM_MOD_CONTROL_ACTIONS(FUJIMOD_RING_ACTION_CHILD)')
        source.append('    {X70_MENU_CHILD_END_KEY, 0},')
        source.append('};')
        source.append('#undef FUJIMOD_RING_ACTION_CHILD')
        # Kind 8: word 1 is the wheel text, word 3 the selected row's caption.
        # Kind 0: word 1 is the row caption. Ring action rows are built at boot.
        source.append('const struct x70_menu_record fujimod_ring_record_templates[] = {')
        for _, _, words in ring_rows:
            source.append('    {{%s}},' % ', '.join('%#x' % word for word in words))
        tail = ['%#x' % word for word in template[4:]]
        if caption_word == 3:
            source.append('    {{%s}},' % ', '.join(['%#x' % template[0], '(int)&bindings_ring_exposure_wheel', '0',
                                                      '(int)&bindings_ring_exposure_label'] + tail))
        else:
            source.append('    {{%s}},' % ', '.join(['%#x' % template[0], '(int)&bindings_ring_exposure_label', '0', '0'] + tail))
        source.append('};')
        source.append('const struct x70_menu_record fujimod_ring_action_template = {{%s}};' %
                      ', '.join('%#x' % word for word in template))
    out.mkdir(parents=True, exist_ok=True)
    (out / 'bindings_catalog.h').write_text('\n'.join(header) + '\n')
    (out / 'bindings_catalog.c').write_text('\n'.join(source) + '\n')
    controls_source = [
        '/* Generated by gen_catalog.py from the selected physical control catalog. */',
        '#include "fujimod_controls.h"',
    ]
    for row in rows:
        if row['kind'] == 'position':
            labels = profile['position_labels'][row['id']]
            controls_source.append('static const char *const positions_%s[] = {%s};' % (
                row['id'], ', '.join(json.dumps(label) for label in labels)))
    controls_source.append('const struct FM_Control fujimod_control_catalog[] = {')
    for row, label in binding_menu_rows(rows, button_menu['CAPACITY'], firmware_id):
        labels = profile['position_labels'][row['id']] if row['kind'] == 'position' else ()
        kind = {'position': 'POSITION', 'turning': 'TURNING', 'button': 'BUTTON'}[row['kind']]
        controls_source.append('    {%s, %s, FM_ControlKind_%s, %d, %s},' % (
            json.dumps(row['id']), json.dumps(label), kind, len(labels),
            'positions_' + row['id'] if labels else '0'))
    controls_source += ['};', 'const unsigned int fujimod_control_catalog_count = %d;' % len(rows)]
    (out / 'bindings_controls.c').write_text('\n'.join(controls_source) + '\n')
    return firmware.inputs


def generate_selected(out, target, action_catalog=None):
    from decomp.mods.lib.bindings.xpp.catalog import SELECTED_FIRMWARE, generate_selected as generate_xpp
    if target['firmware'] in SELECTED_FIRMWARE:
        from decomp.mods.lib.resources.stock_choice_inputs import StockInputError
        if action_catalog is None:
            raise StockInputError('XPP binding generation requires the selected action catalog')
        return generate_xpp(out, target, action_catalog)
    if target.get('backend') == 'xp4':
        # The other X-Processor 4 bodies bind through xp4/bindings_xp4.c (lib.json
        # xp4_targets), which reads no generated catalog.
        return {}
    return generate(out, target['firmware'], action_catalog)


if __name__ == '__main__':
    from decomp.mods.lib.resources.stock_choice_inputs import run_generator
    run_generator(generate_selected, path_arguments=('--action-catalog',), target_context=True)
