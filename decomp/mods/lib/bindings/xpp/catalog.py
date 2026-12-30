"""Checked controls and stock actions used by XPP bindings."""
from hashlib import sha256
import json
from pathlib import Path
import re
import struct

from tools.bringup.control_mod import documents
from tools import catalog_records, firmware_registry as registry, stock_facts
from decomp.mods.lib.bindings.gen_catalog import key_binding_macros, key_bindings
from decomp.mods.lib.settings import action_identities


HERE = Path(__file__).resolve().parent
CONTROLS_SCHEMA = registry.ROOT / 'decomp/mods/lib/settings/schemas/controls_dial.schema.json'
FM_ASSIGN_CONTROL = 4
MENU_END = 0x7ffffffe
SETTING_NONE = 0x7ffffffe
STOCK_ACTION_LABELS = {
    'iso': 'ISO',
    'film_simulation': 'FILM SIMULATION',
    'drange': 'D RANGE',
    'highlight': 'HIGHLIGHT TONE',
    'shadow': 'SHADOW TONE',
    'stillcolor': 'COLOR',
    'sharpness': 'SHARPNESS',
    'nr': 'NOISE REDUCTION',
    'quality': 'IMAGE QUALITY',
    'selftimer': 'SELF-TIMER',
    'white_balance': 'WHITE BALANCE',
    'pixel': 'IMAGE SIZE',
    'af_mode': 'AF MODE',
    'rec_adv_mode_filter': 'ADV. FILTER',
    'shutter_type': 'SHUTTER TYPE',
    'exposure_compensation': 'EXPOSURE COMP.',
    'shutter_speed': 'SHUTTER SPEED',
    'aperture': 'APERTURE',
    'photometrymode': 'PHOTOMETRY',
    'wb_kelvin': 'WB KELVIN',
    'wb_tuning_r': 'WB SHIFT R',
    'wb_tuning_b': 'WB SHIFT B',
    'facedetect': 'FACE DETECTION',
}
DRIVE_MODE_CAPACITY = 4
# Stock reposts a dial's current key with this argument (the X-T20 drive refresh 0xc12e74, the
# X-T3 drive and shutter refresh 0x101d5b4); the scanner posts zero.
STOCK_REFRESH = 0x110
DRIVE_ACTION_VALUES = {
    'movie': ('movie', 'MOVIE', True),
    'BKT1': ('BKT1', 'BKT1', True),
    'BKT2': ('BKT2', 'BKT2', True),
    'CH': ('ch', 'CH', True),
    'CL': ('cl', 'CL', True),
    'S': ('s', 'S', True),
    'Adv.1': ('adv1', 'ADV. 1', False),
    'Adv.2': ('adv2', 'ADV. 2', False),
    'multiple_exposure': ('multiple_exposure', 'MULTI', True),
    'panorama': ('panorama', 'PANO', True),
}
# Stock pickers whose row label is the row's code-table display number, so a
# value caption needs no text resource (ISO: 51200, 6400, 100, and the declared
# special rows). Emulator check: the ISO picker prints these numbers.
NUMBER_CAPTION_SETTINGS = ('UI_SETP_ISO',)
# Stock pickers whose popup row captions are stock text resources: each row's
# menu record carries the caption resource id (record word 2), which stock draws
# itself, so the action needs no caption text. Rows that open a child menu stay
# out of the action (their value is a submenu, not one of the choice rows).
RESOURCE_CAPTION_SETTINGS = (
    'UI_SETP_QUALITY', 'UI_SETP_DRANGE', 'UI_SETP_FILM_SIM',
    'UI_SETP_HIGHLIGHT', 'UI_SETP_SHADOW', 'UI_SETP_STILLCOLOR',
    'UI_SETP_SHARPNESS', 'UI_SETP_NR', 'UI_SETP_SELFTIMER',
    'UI_SETP_WB', 'UI_SETP_PHOTOMETRYMODE',
)
# White balance rows are values themselves: the page each opens only shifts
# its colour or, for K, picks the temperature.
CHOICES_WITH_PAGES = ('UI_SETP_WB',)
# Stock pickers that draw their rows as pictures: the declaration carries a
# checked label for every row (`row_labels`), read off the stock picker.
LABELLED_SETTINGS = ('UI_SETP_PIXEL', 'UI_SETP_SHUTTER_TYPE')


def value_rows(setting_name, rows):
    """The rows with their child pages, without those that belong to a value."""
    return [(key, 0) for key, _ in rows] if setting_name in CHOICES_WITH_PAGES else rows


def check_row_labels(action_id, labels, keys):
    if (not isinstance(labels, dict) or set(labels) != {str(key) for key in keys} or
            any(not isinstance(text, str) or not text for text in labels.values()) or
            len(set(labels.values())) != len(labels)):
        raise ValueError(action_id + ' action needs a checked label for each of its rows')
CAPTION_WORD = 2


def _caption_catalog(firmware):
    """The stock text-resource catalog and the record address of one caption id."""
    resources = firmware.fact('menu_resources')
    stride = resources['stride']

    def address(resource):
        if type(resource) is not int or not 0 < resource < resources['last_index']:
            raise ValueError('Stock caption resource id is outside the checked catalog: %r' % (resource,))
        return resources['table'] + resource * stride
    return resources, stride, address


def stock_captions(firmware, node, rows):
    """{key: stock caption resource id} and the caption-record proof for one picker."""
    resources, stride, address = _caption_catalog(firmware)
    ids, proofs = {}, b''
    for index, (key, child) in enumerate(rows):
        if child:
            continue
        record = firmware.read(node['records'] + index * 48, 48)
        resource = struct.unpack_from('<I', record, CAPTION_WORD * 4)[0]
        catalog = firmware.read(address(resource), stride)
        width, height, kind = struct.unpack_from('<HHB', catalog, 0)
        if not 0 < width <= 512 or not 0 < height <= 512 or kind != 1:
            raise ValueError('Stock caption record is not a checked text cell: %#x' % resource)
        ids[key] = resource
        proofs += catalog
    if len(ids) != len([key for key, child in rows if not child]):
        raise ValueError('Stock caption rows changed under the checked records')
    return ids, sha256(proofs).hexdigest()


