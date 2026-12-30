"""X-E3 bindings proven against the selected resident firmware streams."""
from hashlib import sha256
import json
from pathlib import Path
import runpy
import struct

from decomp.mods.lib.settings import action_identities
from tools import firmware_registry as registry


HERE = Path(__file__).resolve().parent
LAYOUT = HERE.parents[1] / 'menu/xpp-layout/generate.py'
EVIDENCE = HERE / 'xe3-132.json'
MENU_END = 0x7ffffffe
CODE_END = (0xffff,) * 4
LAST_STOCK_TEXT = 0xd0a


def contract(target, providers, stock_labels, stock_fn_functions):
    """Return the shared binding catalog for the selected X-E3 controls."""
    layout = runpy.run_path(str(LAYOUT))
    error = layout['StockInputError']
    number = layout['number']
    firmware = registry.load(target['firmware'])
    selected = layout['SelectedMenuInputs'](firmware, target)
    for path in (Path(__file__), LAYOUT):
        selected.read_input(path)
    evidence = json.loads(selected.read_input(EVIDENCE))
    if (evidence['schema'], evidence['firmware'], evidence['firmware_sha256']) != (
            1, firmware['id'], firmware['source']['sha256']
    ) or target['device_selector'] not in evidence['selectors']:
        raise error('X-E3 Controls evidence differs from the selected firmware')

    menu_layout = target['menu_layout']
    symbols = target['symbols']
    read_header = layout['read_header']
    firmware_id = firmware['id']

    def read(address, size):
        return layout['read_bytes'](selected.spans, number(address), size, firmware_id)

    def checked(raw, digest, description):
        if sha256(raw).hexdigest() != digest:
            raise error(f'X-E3 Controls evidence changed: {description}')
        return raw

    def witness(proof, description):
        return checked(read(proof['address'], proof['size']), proof['sha256'], description)

    sampler = evidence['sampler']
    witness(sampler, 'key scanner')
    position_inputs = evidence['position_inputs']
    scanner = witness(position_inputs['scanner'], 'position scanner table')
    translation = list(struct.iter_unpack('<3H', witness(position_inputs['translation'], 'key translation table')))
    key_is_set = position_inputs['key_is_set']
    witness(key_is_set, 'native position query')

    def position(row):
        identifier = row['id']
        reader = row['reader']
        entry = number(reader['address'])
        return_address = number(row['key_check_return'])
        reader_bytes = witness(reader, identifier + ' native reader')
        word, = struct.unpack_from('<I', reader_bytes, len(reader_bytes) - 4)
        displacement = word & 0xffffff
        if displacement & 0x800000:
            displacement -= 0x1000000
        if (entry + len(reader_bytes) != return_address or word != number(row['key_check_word']) or
                word >> 24 != 0xeb or return_address + 4 + 4 * displacement != number(key_is_set['address'])):
            raise error(f'X-E3 {identifier} no longer queries the stock key bitmap at its checked call')

        group = row['group']
        group_bytes = witness(group, identifier + ' stock position group')
        group_keys = [struct.unpack_from('<H', group_bytes, offset)[0]
                      for offset in range(0, len(group_bytes), group['stride'])]
        labels, position_keys, defaults = [], [], []
        # The ordered tuples pair the printed notch label with its UI event,
        # the checked physical scanner row and its default ISO speed.
        for label, event, index, default in row['positions']:
            event = number(event)
            if type(index) is not int or not 0 <= index < len(scanner) // 32:
                raise error(f'X-E3 {identifier} position {label} is outside the scanner table')
            physical, = struct.unpack_from('<I', scanner, index * 32)
            outputs = [key for source, key, enabled in translation if source == physical and enabled == 1]
            if outputs != [event]:
                raise error(f'X-E3 {identifier} position {label} does not match its physical event')
            labels.append(label)
            position_keys.append(event)
            defaults.append(default)
        if (group_keys[-1:] != [0] or sorted(group_keys[:-1]) != sorted(position_keys) or
                len(set(labels)) != len(labels) or not all(labels)):
            raise error(f'X-E3 {identifier} does not cover its checked stock position group')
        return labels, position_keys, defaults

    controls = []
    keys = []
    iso_defaults = {}
    for row in evidence['controls']:
        identifier, label = row['id'], row['label']
        kind = row.get('kind', 'button')
        if kind == 'position':
            labels, position_keys, iso_defaults[identifier] = position(row)
            controls.append(dict(id=identifier, physical_id=identifier, label=label, kind=kind,
                                 keys=position_keys, positions=labels))
            keys.extend((identifier, key) for key in position_keys)
            continue
        if kind == 'turning':
            selector = evidence['selectors'].index(target['device_selector'])
            events = {}
            for side in ('decrease', 'increase'):
                direction = row[side]
                key = number(direction['event'])
                address = direction['addresses'][selector]
                expected = struct.pack('<12sI', direction['name'].encode('ascii'), key)
                if read(address, 16) != expected:
                    raise error(f'X-E3 {identifier} has a different {side} command event')
                keys.append((identifier, key))
                events[side] = key
            controls.append(dict(id=identifier, physical_id=row['physical_id'], label=label,
                                 kind=kind, **events))
            continue
        if kind != 'button':
            raise error(f'X-E3 {identifier} has an unknown control kind')
        key = number(row['event'])
        raw = checked(read(row['record'], 0x1c), row['record_sha256'], identifier)
        if struct.unpack_from('<I', raw)[0] != number(row['physical_key']) or not 0 < key <= 0xffff:
            raise error(f'X-E3 {identifier} has a different physical key or invalid UI event')
        controls.append(dict(id=identifier, physical_id=identifier, label=label, kind='button', key=key))
        keys.append((identifier, key))
    if [row['id'] for row in controls] != [
        'quick_menu_button', 'fn1_button', 'ae_lock_button', 'af_lock_button',
        'command_control_press', 'command_dial_press', 'drive_button', 'command_control', 'command_dial',
        'exposure_compensation_dial', 'shutter_speed_dial', 'focus_mode_selector', 'auto_mode_selector_lever',
    ]:
        raise error('The scoped X-E3 physical control order changed')
    if len({key for _, key in keys}) != len(keys):
        raise error('X-E3 Controls have overlapping UI events')

    conversion = evidence['conversion']
    address = number(conversion['address'])
    slots = number(conversion['slots'])
    if (number(symbols[conversion['symbol']]), number(symbols['setp_conv_tables'])) != (address, slots):
        raise error('X-E3 Controls stock conversion bindings differ from checked evidence')
    checked(read(address, conversion['size']), conversion['sha256'], 'setting conversion reader')

    def iso_auto_profiles(action, rows):
        proof = action['auto_profiles']
        submenu_address = number(proof['submenu']['descriptor'])
        constants = {key: (display, number(caption)) for key, display, caption in proof['rows']}
        if (list(constants) != [32, 33, 34] or
                [display for display, _ in constants.values()] != [-1, -2, -3] or
                [(key, child) for key, child in rows if child] != [(key, submenu_address) for key in constants]):
            raise error('X-E3 ISO AUTO choices differ from the stock Shooting menu')
        for role in ('submenu', 'quick', 'fn'):
            view = proof[role]
            descriptor = number(view['descriptor'])
            table = read_header(selected.spans, menu_layout, descriptor, firmware_id)
            if table['property'] != number(view['property']):
                raise error(f'X-E3 ISO {role} picker uses a different stock setting')
            count = len(constants) if role == 'submenu' else len(rows)
            header = read(descriptor, number(menu_layout['table_header']['size']))
            native_rows = read(table['rows'], (count + 1) * 8)
            resources = read(table['resources'], count * 48)
            checked(header + native_rows + resources, view['sha256'], f'ISO {role} picker')
            table_rows = list(struct.iter_unpack('<2I', native_rows))
            if role == 'submenu':
                if (table['parent'] != number(action['descriptor']) or
                        [key for key, child in table_rows[:-1] if child] != [0, 1, 2] or
                        table_rows[-1] != (MENU_END, 0)):
                    raise error('X-E3 ISO AUTO editor no longer has three stock child settings')
            elif table_rows[-1] != (MENU_END, 0) or sorted(table_rows[:-1]) != sorted((key, 0) for key, _ in rows):
                raise error(f'X-E3 ISO {role} picker no longer applies the same direct keys')
        return constants

    actions = []
    for row in evidence['stock_actions']:
        identifier = row['id']
        parent, node, setting, tag = (number(row[name]) for name in ('parent', 'descriptor', 'setting', 'table_id'))
        parent_table = read_header(selected.spans, menu_layout, parent, firmware_id)
        parent_row = parent_table['rows'] + row['parent_row'] * 8
        if struct.unpack('<2I', read(parent_row, 8)) != (number(row['anchor']), node):
            raise error(f'X-E3 {identifier} no longer opens its verified stock value table')
        table = read_header(selected.spans, menu_layout, node, firmware_id)
        if (table['parent'], table['property'], table['id']) != (parent, setting, tag):
            raise error(f'X-E3 {identifier} has a different stock value table')
        checked(read(node, number(menu_layout['table_header']['size'])), row['node_sha256'], identifier)

        count = row['row_count']
        child_bytes = checked(read(table['rows'], (count + 1) * 8), row['rows_sha256'], identifier)
        resource_bytes = checked(read(table['resources'], count * 48), row['resources_sha256'], identifier)
        rows = list(struct.iter_unpack('<2I', child_bytes))
        code_count = row['code_count']
        code_pointer, = struct.unpack('<I', read(slots + setting * 4, 4))
        code_bytes = checked(read(code_pointer, (code_count + 1) * 16), row['code_sha256'], identifier)
        codes = list(struct.iter_unpack('<4i', code_bytes))
        if (rows[-1] != (MENU_END, 0) or codes[-1] != CODE_END or CODE_END in codes[:-1] or
                len({key for key, _ in rows}) != len(rows) or any(key >= code_count for key, _ in rows[:-1])):
            raise error(f'X-E3 {identifier} has invalid stock rows or setting codes')
        auto_profiles = iso_auto_profiles(row, rows[:-1]) if identifier == 'iso' else {}
        values = []
        for index, (key, child) in enumerate(rows[:-1]):
            # Native Q and Fn already apply the three AUTO ISO keys directly.
            # Other actions' child editors remain outside this catalog.
            if child and key not in auto_profiles:
                continue
            caption, = struct.unpack_from('<I', resource_bytes, index * 48 + 8)
            if not 0 < caption <= LAST_STOCK_TEXT:
                raise error(f'X-E3 {identifier} has an out-of-range stock caption for {key}')
            if key in auto_profiles and (codes[key][3], caption) != auto_profiles[key]:
                raise error(f'X-E3 ISO AUTO choice {key} has a different display value or caption')
            values.append(dict(key=key, name=str(key), text=None, caption=caption))
        if not values:
            raise error(f'X-E3 {identifier} has no directly selectable stock values')
        action = dict(id=identifier, binding='FUJIMOD_BINDING_' + identifier.upper(),
                      label=stock_labels[identifier], setting=setting, values=values,
                      directional=int(identifier == 'iso'), profile_row=False)
        if identifier == 'iso':
            leaf_speeds = {codes[value['key']][3]: value['key'] for value in values
                           if value['key'] in auto_profiles or 0 < codes[value['key']][3] < MENU_END}
            for control, defaults in iso_defaults.items():
                if any(type(speed) is not int or speed not in leaf_speeds for speed in defaults):
                    raise error(f'X-E3 {control} ISO defaults must be directly selectable native speeds')
            action['position_defaults'] = {control: [leaf_speeds[speed] for speed in defaults]
                                           for control, defaults in iso_defaults.items()}
        actions.append(action)

    identities = action_identities.load()
    if any(row['id'] not in identities['stock_names'] or row['id'] not in identities['bindings']
           for row in actions):
        raise error('X-E3 stock actions need allocated Controls identities')
    if any(name not in identities['bindings'] or name in identities['stock_names'] for name in providers):
        raise error('An X-E3 Controls provider needs a distinct allocated binding identity')
    fn_list = evidence['stock_fn_list']
    if (number(symbols['setup_func_set_rows']), number(symbols['setup_func_set_resources'])) != (
            number(fn_list['rows']), number(fn_list['records'])):
        raise error('X-E3 stock Fn list bindings differ from checked evidence')
    return selected.inputs, (controls, keys, providers, actions, [], stock_fn_functions(fn_list, read))
