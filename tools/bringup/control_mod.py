"""Selected shared control documents and separate mod/observation contracts."""
from pathlib import Path
import json

from tools import stock_facts

ROOT = Path(__file__).resolve().parents[2]


def lens_controls(physical):
    """Controls whose positions are mounted-lens ring values, not body keys."""
    def positions(control):
        behavior = control.get('behavior') or {}
        return behavior.get('motion', behavior).get('positions', [])
    return {identifier for identifier, control in physical['controls'].items()
            if any((position.get('key') or {}).get('kind') == 'lens_aperture_ring'
                   for position in positions(control))}


def documents(firmware_id, read=None):
    """Load the body's physical vocabulary and this firmware's located inputs."""
    from tools import catalog_records, firmware_registry as registry
    read = read or (lambda path: json.loads(path.read_text()))
    entry = registry.load(firmware_id)
    records = catalog_records.firmware_records()
    if firmware_id not in records:
        raise ValueError(f'{firmware_id}: one shared firmware document required')
    path = records[firmware_id][0] / 'firmware.json'
    firmware = read(path)
    if firmware['update']['sha256'] != entry['source']['sha256']:
        raise ValueError('Shared controls differ from selected firmware')
    physical = read(catalog_records.body_directory(firmware['body_id']) / 'controls.json')
    ids = read(path.with_name('control-ids.generated.json'))
    if ids['firmware_id'] != firmware_id or physical['body_id'] != firmware['body_id']:
        raise ValueError('Shared control document identity differs')
    links_path = path.with_name('control-links.json')
    if links_path.is_file():
        # Record the linked input as a build dependency and check that the
        # installed resolver sees the same documents as this checkout.
        from fujimod.emulator.catalog import resolve_reference
        links = {row['id']: row for row in read(links_path)['inputs']}
        selected = resolve_reference(firmware['body_id'], firmware_id)
        linked = selected['control_ids']
        expected_rows = [
            dict(row, **{key: value for key, value in links.get(row['id'], {}).items()
                         if key in ('target', 'electrical')})
            for row in ids['inputs']
        ]
        if (selected['firmware'] != firmware or selected['physical_controls'] != physical
                or linked != dict(ids, inputs=expected_rows)):
            raise ValueError('Resolved controls differ from the checked catalog documents')
        ids = linked
    return physical, ids


def path(firmware_id):
    return stock_facts.ledger_file(firmware_id, 'control-mod.generated.json')


def observations_path(firmware_id):
    return stock_facts.ledger_file(firmware_id, 'control-observations.generated.json')


def load_static(firmware_id, read=None):
    """Load static mod facts validated against the selected shared control map."""
    from tools import firmware_registry as registry
    from copy import deepcopy
    read = read or (lambda path: json.loads(path.read_text()))
    value = deepcopy(read(path(firmware_id)))
    if (value['firmware_id'] != firmware_id or
            value['firmware_sha256'] != registry.load(firmware_id)['source']['sha256']):
        raise ValueError('Control mod contract differs from selected firmware')
    physical, ids = documents(firmware_id, read)
    owned = {}
    for row in ids['inputs']:
        identifier = row['target'].get('control_id')
        if identifier is not None:
            owned.setdefault(identifier, set()).add(row['event'])
    for control in value['controls']:
        identifier = control['id']
        events = ({n['key'] for n in control['notches']} if control['kind'] == 'position' else
                  {control['key']} if control['kind'] == 'button' else
                  {control[side]['key'] for side in ('decrease', 'increase')})
        if 'push' in control:events.add(control['push']['key'])
        if identifier not in physical['controls'] or not events <= owned.get(identifier, set()):
            raise ValueError('Control mod facts differ from shared control inputs: ' + identifier)
    return value


def load(firmware_id, read=None):
    """Join static mod facts with independently recorded execution observations."""
    from tools import firmware_registry as registry
    read = read or (lambda path: json.loads(path.read_text()))
    value = load_static(firmware_id, read)
    observed = read(observations_path(firmware_id))
    if (observed['firmware_id'] != firmware_id or
            observed['firmware_sha256'] != registry.load(firmware_id)['source']['sha256']):
        raise ValueError('Control mod contract differs from selected firmware')
    controls = {c['id']: c for c in value['controls']}
    if observed['controls'].keys() - controls.keys():
        raise ValueError('Observations name an unavailable shared control')
    for identifier, observation in observed['controls'].items():
        controls[identifier]['observed'] = observation
    assignments = {a['setting']: a for a in value['assignment_settings']}
    for setting, observation in observed['assignment_settings'].items():
        assignment = assignments[setting]
        assignment['drives'] = observation['drives']
        choices = {c['value']: c for c in assignment['choices']}
        for choice in observation['choices']:
            choices[choice['value']].update({k: v for k, v in choice.items() if k != 'value'})
    if 'observed_with' in observed:  # published observations leave the recording's description out
        value['observed_with'] = observed['observed_with']
    return value


# The controls.dial settings call a body's rear command dial `command_dial`.
SETTINGS_IDS = {'rear_command_dial': 'command_dial'}


def binding_controls(catalog):
    """Name controls by their settings field; `control_id` is the physical control when they differ.

    Independent press assignments belong to a shared dial's press action."""
    from copy import deepcopy
    result = deepcopy(catalog)
    for control in list(result['controls']):
        physical = control['id']
        if physical in SETTINGS_IDS:
            control.update(id=SETTINGS_IDS[physical], control_id=physical)
        if 'push' in control:
            result['controls'].append(dict(id=control['id'] + '_press',
                control_id=physical, action='press', kind='button', bindable=True, **control['push']))
    return result