def stock_fn_functions(declared, read):
    """The controls whose function stock's Fn list (SETUP_FUNC_SET_TBL) has, by
    control id: the declared rows, checked against the list's own bytes. The
    hashes cover the whole list, so a function it lacks stays absent."""
    count = declared['row_count']
    rows = read(int(declared['rows'], 0), (count + 1) * 8)
    records = read(int(declared['records'], 0), count * 48)
    if (sha256(rows).hexdigest() != declared['rows_sha256']
            or sha256(records).hexdigest() != declared['records_sha256']):
        raise ValueError('Stock Fn list differs from its checked declaration')
    keys = [key for key, _ in struct.iter_unpack('<2I', rows)]
    if keys[-1] != MENU_END or MENU_END in keys[:-1]:
        raise ValueError('Stock Fn list does not end at its declared row count')
    functions = declared['functions']
    known = {control for control, _ in key_bindings()}
    if not set(functions) <= known or len(set(functions.values())) != len(functions):
        raise ValueError('Stock Fn list names an unknown or repeated key function')
    for control, key in functions.items():
        if int(key, 0) not in keys[:-1]:
            raise ValueError('Stock Fn list lacks its declared function: ' + control)
    return tuple(functions)


def control_fields(firmware):
    """The saved control identities and shapes understood by the settings codec."""
    return _control_fields(firmware.json(CONTROLS_SCHEMA))


def _control_fields(document):
    fields = {}
    for identifier, schema in document['properties'].items():
        properties = schema.get('properties', {})
        if 'positions' in properties:
            fields[identifier] = ('position', properties['positions']['maxItems'])
        elif 'action_selected' in properties:
            fields[identifier] = ('button', 0)
        elif 'action' in properties:
            fields[identifier] = ('turning', 0)
    return fields


def _control_positions(body):
    behavior = body.get('behavior', {})
    motion = behavior.get('motion') if behavior.get('kind') == 'dial' else behavior
    return (motion or {}).get('positions') or []


def _scanner_positions(declared, ids, events):
    """{id: event} of detents the body catalog does not name yet.

    Each is a delivered scanner row no control claims, and together with the
    named detents they are one unbroken run of events: a row of another
    control cannot slip in."""
    found = {}
    for position in declared:
        matches = [item for item in ids['inputs'] if item['id'] == position['row']]
        if (len(matches) != 1 or not matches[0].get('scanner') or
                matches[0]['target'] != dict(kind='unclaimed') or type(matches[0].get('event')) is not int):
            raise ValueError('Position is not one unclaimed scanner row: ' + position['row'])
        if position['id'] in events or position['id'] in found:
            raise ValueError('Scanner position repeats a checked position: ' + position['id'])
        found[position['id']] = matches[0]['event']
    if found:
        run = sorted([*events.values(), *found.values()])
        if run != list(range(run[0], run[0] + len(run))):
            raise ValueError('Scanner positions leave a gap in their dial')
    return found


def position_default_counts(rows, physical):
    """Count the checked positions for each selected non-drive position control."""
    counts = {}
    for row in rows:
        if row['kind'] != 'position' or row['id'] == 'drive_dial':
            continue
        positions = _control_positions(physical['controls'].get(row['physical_id'], {}))
        if not positions:
            raise ValueError('ISO defaults lack checked positions for ' + row['id'])
        counts[row['id']] = (sum(position.get('asserted') is True for position in positions) +
                             len(row.get('scanner_positions', ())))
    return counts


def validate_position_defaults(counts, defaults, available_values):
    """Keep each saved ISO default aligned with the checked physical positions."""
    if defaults is None and not counts:
        return {}
    if not isinstance(defaults, dict) or set(defaults) != set(counts):
        raise ValueError('ISO position defaults must cover every non-drive position control')
    available = set(available_values)
    validated = {}
    for name, count in counts.items():
        values = defaults.get(name)
        if (not isinstance(values, list) or len(values) != count or
                any(type(key) is not int or key not in available for key in values)):
            raise ValueError('ISO position defaults differ from checked positions: ' + name)
        validated[name] = list(values)
    return validated


