"""Explicit release contracts, native offered choices and illustrated scenarios.

Settings use the linked inventory, never the optional documentation ``hero``.
For runtime-populated pickers, call ``observe_options(camera, guide, item)``
inside an illustrated picker step. Wrap a scenario's native action and
asserted result steps in ``with scenario(guide, name):``. Both records live in
the ordinary guide report and are checked again by the release gate.
"""
from tools.walkthroughs.card_json import card_json
from contextlib import contextmanager
from pathlib import Path

RELEASE_HERO_FLOWS = Path(__file__).with_name('release-heroes.json')


def contracts(path):
    document = card_json(Path(path).read_bytes())
    if document.get('schema') != 3 or set(document) != {'schema', 'flows'} or not isinstance(document['flows'], list):
        raise ValueError('Invalid release hero coverage contracts: '+str(path))
    flows, coverage, seen = [], {}, set()
    for flow in document['flows']:
        name, guides = flow.get('name'), flow.get('guides')
        if not isinstance(name, str) or not name.strip() or any(name == n for n, _ in flows):
            raise ValueError('Release hero flows need unique names: '+str(name))
        if (not isinstance(guides, list) or not guides
                or not all(isinstance(g, str) and g for g in guides)):
            raise ValueError(f'{name}: release hero flow needs guide identities')
        if len(set(guides)) != len(guides) or seen.intersection(guides):
            raise ValueError(f'{name}: guide listed in more than one flow')
        declared = flow.get('coverage')
        if not isinstance(declared, dict) or set(declared) != set(guides):
            raise ValueError(f'{name}: every guide needs an explicit coverage contract')
        for guide, contract in declared.items():
            validate_contract(guide, contract)
        seen.update(guides)
        coverage.update(declared)
        flows.append((name, tuple(guides)))
    if not flows:
        raise ValueError('Release hero flow list is empty')
    return flows, coverage


def release_recording_guides():
    """Every release flow's guides and recording parts. Each body runs them
    all; a guide the body's build does not offer reports why."""
    flows, coverage = contracts(RELEASE_HERO_FLOWS)
    return [recording for _, guides in flows for guide in guides
            for recording in (guide, *coverage[guide].get('parts', []))]


def validate_contract(guide, contract):
    if (not isinstance(contract, dict) or not {'settings', 'scenarios'} <= set(contract)
            or set(contract) - {'settings', 'scenarios', 'parts'}):
        raise ValueError(f'{guide}: coverage needs settings and scenarios')
    parts = contract.get('parts', [])
    if (not isinstance(parts, list)
            or any(not isinstance(part, str) or not part or part == guide for part in parts)
            or len(set(parts)) != len(parts)):
        raise ValueError(f'{guide}: recording parts need unique guide identities')
    settings, scenarios = contract['settings'], contract['scenarios']
    if not isinstance(settings, list) or not isinstance(scenarios, list) or not (settings or scenarios):
        raise ValueError(f'{guide}: empty coverage declaration')
    if (not all(isinstance(s, str) and s.strip() for s in scenarios)
            or len(set(scenarios)) != len(scenarios)):
        raise ValueError(f'{guide}: scenario postconditions need unique names')
    for setting in settings:
        if not isinstance(setting, dict) or set(setting) - {'item', 'menu', 'key', 'anchor', 'options'}:
            raise ValueError(f'{guide}: invalid setting contract')
        if 'item' in setting:
            valid = (isinstance(setting['item'], str) and '/' in setting['item']
                     and not {'menu', 'key', 'anchor'}.intersection(setting))
        else:
            valid = (isinstance(setting.get('menu'), str) and bool(setting['menu'])
                     and type(setting.get('key')) is int
                     and isinstance(setting.get('anchor', ''), str))
        if not valid or setting.get('options', 'linked') not in ('linked', 'native-offered', 'editor-sources'):
            raise ValueError(f'{guide}: setting needs an exact linked item or stock menu/key')


def setting_item(inventory, setting):
    if 'item' in setting:
        rows = [row for row in inventory.items.values() if row['identity'] == setting['item']]
        if not rows:
            # The row an image links under its action's own name, without a generated record's `_item`.
            own = setting['item'].removesuffix('_item')
            rows = [row for row in inventory.items.values() if row['identity'] == own]
    elif 'anchor' in setting and (setting['menu'] not in inventory.symbols or inventory.stock_rows):
        # An X-Processor 4 image names the row by its shared place (stock_choices.py), also when it defines the
        # stock menu's symbol: its rows are not in the image.
        rows = [row for row in inventory.stock_rows.values() if row['anchor'] == setting['anchor']]
    else:
        parent = inventory.symbols.get(setting['menu'])
        rows = [row for row in inventory.items.values()
                if parent is not None and (native := row.get('native'))
                and native['surface_name'] == 'menu'
                and (native['parent'], native['key']) == (parent, setting['key'])]
    if len(rows) != 1:
        raise ValueError('Hero setting does not resolve to one linked item: '+str(setting))
    return rows[0]


