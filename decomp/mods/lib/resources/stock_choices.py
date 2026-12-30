"""Target stock choices discovered from the menu graph and physical controls.

The shared .def contains exclusions and metadata overrides, never an allowlist.
All addresses come from the checked firmware registry and control catalog.
"""
from functools import lru_cache
from hashlib import sha256
import json
from pathlib import Path
import re
import struct
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[3]
POLICY = HERE.parent/'bindings/stock_actions.def'
CURATION = HERE.parent/'bindings/curated_actions.def'
MAX_CHOICES = 999
from decomp.mods.lib.settings import action_identities
from tools import discover_controls as discover
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs, StockInputError


def _words(firmware, address, count):
    return struct.unpack('<'+'I'*count, firmware.read(address, count*4))


def rows(firmware, node):
    # The native descriptor fixes the record width; callers read words by index.
    record_bytes = firmware.fact('menu_tree')['descriptor']['record_bytes']
    words = record_bytes // 4
    result = []
    for index in range(1024):
        key, child = _words(firmware, node[6]+index*8, 2)
        if (key, child) == (discover.MENU_END, 0):
            return result
        record = _words(firmware, node[7]+index*record_bytes, words) if node[7] else (0,)*words
        result.append(dict(key=key, child=child, record=record))
    raise StockInputError('Unterminated stock choice node')


@lru_cache(maxsize=None)
def inputs(firmware_id):
    return StockInputs(firmware_id)


@lru_cache(maxsize=None)
def menu_graph(firmware_id):
    return inputs(firmware_id).graph


def policy():
    text = re.sub(r'/\*.*?\*/', '', POLICY.read_text(), flags=re.S)
    excluded, prefixes, names, ordering, synthetic = {}, [], {}, {}, []
    rules = (
        ('exclude', r'STOCK_EXCLUDE\((UI_SETP_\w+), "([^"\n]+)"\)'),
        ('prefix', r'STOCK_EXCLUDE_PREFIX\("([^"]+)", "([^"\n]+)"\)'),
        ('name', r'STOCK_NAME\((UI_SETP_\w+), ([A-Z][A-Z0-9_]*)\)'),
        ('order', r'STOCK_ORDER\(([A-Z][A-Z0-9_]*), (DIRECTIONAL|CYCLIC)\)'),
        ('synthetic', r'STOCK_SYNTHETIC\(([A-Z][A-Z0-9_]*), (UI_SETP_\w+), (DIRECTIONAL|CYCLIC), "([^"\n]+)"\)'),
    )
    seen = set()
    for line_number, line in enumerate(text.splitlines(), 1):
        line = line.strip()
        if not line:
            continue
        for kind, pattern in rules:
            match = re.fullmatch(pattern, line)
            if match:
                values = match.groups()
                identity = (kind, _identifier(values[0]) if kind=='order' else values[0])
                if identity in seen:
                    raise ValueError(f'Duplicate stock action policy directive: {identity}')
                seen.add(identity)
                if kind=='exclude':excluded[values[0]]=values[1]
                elif kind=='prefix':prefixes.append(values)
                elif kind=='name':names[values[0]]=values[1]
                elif kind=='order':ordering[values[0]]=values[1]
                else:synthetic.append(values)
                break
        else:
            raise ValueError(f'Malformed stock action policy at line {line_number}: {line}')
    return excluded, prefixes, names, ordering, synthetic


def _identifier(value):
    return re.sub(r'(?<=[A-Za-z])(?=[0-9])|(?<=[0-9])(?=[A-Za-z])', '_', value)