def _stock_action(firmware, action, position_counts):
    """Checked values of one stock action: its unique menu node, rows and code table."""
    action_id = action.get('id')
    setting = action.get('setting')
    if not isinstance(action_id, str) or not re.fullmatch(r'[a-z][a-z0-9_]*', action_id):
        raise ValueError('Invalid stock action identity in the binding declaration')
    label = STOCK_ACTION_LABELS.get(action_id)
    if label is None:
        raise ValueError(action_id + ' stock action has no display label')
    name = firmware.setting_names.get(setting) if type(setting) is int else None
    if name != action.get('setting_name'):
        raise ValueError(action_id + ' action setting differs from the located setting names')
    if name not in (*NUMBER_CAPTION_SETTINGS, *RESOURCE_CAPTION_SETTINGS, *LABELLED_SETTINGS):
        raise ValueError(action_id + ' action has no checked caption source: ' + name)

    tree = firmware.fact('menu_tree')
    descriptor = tree['descriptor']
    if action.get('menu_node') is not None:
        # A checked child popup: a facts root's row must still point at it.
        parents = [node for node in tree['nodes'].values()
                   if node.get('address') == action.get('menu_parent')]
        key = action.get('menu_parent_key')
        if len(parents) != 1 or type(key) is not int:
            raise ValueError(action_id + ' action parent page is not a located menu root')
        parent = parents[0]
        matches = [child for row_key, child in
                   (struct.unpack('<2I', firmware.read(parent['children'] + 8 * index, 8))
                    for index in range(parent['row_count'] + 1))
                   if row_key == key]
        if matches != [action['menu_node']]:
            raise ValueError(action_id + ' action parent row no longer opens its checked popup')
        words = firmware.read(action['menu_node'], descriptor['size'])
        node = {name: struct.unpack_from('<H' if name in ('menu_id', 'setting_id') else '<I',
                                         words, offset)[0]
                for name, offset in descriptor['fields'].items()}
        node.update(address=action['menu_node'], setting=node['setting_id'],
                    children=node['item_array'], records=node['handlers_pointer'])
        node['row_count'] = len(action.get('row_keys') or ())
    else:
        nodes = [node for node in tree['nodes'].values()
                 if node.get('table_id') == action.get('menu_table_id')]
        if len(nodes) != 1:
            raise ValueError(action_id + ' action is not its unique checked menu node')
        node = nodes[0]
    if (node.get('setting') != setting or node.get('table_id') != action.get('menu_table_id')):
        raise ValueError(action_id + ' action is not its checked menu node')
    node_raw = firmware.read(node['address'], descriptor['size'])
    # Row count comes from the table itself, never from the declaration.
    rows_read = []
    for index in range(1025):
        key, child = struct.unpack('<2I', firmware.read(node['children'] + index * descriptor['child_bytes'],
                                                         descriptor['child_bytes']))
        if (key, child) == (MENU_END, 0):
            break
        rows_read.append((key, child))
    else:
        raise ValueError(action_id + ' action child table is unbounded')
    children_raw = firmware.read(node['children'], (len(rows_read) + 1) * descriptor['child_bytes'])
    records_raw = firmware.read(node['records'], len(rows_read) * descriptor['record_bytes'])
    hashes = (('menu_node_sha256', node_raw), ('children_sha256', children_raw),
              ('records_sha256', records_raw))
    for field, raw in hashes:
        if sha256(raw).hexdigest() != action.get(field):
            raise ValueError(action_id + ' action ' + field +
                             ' differs from checked menu facts')

    children = [struct.unpack_from('<2I', children_raw, index * descriptor['child_bytes'])
                for index in range(len(rows_read) + 1)]
    rows = children[:-1]
    if children[-1] != (MENU_END, 0):
        raise ValueError(action_id + ' action child table has no checked terminator')
    keys = [key for key, _ in rows]
    if keys != action.get('row_keys') or any(key == MENU_END for key in keys):
        raise ValueError(action_id + ' action rows differ from checked menu keys')
    if name == 'UI_SETP_ISO':
        # ISO-specific: AUTO1/2/3 keep their native child menus.
        for key in (32, 33, 34):
            if key in keys and rows[keys.index(key)][1] == 0:
                raise ValueError('ISO AUTO row no longer opens its native child menu')
    elif name not in (*RESOURCE_CAPTION_SETTINGS, *LABELLED_SETTINGS) or (
            [key for key, child in rows if child] != action.get('child_row_keys', [])):
        raise ValueError(action_id + ' action rows open unchecked child menus')

    tables = firmware.fact('menu_symbol_tables')
    code = tables['code'].get(str(setting))
    if not code or code.get('count') != action.get('code_count'):
        raise ValueError(action_id + ' action code table is unavailable or has a different size')
    if firmware.word(code['slot']) != code['address']:
        raise ValueError(action_id + ' action code table slot no longer names its checked table')
    code_raw = firmware.read(code['address'], code['count'] * 16)
    if sha256(code_raw).hexdigest() != action.get('code_sha256'):
        raise ValueError(action_id + ' action code table differs from its checked SHA-256')
    if name in NUMBER_CAPTION_SETTINGS:
        non_numeric = action.get('non_numeric_labels')
        special = {str(key) for key in keys
                   if struct.unpack_from('<4i', code_raw, key * 16)[3] in
                   (SETTING_NONE, -1, -2, -3)}
        if not isinstance(non_numeric, dict) or set(non_numeric) != special:
            raise ValueError(action_id + ' action special row labels differ from the checked code table')
        values = []
        for key in keys:
            display = struct.unpack_from('<4i', code_raw, key * 16)[3]
            caption = non_numeric.get(str(key), str(display))
            if display in (SETTING_NONE, -1, -2, -3) and not non_numeric.get(str(key)):
                raise ValueError(action_id + ' action special row has no checked label')
            values.append(dict(key=key, name=str(key), text=caption, caption=0))
    elif name in LABELLED_SETTINGS:
        labels = action.get('row_labels')
        check_row_labels(action_id, labels, keys)
        values = [dict(key=key, name=str(key), text=labels[str(key)], caption=0) for key in keys]
    else:
        captions, proof = stock_captions(firmware, node, value_rows(name, rows))
        if action.get('caption_records_sha256') != proof:
            raise ValueError(action_id + ' action caption records differ from their checked SHA-256')
        keys = [key for key in keys if key in captions]
        values = [dict(key=key, name=str(key), text=None, caption=captions[key]) for key in keys]

    defaults = action.get('ev_default_keys')
    if defaults is not None and (not isinstance(defaults, list) or
                                 len(defaults) != position_counts.get('exposure_compensation_dial') or
                                 any(type(key) is not int or key not in keys for key in defaults)):
        raise ValueError(action_id + ' EV default positions are incomplete')
    position_defaults = None
    if action_id == 'iso':
        position_defaults = validate_position_defaults(
            position_counts, action.get('position_defaults'), (value['key'] for value in values))
        if defaults != position_defaults.get('exposure_compensation_dial'):
            raise ValueError('ISO EV defaults differ from the exposure compensation position map')
    elif action.get('position_defaults') is not None:
        raise ValueError(action_id + ' action cannot declare ISO position defaults')
    numeric = [int(value['text']) for value in values
               if value['text'] and re.fullmatch(r'-?\d+', value['text'])]
    directional = len(numeric) > 2 and (
        all(first > second for first, second in zip(numeric, numeric[1:])) or
        all(first < second for first, second in zip(numeric, numeric[1:])))
    result = dict(id=action_id, binding='FUJIMOD_BINDING_' + action_id.upper(),
                  setting=setting, values=values, defaults=defaults,
                  directional=int(directional), label=label)
    if position_defaults is not None:
        result['position_defaults'] = position_defaults
    return result