def required_options(inventory, setting):
    item = setting_item(inventory, setting)
    identity = item['identity']
    required = {pair for pair in inventory.option_requirements if pair[0] == identity}
    if not required:
        raise ValueError('Hero setting has no linked option evidence: '+identity)
    if setting.get('options') == 'editor-sources':
        from .films.catalog import compiled_catalog
        inline = item.get('inline')
        if not inline or (inline['screen'], inline['row']) != (2, 2):
            raise ValueError('Saturation-source contract does not name the linked editor control')
        required = {(identity, index) for index in range(len(compiled_catalog(inventory).editor_sources))}
        if not required <= inventory.option_requirements:
            raise ValueError('Editor sources exceed the linked option catalog')
    return required


def _offered(inventory, evidence):
    item, = [row for row in inventory.items.values() if row['identity'] == evidence['item']]
    keys, statuses = evidence['keys'], evidence['statuses']
    if (not isinstance(keys, list) or not keys or not isinstance(statuses, list)
            or evidence['row_count'] != len(keys) or len(keys) != len(statuses)
            or any(type(k) is not int for k in keys) or len(set(keys)) != len(keys)
            or any(type(s) is not int or s not in range(4) for s in statuses)):
        raise ValueError('Invalid native offered-option rows')
    picker_action = evidence.get('picker_action')
    if (picker_action is not None
            and (type(picker_action) is not int or not 0 <= picker_action <= 0xffffffff)):
        raise ValueError('Invalid compiled picker action identity')
    action_number = picker_action & 0xffff if picker_action is not None else None
    action_item = picker_action >> 16 if picker_action is not None else None
    binding_catalogs = [
        (owner, catalog, catalog.get('accepted_apply'))
        for owner, catalog in getattr(inventory, 'binding_choices', {}).items()
        if catalog.get('accepted_apply') is not None
        and catalog['accepted_apply']['function_action'] == action_number
    ] if picker_action is not None else []
    if binding_catalogs:
        if len(binding_catalogs) != 1:
            raise ValueError('Computed binding action has ambiguous compiled choice catalogs')
        function_owner, catalog, accepted = binding_catalogs[0]
        if (function_owner != accepted['function_owner']
                or item['address'] not in {control['choice_owner'] for control in accepted['controls']}):
            raise ValueError('Computed binding picker belongs to another choice owner')
        control_matches = [control for control in accepted['controls']
                           if control['function_item'] == action_item
                           and control['choice_owner'] == item['address']]
        if len(control_matches) != 1:
            raise ValueError('Computed binding picker does not match its compiled control row')
        if keys != list(range(catalog['count'])):
            raise ValueError('Computed binding picker differs from its compiled option catalog')
        pairs = {(item['identity'], index) for index in keys}
        if not pairs <= inventory.option_requirements:
            raise ValueError('Computed binding picker exceeds the exact linked catalog')
        offered = {(item['identity'], index) for index, status in zip(keys, statuses)
                   if status < 2}
        if not offered:
            raise ValueError('Computed binding picker offers no selectable options')
        return offered
    native = inventory.native_by_node.get(evidence['pointer'])
    fn_view = inventory.symbols.get('x70_qfn_fn_view')
    fn_picker = fn_view is not None and evidence['pointer'] == fn_view
    if fn_picker:
        from tools.focalized_ui.fn_picker import FOCAL_FN_PICKER
        observation = inventory.camera_catalog.data['observation']
        # Stock's Fn view, or Focalized UI's FUNCTION picker in its place.
        presented = ((evidence.get('picker_action') or 0) & 0xFFFF == FOCAL_FN_PICKER
                     or (evidence.get('menu_id') == observation['fn_popup_menu']
                         and evidence.get('type_code') == 4))
        if (evidence.get('qfn_owner') != inventory.qfn_owner(item)
                or type(evidence.get('qfn_binding')) is not int or evidence['qfn_binding'] <= 0
                or evidence.get('qfn_session') != observation['fn_assignment_session']
                or not presented
                or type(evidence.get('setting_id')) is not int or evidence['setting_id'] <= 0):
            raise ValueError('Offered options belong to a different linked setting or inactive Fn picker')
        native = item.get('native')
    if native:
        canonical = inventory.items[native['canonical']]['identity']
        own = item.get('native')
        if not own or canonical != inventory.items[own['canonical']]['identity']:
            raise ValueError('Offered options belong to a different native setting')
    else:
        own_node = evidence.get('item_node') is not None and evidence['pointer'] == evidence['item_node']
        if evidence['owner_item'] != item['address'] and not own_node and not fn_picker:
            raise ValueError('Offered options belong to a different linked setting')
    rows = list(zip(keys, statuses))
    # X70_MOD_VALUE_BLANK is stock's hidden failed-lookup record, not a choice.
    # Keep every genuine key for catalog validation, including disabled rows.
    if 0x7ffffffd in keys:
        if rows[0] != (0x7ffffffd, 3):
            raise ValueError('Invalid native hidden fallback header')
        rows = rows[1:]
    keys, statuses = zip(*rows) if rows else ((), ())
    if native:
        indices = [native['keys'].index(key) for key in keys]
    elif item.get('options'):
        declared_keys = [option['key'] for option in item['options']]
        if not set(keys) <= set(declared_keys):
            raise ValueError('Offered options name an unknown linked key')
        indices = [declared_keys.index(key) for key in keys]
    else:
        indices = keys
    pairs = {(item['identity'], index) for index in indices}
    if not pairs <= inventory.option_requirements:
        raise ValueError('Offered options exceed the exact linked catalog')
    offered = {(item['identity'], index) for index, status in zip(indices, statuses) if status < 2}
    if not offered:
        raise ValueError('Hero picker offers no selectable options')
    return offered