def curated_names():
    """One reviewed user-facing list; never a discovery filter."""
    text = re.sub(r'/\*.*?\*/', '', CURATION.read_text(), flags=re.S)
    result = {'stock': [], 'mod': [], 'labels': {}}
    for line in text.splitlines():
        if not line.strip():
            continue
        match = re.fullmatch(r'CURATED_(STOCK|MOD)\(([A-Z][A-Z0-9_]*)(?:, ("[^"\n]+"))?\)', line.strip())
        if match is None:
            raise StockInputError('Malformed curated action: '+line)
        kind, name = match[1].lower(), match[2].lower()
        if name in result['stock'] or name in result['mod']:
            raise StockInputError('Duplicate curated action: '+name)
        result[kind].append(name)
        if match[3]:
            if kind!='stock':
                raise StockInputError('Mod actions own their captions: '+name)
            result['labels'][name]=json.loads(match[3])
    return result


def curated(firmware_id):
    actions = {action['id']: action for action in catalog(firmware_id)}
    policy = curated_names()
    names = policy['stock']
    # Curation is shared; a body exposes only positively located actions.
    # Validate spelling against the maintained identity vocabulary. This is
    # name admission, not evidence that this body implements the action.
    identities=action_identities.load()
    known=set(identities['known_stock_names'])
    unknown = set(names)-known
    if unknown:
        raise StockInputError('Unknown curated stock actions: '+', '.join(sorted(unknown)))
    for path in (CURATION, POLICY, Path(__file__), action_identities.PATH,
                 Path(action_identities.__file__)):
        inputs(firmware_id).inputs[str(path.relative_to(ROOT))]=sha256(path.read_bytes()).hexdigest()
    result=[]
    hidden=inputs(firmware_id).profile.get('permanently_hidden_choices',{})
    for name in sorted(names):
        if name not in actions or actions[name].get('fields'):continue
        if name not in identities['stock_names']:
            raise StockInputError('Located stock action has no allocated identity: '+name)
        action=actions[name]
        if rule:=hidden.get(action['setting_name']):
            keys=set(rule['keys'])
            if not keys<={value['key'] for value in action['values']}:
                raise StockInputError('Permanently hidden native key absent from discovered choices')
            action=dict(action,excluded_keys=rule['keys'],
                values=[value for value in action['values'] if value['key'] not in keys])
        if name in policy['labels']:action=dict(action,label=policy['labels'][name],caption=0)
        result.append(action)
    return result


def _numeric_order(numbers):
    # A finite, distinct, monotonic numeric display column is a quantity.
    # Two-state named switches remain cyclic. Mixed/sentinel columns are names.
    return len(numbers) > 2 and all(n is not None for n in numbers) and (
        all(a < b for a, b in zip(numbers, numbers[1:])) or
        all(a > b for a, b in zip(numbers, numbers[1:])))


def _display_numbers(firmware, setting, keys):
    table_contract=firmware.document['facts'].get('menu_symbol_tables',{}).get('value') or {}
    base=table_contract.get('code_base') or firmware.symbol('ui_setting_code_tables')
    table = firmware.word(base+setting*4)
    if not table:
        return [None]*len(keys)
    codes = []
    for index in range(1024):
        record = struct.unpack('<4i', firmware.read(table+index*16, 16))
        if record[:3] == (65535,)*3:
            break
        codes.append(record[3])
    else:
        raise StockInputError(f'Unterminated setting code table {setting:#x}')
    return [codes[key] if key < len(codes) and codes[key] != 0x7ffffffe else None for key in keys]


def _literal_number(firmware, resource):
    if not firmware.supplementary['last_id'] < resource < firmware.profile['literal_limit']:
        return None
    raw=bytearray()
    try:
        for index in range(64):
            byte=firmware.read(resource+index,1)[0]
            if not byte:
                text=raw.decode('ascii')
                return float(text) if re.fullmatch(r'[+-]?\d+(?:\.\d+)?',text) else None
            raw.append(byte)
    except (KeyError,ValueError,UnicodeError):
        pass
    return None


def _caption(graph, pointer, last_caption):
    incoming = graph.incoming.get(pointer, [])
    for parent, key in incoming:
        row = graph.row(parent, key)
        for resource in reversed(row['record'][:2]):
            if 0 < resource <= last_caption:
                return resource
    return 0