def stock_actions(firmware, declaration, position_counts):
    """Every declared stock action, in saved-name order, each checked against the ROM."""
    declared = declaration.get('stock_actions')
    if not isinstance(declared, list) or not declared:
        raise ValueError('XPP bindings require at least one checked stock action')
    actions = [_stock_action(firmware, action, position_counts) for action in declared]
    identities = [action['id'] for action in actions]
    if len(set(identities)) != len(identities) or 'iso' not in identities:
        raise ValueError('XPP stock actions must be distinct and include ISO')
    return actions


def check_drive_dial(firmware, evidence, values):
    if tuple(value['name'] for value in values) != tuple(
            name for name, _, _ in DRIVE_ACTION_VALUES.values()):
        raise ValueError('Drive detents differ from the saved position order')
    size = (len(values) + 1) * 2
    raw = firmware.read(int(evidence['stock_keys'], 0), size)
    if (sha256(raw).hexdigest() != evidence['stock_keys_sha256'] or
            set(struct.unpack(f'<{len(values) + 1}H', raw)) !=
            {0, *(value['key'] for value in values)}):
        raise ValueError('Stock drive keys differ from the scanner events')
    # The scanner stores a zero argument and posts to the UI. The stock
    # drive refresh passes 0x110 to the native event sender.
    scanner = firmware.read(int(evidence['scanner_post'], 0), 16)
    refresh = firmware.read(int(evidence['stock_refresh_post'], 0), 8)
    if sha256(scanner).hexdigest() != evidence.get('scanner_post_sha256'):
        raise ValueError('Stock drive scanner event argument changed')
    if sha256(refresh).hexdigest() != evidence.get('stock_refresh_post_sha256'):
        raise ValueError('Stock drive refresh event argument changed')


def _provider_identities(action_catalog, allocated=None):
    """The mods' providers. `allocated` limits the declared actions to identities this body has."""
    if isinstance(action_catalog, (str, Path)):
        document = json.loads(Path(action_catalog).read_text())
    else:
        document = action_catalog
    if not isinstance(document, dict) or document.get('schema') != 1:
        raise ValueError('XPP binding requires the typed action catalog')
    enrollments = document.get('legacy_enrollments')
    if not isinstance(enrollments, list):
        raise ValueError('XPP action catalog lacks legacy provider enrollments')
    bindings = set()
    for row in enrollments:
        if (not isinstance(row, dict) or set(row) != {'identifier', 'kind', 'owner'}
                or row['kind'] not in ('action', 'binding')
                or not isinstance(row['identifier'], str)
                or not re.fullmatch(r'[A-Z][A-Z0-9_]*', row['identifier'])
                or not isinstance(row['owner'], str) or not row['owner']):
            raise ValueError('XPP action catalog has a malformed legacy enrollment')
        if row['kind'] == 'binding':
            bindings.add(row['identifier'].lower())
    if len(bindings) != sum(row['kind'] == 'binding' for row in enrollments):
        raise ValueError('XPP action catalog duplicates a binding provider')
    # A declared action takes a control through FM_ASSIGN_CONTROL; the adapter enrolls it (declared.c).
    if allocated is None:
        allocated = action_identities.load()['bindings']
    declared = {row['saved_name'] for row in document.get('actions', [])
                if row['assign'] & FM_ASSIGN_CONTROL and row['saved_name'] in allocated}
    if declared & bindings:
        raise ValueError('XPP action catalog duplicates a binding provider')
    return sorted(bindings | declared)