def observe_options(camera, guide, item):
    """Snapshot the current native picker, not a guide-authored option list."""
    if guide._preparing:
        return
    if not guide._inside_step:
        raise ValueError('Observe offered options inside an illustrated picker step')
    # A card body's camera holds its card; the inventory of the card's image is beside it.
    inventory = getattr(camera, 'menu_inventory', None) or camera.inventory
    menu = camera.menu()
    evidence = dict(item=item, pointer=menu['pointer'], owner_item=menu.get('owner_item'),
                    picker_action=menu.get('picker_action'),
                    keys=[row['value'] for row in menu['raw_items']],
                    statuses=list(menu['item_statuses']), row_count=len(menu['raw_items']),
                    step_index=len(guide.report['steps']))
    # The item's runtime menu node: stock lists a mod item's options from it
    # (X100T 1.11), with no owner field in the cursor to name the item.
    nodes = getattr(camera, '_nodes', None)
    addresses = [row.get('address') for row in inventory.items.values() if row.get('identity') == item]
    if nodes is not None and len(addresses) == 1:
        evidence['item_node'] = nodes().get(addresses[0])
    fn_view = inventory.symbols.get('x70_qfn_fn_view')
    if fn_view is not None and menu['pointer'] == fn_view:
        from .native_settings import fn_picker
        evidence.update(fn_picker(camera, menu))
    _offered(inventory, evidence)
    guide.report.setdefault('option_catalogs', []).append(evidence)


def checked_catalogs(report, inventory):
    result = {}
    for evidence in report.get('option_catalogs', []):
        index = evidence['step_index']
        if type(index) is not int or not 0 <= index < len(report['steps']):
            raise ValueError('Offered options lack an illustrated native picker')
        result.setdefault(evidence['item'], set()).update(_offered(inventory, evidence))
    return result


def unlisted_options(report, inventory):
    """The declared options an illustrated picker shows this body never lists. A chooser that counts its rows when it
    opens declares its longest list (snap-focus's HYPERFOCAL is its last row, only where the lens code can move there).
    A row that is listed but cannot be chosen stays required."""
    checked_catalogs(report, inventory)
    result = set()
    for evidence in report.get('option_catalogs', []):
        item, = [row for row in inventory.items.values() if row['identity'] == evidence['item']]
        if item.get('native') or item.get('options') or evidence['keys'] != list(range(len(evidence['keys']))):
            continue
        result |= {(identity, index) for identity, index in inventory.option_requirements
                   if identity == evidence['item'] and index >= len(evidence['keys'])}
    return result


@contextmanager
def scenario(guide, name):
    """Only a successful native action with new asserted result steps counts."""
    if guide._preparing:
        yield
        return
    report = guide.report
    start = dict(input_start=len(report['inputs']), step_start=len(report['steps']),
                 fixture_start=len(report.get('fixtures', [])))
    try:
        yield
        check = dict(start, name=name, input_end=len(report['inputs']), step_end=len(report['steps']),
                     fixture_end=len(report.get('fixtures', [])))
        checked_scenarios(dict(report, scenario_checks=[check]))
        report.setdefault('scenario_checks', []).append(check)
    except BaseException as error:
        guide._failures.append(error)
        raise


def checked_scenarios(report):
    result = set()
    fixtures = report.get('fixtures', [])
    for check in report.get('scenario_checks', []):
        name = check['name']
        if not isinstance(name, str) or not name.strip():
            raise ValueError('Scenario lacks a named postcondition')
        for field, size in (('input', len(report['inputs'])), ('step', len(report['steps'])),
                            ('fixture', len(fixtures))):
            start, end = check[field+'_start'], check[field+'_end']
            if (type(start) is not int or type(end) is not int or not 0 <= start <= end <= size
                    or field != 'fixture' and start == end):
                raise ValueError('Scenario lacks native action and illustrated postcondition evidence')
        if any('passed' in fixture for fixture in fixtures[check['fixture_start']:check['fixture_end']]):
            raise ValueError('Scenario postconditions used setup interventions')
        edges = report['inputs'][check['input_start']:check['input_end']]
        if not any(edge.get('pressed') is True and edge.get('fixture') is False for edge in edges):
            raise ValueError('Scenario lacks a non-fixture native action')
        result.add(name)
    return result