def _physical_choices(firmware, names):
    controls = firmware.controls()
    inputs = firmware.physical_positions()
    positions = {int(record, 0) if isinstance(record, str) else record: (item, position) for item in inputs
                 for position in item['positions'] for record in position['records']}
    position_order = {int(record, 0) if isinstance(record, str) else record:index for item in inputs
                      for index,position in enumerate(item['positions']) for record in position['records']}
    result = []
    for control in controls['controls']:
        observed = control.get('observed', {})
        notches = observed.get('notches', {})
        applied = {setting for row in notches.values() for setting in row.get('applied', [])}
        if control['kind'] != 'position' or not control['bindable'] or not applied:
            continue
        if len(applied) != 1:
            raise StockInputError(f'{control["id"]}: ambiguous stock setting ownership {sorted(applied)}')
        if control['id'] not in firmware.profile['physical_controls']:
            raise StockInputError('Physical action lacks a presentation contract: '+control['id'])
        setting_name = applied.pop()
        if setting_name not in names:raise StockInputError('Physical action setting unavailable: '+setting_name)
        values = []
        input_names = set()
        labels = set()
        for notch in control['notches']:
            address=int(notch['record'],0)
            if address not in positions:raise StockInputError('Physical position presentation unavailable: '+notch['name'])
            item, position = positions[address]
            input_names.add(item['id'])
            labels.add(item['label'])
            observation = notches.get(notch['name'], {})
            # Some endpoints cause only a mode transition. Apply still takes
            # its argument from this same stock observation contract; flags
            # carry the physical value, including A/T/B and numeric groups.
            apply_key = observation.get('applied_values', {}).get(setting_name, 0)
            label = position['label']
            number = notch.get('value')
            quantity = re.fullmatch(r'([+-]?\d+(?:\.\d+)?) [A-Z]+', label)
            if quantity:
                # The action title supplies the quantity; native Q/Fn columns
                # use the value, without a repeated unit or decimal zeros.
                label = quantity[1]
                if '.' in label:label = label.rstrip('0').rstrip('.')
                if number is None:number = float(quantity[1])
            printed = position['label']
            if len(printed) <= 3 and printed.isupper():
                label = printed
            values.append(dict(key=notch['key'], apply_key=apply_key, flag=notch['key'],
                               caption=0, text=label, number=number, position=position_order[int(notch['record'], 0)], primary=0, secondary=0,
                               name=str(notch['key'])))
        if len(input_names) != 1 or len(labels) != 1:
            raise StockInputError(f'{control["id"]}: ambiguous physical input identity')
        identifier = input_names.pop().upper()
        # Follow the printed/native position order, rather than flag numbers.
        values.sort(key=lambda value: value['position'])
        result.append(dict(id=identifier.lower(), identifier=identifier,
            setting_name=setting_name, setting=names[setting_name], label=labels.pop().upper(),
            caption=0, source='dial', control=control['id'],
            ordering='DIRECTIONAL' if any(v['number'] is not None for v in values) else 'CYCLIC',
            values=values))
    return result


def apply_action_modes(actions, setting_names, modes):
    """Resolve declared action prerequisites through the selected target names."""
    if not isinstance(modes,dict):
        raise StockInputError('Action mode prerequisites must be a named map')
    actions_by_id={action['id']:action for action in actions}
    if set(modes)-set(actions_by_id):
        raise StockInputError('Action mode prerequisite has no discovered action')
    resolved=[]
    for identifier,mode in modes.items():
        if (not isinstance(mode,dict) or set(mode)!={'setting','key'}
                or not isinstance(mode['setting'],str) or mode['setting'] not in setting_names
                or type(mode['key'])is not int or not 0<=mode['key']<2**32):
            raise StockInputError('Action mode prerequisite requires a target setting and key')
        values=actions_by_id[identifier]['values']
        if any(value.get('mode_setting')for value in values):
            raise StockInputError('Action mode prerequisite conflicts with a choice mode')
        resolved.append((values,setting_names[mode['setting']],mode['key']))
    for values,setting,key in resolved:
        for value in values:value.update(mode_setting=setting,mode_key=key)