def contract(firmware, action_catalog):
    path = stock_facts.registered_ledger_file(firmware.entry, 'binding-actions.json')
    declaration = firmware.json(path)
    if (declaration.get('schema') != 3 or declaration.get('firmware_id') != firmware.firmware_id
            or declaration.get('firmware_sha256') != firmware.entry['source']['sha256']):
        raise ValueError('Binding action declaration differs from selected firmware')
    rows = declaration.get('controls')
    if not isinstance(rows, list) or not rows:
        raise ValueError('XPP bindings require declared controls')
    fields = control_fields(firmware)

    physical, ids = documents(firmware.firmware_id, firmware.json)
    scanner = ids['scanner']
    raw = firmware.read(scanner['base'], scanner['count'] * scanner['stride'])
    if sha256(raw).hexdigest() != scanner['sha256']:
        raise ValueError('Binding scanner bytes differ from shared control-ID proof')
    evidence = declaration.get('evidence', {})
    control_dir, _ = catalog_records.firmware_records()[firmware.firmware_id]
    control_ids_path = control_dir / 'control-ids.generated.json'
    if (evidence.get('control_id_document_sha256') != sha256(control_ids_path.read_bytes()).hexdigest()
            or evidence.get('scanner_table_sha256') != scanner['sha256']
            or evidence.get('scanner_reader_sha256') != ids['input_readers']['scanner']['routine']['sha256']):
        raise ValueError('Binding scanner evidence differs from the generated control-ID document')

    controls, key_rows, drive_values = [], [], []
    used = set()
    for row in rows:
        if not isinstance(row, dict):
            raise ValueError('Invalid XPP binding control record')
        field, physical_id, label, kind = (row.get(key) for key in ('id', 'physical_id', 'label', 'kind'))
        if (not isinstance(field, str) or field not in fields or field in used or kind != fields[field][0] or
                not isinstance(physical_id, str) or not physical_id or
                not isinstance(label, str) or not 1 <= len(label) <= 63 or
                any(char in label for char in '\\"\n\r')):
            raise ValueError('Invalid or duplicate XPP binding control')
        used.add(field)
        body = physical['controls'].get(physical_id)
        behavior = (body or {}).get('behavior') or {}
        if not body or not behavior:
            raise ValueError('Binding control lacks a shared physical behavior: ' + physical_id)
        connection = {'command_control': 'controls-encoder-front',
                      'command_dial': 'controls-encoder-rear'}.get(field)
        if connection and connection not in body.get('connection_ids', []):
            raise ValueError('Command dial lacks its checked encoder connection: ' + field)

        def input_row(debug_key):
            matches = [item for item in ids['inputs']
                       if item['target'] == dict(kind='control', control_id=physical_id)
                       and item['debug_key'] == debug_key]
            if len(matches) != 1:
                raise ValueError('Control key lacks one checked event identity: ' + debug_key)
            item = matches[0]
            event = item.get('event')
            if type(event) is not int or not 0 < event <= 0xffff:
                raise ValueError('Control event is outside the 16-bit UI event range: ' + debug_key)
            return item

        def scanner_row(row_id):
            matches = [item for item in ids['inputs']
                       if item['id'] == row_id and item.get('scanner')
                       and item['target'] == dict(kind='control', control_id=physical_id)]
            if len(matches) != 1:
                raise ValueError('Position lacks one checked scanner-row identity: ' + row_id)
            item = matches[0]
            event = item.get('event')
            if type(event) is not int or not 0 < event <= 0xffff:
                raise ValueError('Control event is outside the 16-bit UI event range: ' + row_id)
            return item

        if kind == 'position':
            positions = _control_positions(body)
            if behavior.get('kind') not in ('dial', 'lever', 'switch') or not positions:
                raise ValueError('Position control lacks checked stock positions: ' + physical_id)
            events = {}
            for position in positions:
                if position.get('asserted') is not True:
                    if position.get('key') is not None:
                        raise ValueError('Unasserted position names an input: ' + position['id'])
                    continue
                key = position.get('key') or {}
                if key.get('kind') == 'debug_key':
                    item = input_row(key.get('name', ''))
                elif key.get('kind') == 'scanner_row':
                    item = scanner_row(key.get('row', ''))
                else:
                    raise ValueError('Position control lacks a checked scanner binding: ' + position['id'])
                if not item.get('scanner'):
                    raise ValueError('Position control lacks a checked scanner row: ' + position['id'])
                events[position['id']] = item['event']
            events.update(_scanner_positions(row.get('scanner_positions', ()), ids, events))
            order = row.get('position_order', list(events))
            if (not isinstance(order, list) or len(order) != len(events) or
                    any(not isinstance(position, str) for position in order) or set(order) != set(events)):
                raise ValueError('Saved position order differs from checked positions: ' + field)
            keys = [events[position] for position in order]
            key_rows.extend((field, key) for key in keys)
            if field == 'drive_dial':
                for position in order:
                    if position in DRIVE_ACTION_VALUES:
                        name, caption, target = DRIVE_ACTION_VALUES[position]
                        drive_values.append(dict(key=events[position], name=name,
                                                 caption=caption, target=target))
            if not 0 < len(keys) <= fields[field][1]:
                raise ValueError('Position control exceeds its checked settings capacity: ' + field)
            controls.append(dict(id=field, physical_id=physical_id, label=label, kind=kind,
                                 keys=keys, positions=order))
        elif kind == 'turning':
            motion = (behavior.get('motion') or {})
            if behavior.get('kind') != 'dial' or motion.get('kind') != 'steps':
                raise ValueError('Turning control lacks checked step behavior: ' + physical_id)
            decrease, increase = input_row(motion['decrease']['name']), input_row(motion['increase']['name'])
            if decrease.get('scanner') or increase.get('scanner'):
                raise ValueError('Encoder turns must be identified as native events, not scanner rows')
            key_rows += [(field, decrease['event']), (field, increase['event'])]
            controls.append(dict(id=field, physical_id=physical_id, label=label, kind=kind,
                                 decrease=decrease['event'], increase=increase['event']))
        elif kind == 'button':
            press = behavior.get('press')
            if not press or press.get('kind') != 'debug_key':
                raise ValueError('Button control lacks a checked press key: ' + physical_id)
            item = input_row(press['name'])
            # The rear dial's derived press is checked by its native event ID.
            if field != 'command_dial_press' and not item.get('scanner'):
                raise ValueError('Button control lacks a checked scanner row: ' + field)
            claimed = row.get('input')
            if claimed is not None:
                witness = (item.get('scanner') or {}).get('witness') or {}
                if (claimed.get('control_id') != physical_id or claimed.get('action') != 'press'
                        or claimed.get('event') != item['event']
                        or claimed.get('scanner_index') != (item.get('scanner') or {}).get('index')
                        or claimed.get('physical_key') != witness.get('physical_key')):
                    raise ValueError('Binding input evidence differs from the generated control-ID row: ' + field)
            # Stock posts some buttons as a press alone; the declaration says which.
            release = (claimed or {}).get('release', True)
            if not isinstance(release, bool):
                raise ValueError('Binding input release must be true or false: ' + field)
            key_rows.append((field, item['event']))
            controls.append(dict(id=field, physical_id=physical_id, label=label, kind=kind,
                                 key=item['event'], press_only=not release))
        else:
            raise ValueError('Unknown XPP control kind: ' + kind)

    if len({key for _, key in key_rows}) != len(key_rows):
        raise ValueError('XPP binding controls share a physical event identity')
    if 'drive_dial' in used:
        check_drive_dial(firmware, evidence['drive_dial'], drive_values)

    identities = action_identities.load()
    triggers = declaration.get('triggers', [])
    if (not triggers or len(set(triggers)) != len(triggers) or
            any(name not in identities['bindings'] or name in identities['stock_names']
                for name in triggers)):
        raise ValueError('Binding trigger lacks a distinct allocated identity')
    if 'iso' not in identities['stock_names'] or 'iso' not in identities['bindings']:
        raise ValueError('ISO stock action lacks its allocated binding identity')
    position_counts = position_default_counts(rows, physical)
    actions = stock_actions(firmware, declaration, position_counts)
    for action in actions:
        if action['id'] not in identities['stock_names'] or action['id'] not in identities['bindings']:
            raise ValueError(action['id'] + ' stock action lacks its allocated binding identity')
    position_controls = {row['id']: row for row in controls if row['kind'] == 'position'}
    if ('auto_mode_selector_lever' in position_controls and
            'manual' not in position_controls['auto_mode_selector_lever']['positions']):
        raise ValueError('Auto lever lacks the checked manual position')
    providers = _provider_identities(action_catalog, triggers)
    if not set(providers) <= set(triggers):
        raise ValueError('XPP binding provider lacks a checked trigger identity')
    functions = stock_fn_functions(declaration['stock_fn_list'], firmware.read)
    return controls, key_rows, providers, actions, drive_values, functions


def generate(out, firmware, action_catalog):
    return render(out, firmware.inputs, contract(firmware, action_catalog), control_fields(firmware),
                  'checked control IDs, control links, body controls, and menu facts')


# Firmware whose XPP binding catalog comes from its own checked declaration
# beside this file, with the source note of its generated tables.
SELECTED_FIRMWARE = {
    'xe3-132': 'selected X-E3 scanner and stock menu records',
    'xt3-511': 'the X-T3 body catalog, control IDs, captured menu tree and stock menu tables',
}


def generate_selected(out, target, action_catalog):
    firmware_id = target['firmware']
    if firmware_id == 'xe3-132':
        from decomp.mods.lib.bindings.xpp import xe3
        inputs, bindings = xe3.contract(target, _provider_identities(action_catalog), STOCK_ACTION_LABELS,
                                        stock_fn_functions)
    elif firmware_id == 'xt3-511':
        from decomp.mods.lib.bindings.xpp import xt3
        from decomp.mods.lib.resources.stock_choice_inputs import StockInputs
        selected = StockInputs(firmware_id)
        providers = _provider_identities(action_catalog, selected.json(xt3.DECLARATION).get('triggers', ()))
        inputs, bindings = xt3.contract(selected, providers, STOCK_ACTION_LABELS)
    else:
        raise ValueError('No selected XPP binding declaration for ' + firmware_id)
    schema = CONTROLS_SCHEMA.read_bytes()
    inputs[str(CONTROLS_SCHEMA.relative_to(registry.ROOT))] = sha256(schema).hexdigest()
    return render(out, inputs, bindings, _control_fields(json.loads(schema)), SELECTED_FIRMWARE[firmware_id])