@lru_cache(maxsize=None)
def popup_pins(firmware_id):
    """Fn popups the target's native roots name: setting code -> popup pointer.

    A setting can own several kind-4 popups; the stock Fn view draws the one its
    native root holds. The root's own node words must carry that root index,
    kind 4 and the setting, so each pin is proved against the target ROM."""
    firmware = inputs(firmware_id)
    codes = {name: setting for setting, name in firmware.setting_names.items()}
    pins = {}
    for name, root in firmware.profile.get('native_popup_roots', {}).items():
        pointer = firmware.graph.roots[root] if 0 <= root < len(firmware.graph.roots) else 0
        setting = codes.get(name)
        if (setting is None or pointer not in firmware.graph.nodes
                or firmware.native_node(pointer)[:3] != (root, 4, setting)):
            raise StockInputError(f'Native popup pin {name} -> root {root} is not that setting kind-4 popup')
        pins[setting] = pointer
    return pins


@lru_cache(maxsize=None)
def catalog(firmware_id):
    firmware = inputs(firmware_id)
    setting_names = firmware.setting_names
    names = {name: setting for setting, name in setting_names.items()}
    graph = firmware.graph
    last_caption=firmware.supplementary['last_id']
    excluded, prefixes, renames, ordering, synthetic = policy()
    candidates = {}
    for pointer, node in sorted(graph.nodes.items()):
        if node['setting'] == 5 or not node['rows']:
            continue
        if node['kind'] != 4 and any(row['child'] for row in node['rows']):
            continue
        if len(node['rows']) < 2:
            continue
        name = setting_names.get(node['setting'])
        if name is None:
            raise StockInputError(f'Choice popup {pointer:#x} lacks a setting name')
        if name in excluded or any(name.startswith(prefix) for prefix, _ in prefixes):
            continue
        # Prefer the dedicated Fn popup; otherwise the ordinary leaf picker.
        prior = candidates.get(node['setting'])
        if prior is None or (node['kind'] == 4 and prior[1]['kind'] != 4):
            candidates[node['setting']] = (pointer, node)
    for setting, pointer in popup_pins(firmware_id).items():
        candidates[setting] = (pointer, graph.nodes[pointer])
    qpointer = firmware.symbol('ui_qfn_catalog_node')
    qnodes = {}
    if firmware.fact('menu_tree')['descriptor']['size'] == 36:
        qnode = firmware.native_node(qpointer)
        for row in rows(firmware, qnode):
            node = firmware.native_node(row['child'])
            qnodes[node[2]] = {v['key']: v['record'] for v in rows(firmware, node)}
    else:
        # Host-only presentation read through the located descriptor (X30/X-T1
        # 44-byte nodes); the compiled native Q/Fn ABI is not claimed.
        if qpointer not in graph.nodes:
            raise StockInputError('Native Q catalog is not a located menu node')
        for row in graph.nodes[qpointer]['rows']:
            node = graph.nodes.get(row['child'])
            if node is None:
                raise StockInputError(f'Native Q catalog child {row["child"]:#x} is not located')
            qnodes[node['setting']] = {v['key']: v['record'] for v in node['rows']}
    actions = []
    for setting, (pointer, node) in sorted(candidates.items()):
        setting_name = setting_names[setting]
        identifier = _identifier(renames.get(setting_name, setting_name.removeprefix('UI_SETP_')))
        numbers = _display_numbers(firmware, setting, [row['key'] for row in node['rows']])
        literal_numbers = [_literal_number(firmware, row['record'][1] or row['record'][0]) for row in node['rows']]
        if all(number is not None for number in literal_numbers):
            numbers = literal_numbers
        values = []
        for row, number in zip(node['rows'], numbers):
            key, record = row['key'], row['record']
            qrecord = qnodes.get(setting, {}).get(key, (0, 0))
            caption = record[1] or record[0]
            values.append(dict(key=key, apply_key=key, flag=0, caption=caption,
                text=str(number) if not caption and number is not None else None,
                number=number, primary=qrecord[0], secondary=qrecord[1], name=str(key)))
        actions.append(dict(id=identifier.lower(), identifier=identifier,
            setting_name=setting_name, setting=setting, source='menu', control=None,
            label=identifier.replace('_', ' '), caption=(_caption(graph, pointer,last_caption) or next((_caption(graph, p,last_caption) for p, n in graph.nodes.items()
                if n['setting']==setting and _caption(graph, p,last_caption)), 0)),
            ordering='DIRECTIONAL' if _numeric_order(numbers) else 'CYCLIC', values=values))
        # Some Fn descriptors look like finite pickers but each row opens a
        # different setting. Those rows name fields, not values of the parent.
        # Retain the group in discovery; it cannot be a set/next/previous action.
        children = [graph.nodes.get(row['child']) for row in node['rows']]
        if (all(child is not None for child in children)
                and len({child['setting'] for child in children}) == len(children)
                and all(child['setting'] != setting for child in children)):
            actions[-1]['fields'] = [child['setting'] for child in children]
    actions += _physical_choices(firmware, names)
    for identifier, setting_name, direction, label in synthetic:
        if setting_name not in names:raise StockInputError('Composite stock action setting unavailable: '+setting_name)
        if identifier == 'DRIVE':
            if 'drive_variants' not in firmware.profile:
                continue  # This target has not declared its composite drive modes.
            variants = firmware.profile['drive_variants']
            if not isinstance(variants,list) or len(set(variants))!=len(variants) or set(variants)-names.keys():
                raise StockInputError('Full DRIVE requires located mode variants')
            nodes = [(p,n) for p,n in graph.nodes.items() if n['setting']==names[setting_name]]
            if not nodes:
                raise StockInputError('Full DRIVE menu unavailable')
            _, node = max(nodes, key=lambda pair:len(pair[1]['rows']))
            values = []
            seen_variants = set()
            for row in node['rows']:
                child = graph.nodes[row['child']]
                variant = setting_names[child['setting']] in variants
                leaves = child['rows'] if variant else [row]
                if variant:
                    seen_variants.add(setting_names[child['setting']])
                for leaf in leaves:
                    key = (row['key']<<16 | leaf['key']) if variant else row['key']
                    values.append(dict(key=key,apply_key=row['key'],flag=0,
                        mode_setting=child['setting'] if variant else 0,
                        list_setting=child['setting'],
                        mode_key=leaf['key'] if variant else 0,
                        caption=leaf['record'][1] or leaf['record'][0],text=None,number=None,
                        primary=0,secondary=0,name=str(key)))
            if seen_variants!=set(variants):
                raise StockInputError('Declared DRIVE mode variant is absent from its menu')
            actions.append(dict(id=identifier.lower(),identifier=identifier,
                setting_name=setting_name,setting=names[setting_name],label=label,
                caption=0,source='drive',control=None,ordering=direction,values=values))
            continue
        raise ValueError(f'Undefined synthetic action {identifier}')
    ids = [action['id'] for action in actions]
    if len(set(ids)) != len(ids):
        raise StockInputError('Duplicate stock choice action identity')
    for action in actions:
        action['ordering'] = {_identifier(key): value for key, value in ordering.items()}.get(
            action['identifier'], action['ordering'])
        if not 0 < len(action['values']) <= MAX_CHOICES:
            raise StockInputError(f'{action["id"]}: complete choice catalog exceeds supported popup size')
        override=firmware.profile.get('text_overrides',{}).get(action['setting_name'])
        if override:
            for value in action['values']:value['text']=override[str(value['key'])]
    apply_action_modes(actions,names,firmware.profile.get('action_modes',{}))
    return sorted(actions, key=lambda action: action['id'])