def render(out, inputs, bindings, fields, source_note):
    controls, key_rows, triggers, actions, drive_values, stock_functions = bindings
    declared = {row['id'] for row in controls}
    # The DRIVE action exists where the body declares drive values (the X-T20); elsewhere a drive
    # dial is an ordinary position control.
    drive = bool(drive_values)
    if drive and 'drive_dial' not in declared:
        raise ValueError('Drive values without a drive dial')
    # The menu's own rows: stock's Fn list assigns the other buttons.
    dial_rows = [row for row in controls
                 if row['kind'] != 'button' or row['id'] in ('command_control_press', 'command_dial_press')]
    stock_choices = [action["id"].upper() for action in actions] + (['DRIVE'] if drive else [])
    # Each position control's unsaved notches take one action's declared values (ISO on the
    # X-T20 and X-E3; each dial's own native action on the X-T3), and that action may name the
    # notch stock reads while the control is bound to it.
    defaults, default_bindings, stock_positions = {}, {}, {}
    for action in actions:
        for control, keys in action.get('position_defaults', {}).items():
            if control in defaults:
                raise ValueError('Position control has defaults from two actions: ' + control)
            defaults[control], default_bindings[control] = keys, action['binding']
        stock_positions.update(action.get('position_stock', {}))
    positions = max((len(row['keys']) for row in controls if row['kind'] == 'position'), default=0)
    picker_count = len(actions)
    value_capacity = max((max(len(action['values']) for action in actions),
                          len(drive_values) + DRIVE_MODE_CAPACITY, 1))
    header = [
        f'/* Generated from {source_note}. */',
        '#ifndef XPP_BINDINGS_CATALOG_H', '#define XPP_BINDINGS_CATALOG_H',
        '#include "fujimod_actions.h"', '#include "fujimod_bindings.h"', '#include "x70_menu_buttons.h"',
        'enum { FUJIMOD_CONTROL_POSITION = 1, FUJIMOD_CONTROL_TURNING = 2, FUJIMOD_CONTROL_BUTTON = 3 };',
        '/* press_only: a button stock sends without a release. */',
        'struct fujimod_control { unsigned char kind, count, press_only; const unsigned short *keys; const char *const *positions; unsigned short decrease, increase; };',
        '/* A stock value: its key, saved name, literal text (numbers only) and the',
        ' * stock caption resource id stock draws for it (0 when text is set). */',
        'struct fujimod_stock_value { unsigned int key; const char *name, *text; unsigned int caption; };',
        '/* One checked stock picker: its setting, its values and their captions (none for a live',
        ' * action, whose values the stock adapter reads when they are used). */',
        'struct fujimod_stock_action { int binding; unsigned int setting, count; unsigned char directional, profile_row; const char *label; const struct fujimod_stock_value *values; };',
        f'#define FUJIMOD_CONTROL_COUNT {len(controls)}',
        f'#define FUJIMOD_BINDING_POSITION_COUNT {positions}',
        'extern const struct fujimod_control fujimod_controls[FUJIMOD_CONTROL_COUNT];',
        'extern const char *const *const fujimod_control_positions[FUJIMOD_CONTROL_COUNT];',
        'extern const unsigned int *const fujimod_control_defaults[FUJIMOD_CONTROL_COUNT];',
        '/* The binding whose values fujimod_control_defaults holds, and the notch stock reads',
        ' * while the control is bound to it (-1: none declared). */',
        'extern const int fujimod_control_default_bindings[FUJIMOD_CONTROL_COUNT];',
        'extern const signed char fujimod_control_stock_positions[FUJIMOD_CONTROL_COUNT];',
        '/* How many of a position control\'s key rows are native notches (no saved position; stock reads them). */',
        'extern const unsigned char fujimod_control_native_counts[FUJIMOD_CONTROL_COUNT];',
        f'#define FUJIMOD_STOCK_ACTION_COUNT {len(stock_choices)}',
        f'#define FUJIMOD_STOCK_PICKER_COUNT {picker_count}',
        '/* Stock actions whose values the body supplies when they are used (fujimod_stock_live_action_ops). */',
        f'#define FUJIMOD_STOCK_LIVE_ACTIONS {sum(1 for action in actions if action.get("live"))}',
        f'#define FUJIMOD_BINDING_VALUE_CHOICES {value_capacity}',
        'extern const struct fujimod_stock_action fujimod_stock_actions[FUJIMOD_STOCK_PICKER_COUNT];',
        'extern const struct fujimod_action fujimod_stock_action_instances[FUJIMOD_STOCK_PICKER_COUNT];',
        'extern const struct fujimod_action_ops fujimod_stock_action_ops;',
        'extern const struct fujimod_action_ops fujimod_stock_live_action_ops;',
        '#define FUJIMOD_BINDING_POSITION_ROWS(X) ' + ' '.join(f'X({index});' for index in range(positions)),
        '#define FUJIMOD_BINDING_MENU_FIRST_KEY X70_BUTTON_MENU_FIRST_KEY',
        '#define FUJIMOD_CURATED_STOCK_ACTIONS(X) ' + ' '.join(f'X({name})' for name in stock_choices),
        f'#define FUJIMOD_BINDING_HAS_DRIVE {int(drive)}',
        # DRIVE belongs to the drive dial alone; the drive dial offers DEFAULT and DRIVE.
        '#define FUJIMOD_BINDING_CHOICE_ALLOWED(control, binding) ' + (
            '((binding) == FUJIMOD_BINDING_STOCK || '
            '(((control) == FUJIMOD_CONTROL_DRIVE_DIAL) == ((binding) == FUJIMOD_BINDING_DRIVE)))'
            if drive else '1'),
        '#define FUJIMOD_BINDING_DRIVE_VALUES(X) ' + ' '.join(
            f'X({value["key"]}, {json.dumps(value["name"])}, {json.dumps(value["caption"])}, '
            f'{int(value["target"])})'
            for value in drive_values),
        f'#define FUJIMOD_BINDING_DRIVE_MODE_CAPACITY {DRIVE_MODE_CAPACITY}',
        f'#define FUJIMOD_BINDING_STOCK_REFRESH {STOCK_REFRESH:#x}u',
        '#define FUJIMOD_XPP_PROVIDER_ACTIONS(X) ' + ' '.join(f'X({name.upper()})' for name in triggers),
        '#define FUJIMOD_CONTROL_FIELDS(X) ' + ' '.join(
            f'X({row["id"].upper()}, {row["id"]})' for row in controls),
        '#define FUJIMOD_POSITION_FIELDS(X) ' + ' '.join(
            f'X({row["id"].upper()}, {row["id"]})' for row in controls if row['kind'] == 'position'),
        '#define FUJIMOD_TURNING_FIELDS(X) ' + ' '.join(
            f'X({row["id"].upper()}, {row["id"]})' for row in controls if row['kind'] == 'turning'),
        '#define FUJIMOD_BUTTON_FIELDS(X) ' + ' '.join(
            f'X({row["id"].upper()}, {row["id"]})' for row in controls if row['kind'] == 'button'),
        '#define FUJIMOD_CONTROL_KEY_ROWS(X) ' + ' '.join(
            f'X({field.upper()}, {key})' for field, key in key_rows),
        '#define FUJIMOD_BINDING_DIAL_MENU_ROWS(X) ' + ' '.join(
            f'X({row["id"]}, {row["id"].upper()}, {index + 1}, {json.dumps(row["label"])}, {row["kind"].upper()})'
            for index, row in enumerate(controls) if row in dial_rows),
        '#define FUJIMOD_BINDING_MENU_ROWS(X) ' + ' '.join(
            f'X({row["id"]}, {row["id"].upper()}, {index + 1}, {json.dumps(row["label"])}, {row["kind"].upper()})'
            for index, row in enumerate(controls)),
        'static const struct x70_setting_choice fujimod_binding_choices[] = {',
        '    {"stock", FUJIMOD_BINDING_STOCK},',
    ]
    header.extend(f'    {{{json.dumps(action["id"])}, {action["binding"]}}},' for action in actions)
    if drive:
        header.append('    {"drive", FUJIMOD_BINDING_DRIVE},')
    header.append('};')
    # No declared Fn list (the X-T3): the body offers no button as another button.
    if stock_functions is None:
        stock_functions = [control for control, _ in key_bindings()]
    header += key_binding_macros(controls, dial_rows, stock_functions)
    for index, row in enumerate(controls):
        header.append(f'#define FUJIMOD_CONTROL_{row["id"].upper()} {index}')
    for identifier in sorted(fields.keys() - declared):
        header.append(f'#define FUJIMOD_CONTROL_{identifier.upper()} FUJIMOD_CONTROL_COUNT')
    header.extend(['#endif', ''])

    source = [f'/* Generated from {source_note}. */',
              '#include "bindings_catalog.h"', '#include "fujimod_controls.h"']
    position_labels = []
    for row in controls:
        display = '0'
        if row['kind'] == 'position':
            source.append(f'static const unsigned short keys_{row["id"]}[] = {{' +
                          ', '.join(str(key) for key in row['keys']) + '};')
            source.append(f'static const char *const names_{row["id"]}[] = {{' +
                          ', '.join(json.dumps(name) for name in row['positions']) + '};')
            display = 'names_' + row['id']
            captions = row.get('captions')
            if drive and row['id'] == 'drive_dial':
                captions = [DRIVE_ACTION_VALUES[position][1] for position in row['positions']]
            if captions:
                display = 'display_' + row['id']
                source.append(f'static const char *const {display}[] = {{' +
                              ', '.join(json.dumps(caption) for caption in captions) + '};')
            if row['id'] in defaults:
                source.append(f'static const unsigned int defaults_{row["id"]}[] = {{' +
                              ', '.join(str(key) for key in defaults[row['id']]) + '};')
        position_labels.append(display)
    source.append('const struct FM_Control fujimod_control_catalog[] = {')
    for row, labels in zip(controls, position_labels, strict=True):
        count = len(row.get('positions', ()))
        source.append(f'    {{{json.dumps(row["id"])}, {json.dumps(row["label"])}, '
                      f'FM_ControlKind_{row["kind"].upper()}, {count}, {labels}}},')
    source.extend(['};', f'const unsigned int fujimod_control_catalog_count = {len(controls)};'])
    source.append('const struct fujimod_control fujimod_controls[FUJIMOD_CONTROL_COUNT] = {')
    for row in controls:
        if row['kind'] == 'position':
            source.append(f'    {{FUJIMOD_CONTROL_POSITION, {len(row["keys"])}, 0, keys_{row["id"]}, names_{row["id"]}, 0, 0}},')
        elif row['kind'] == 'turning':
            source.append(f'    {{FUJIMOD_CONTROL_TURNING, 0, 0, 0, 0, {row["decrease"]}, {row["increase"]}}},')
        else:
            source.append(f'    {{FUJIMOD_CONTROL_BUTTON, 0, {int(row.get("press_only", False))}, 0, 0, 0, {row["key"]}}},')
    source += ['};',
               'const char *const *const fujimod_control_positions[FUJIMOD_CONTROL_COUNT] = {' +
               ', '.join(position_labels) + '};',
               'const unsigned int *const fujimod_control_defaults[FUJIMOD_CONTROL_COUNT] = {' +
               ', '.join('defaults_' + row['id'] if row['id'] in defaults else '0'
                         for row in controls) +
               '};',
               'const int fujimod_control_default_bindings[FUJIMOD_CONTROL_COUNT] = {' +
               ', '.join(default_bindings.get(row['id'], 'FUJIMOD_BINDING_STOCK') for row in controls) + '};',
               'const signed char fujimod_control_stock_positions[FUJIMOD_CONTROL_COUNT] = {' +
               ', '.join(str(stock_positions.get(row['id'], -1)) for row in controls) + '};',
               'const unsigned char fujimod_control_native_counts[FUJIMOD_CONTROL_COUNT] = {' +
               ', '.join(str(len(row.get('native_keys', ()))) for row in controls) + '};', '']
    for action in actions:
        if action.get('live'):
            if action['values']:
                raise ValueError(action['id'] + ' is a live action with static values')
            continue
        source.append(f'static const struct fujimod_stock_value stock_values_{action["id"]}[] = {{')
        source.extend(f'    {{{value["key"]}, {json.dumps(value["name"])}, '
                      f'{json.dumps(value["text"]) if value["text"] is not None else "0"}, '
                      f'{value["caption"]}}},'
                      for value in action['values'])
        source.append('};')
    source.append('const struct fujimod_stock_action fujimod_stock_actions[FUJIMOD_STOCK_PICKER_COUNT] = {')
    for action in actions:
        source.append(f'    {{{action["binding"]}, {action["setting"]}, {len(action["values"])}, '
                      f'{action["directional"]}, {int(action.get("profile_row", action["id"] == "iso"))}, '
                      f'{json.dumps(action["label"])}, '
                      f'{"0" if action.get("live") else "stock_values_" + action["id"]}}},')
    source.append('};')
    source.append('const struct fujimod_action fujimod_stock_action_instances[FUJIMOD_STOCK_PICKER_COUNT] = {')
    source.extend('    {&fujimod_stock_%saction_ops, %d},' % ('live_' if action.get('live') else '', action['directional'])
                  for action in actions)
    source.append('};')

    out.mkdir(parents=True, exist_ok=True)
    (out / 'bindings_catalog.h').write_text('\n'.join(header))
    (out / 'bindings_catalog.c').write_text('\n'.join(source))
    for path in (Path(__file__), HERE.parent / 'gen_catalog.py', HERE.parent / 'key_bindings.def', action_identities.PATH, Path(action_identities.__file__)):
        inputs[str(path.relative_to(registry.ROOT))] = sha256(path.read_bytes()).hexdigest()
    return inputs
