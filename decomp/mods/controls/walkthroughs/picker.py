"""Select native choice rows using the checked candidate catalog and runtime order."""
from tools.walkthroughs.card_json import card_json
from functools import lru_cache
from pathlib import Path

from decomp.mods.lib.bindings.gen_catalog import key_bindings, stock_actions
from decomp.mods.lib.settings import action_identities

_SETTINGS_SCHEMA = (Path(__file__).resolve().parents[2] / 'lib/settings/generated/settings.schema.json')


@lru_cache(maxsize=1)
def action_candidates():
    """Candidate names for per-action guides, sourced from generated settings."""
    schema = card_json(_SETTINGS_SCHEMA.read_text())
    try:
        enum = schema['properties']['controls']['properties']['dial']['properties'][
            'command_control']['properties']['action']['enum']
    except (KeyError, TypeError) as error:
        raise ValueError('Generated controls action vocabulary is missing') from error
    if (not isinstance(enum, list) or not enum or enum[0] != 'stock'
            or any(not isinstance(name, str) or not name for name in enum)
            or len(enum) != len(set(enum))):
        raise ValueError('Generated controls action vocabulary is malformed')
    stock = set(action_identities.load()['stock_names'])
    keys = {name for name, _ in key_binding_names()}
    return tuple(sorted(name for name in enum if name != 'stock' and name not in stock
                        and name not in keys))


def key_binding_names():
    """(saved name, label) of each button a button can act as, in list order."""
    return tuple(('as_' + control, label) for control, label in key_bindings())

# Function lists hold DEFAULT, the native prefix, then declared control
# actions in registry order and the enrolled SNAP FOCUS legacy exceptions.
# Guides address an action by its saved-name index in the full catalog;
# `row_value` resolves that name to this build's actual picker order.
MOD_BASE = 1 + len(stock_actions('x70-110'))


def built_mod_actions(camera):
    """Declared control actions and enrolled SNAP FOCUS rows in picker order."""
    owner = camera.symbols.get('bindings_action_row')
    choices = camera.inventory.binding_choices.get(owner, {})
    if 'mod_actions' not in choices:
        raise ValueError('Rebuild controls: declared picker action metadata is missing')
    return [action['name'] for action in choices['mod_actions']]


def binding_action_names(choices, items):
    """Saved names in a compiled function picker's ordinal order."""
    prefix = 'qfn_stock_'
    native = [items[owner]['name'] for owner in choices['native_owners']]
    if not all(name.startswith(prefix) for name in native):
        raise ValueError('Compiled native binding owners must name stock Q/Fn actions')
    names = ('stock', *(name.removeprefix(prefix) for name in native),
             *(action['name'] for action in choices['mod_actions']))
    if len(names) != choices['count'] or len(names) != len(set(names)):
        raise ValueError('Compiled binding actions must be unique and match the picker size')
    return names


def binding_action_index(camera, action):
    """Resolve an action name in the running firmware's binding catalog."""
    owner = camera.symbols['bindings_action_row']
    return binding_action_names(camera.inventory.binding_choices[owner],
                                camera.inventory.items).index(action)


def ring_action_names(camera):
    """Declared control actions in registry order, then the two SNAP slots."""
    owner = camera.symbols.get('bindings_action_row')
    choices = camera.inventory.binding_choices.get(owner, {})
    rows = choices.get('mod_actions')
    if rows is None:
        raise ValueError('Rebuild controls: declared picker action metadata is missing')
    names = [action['name'] for action in rows if action['kind'] == 'declared']
    names.extend(name for name in ('snap_focus', 'snap_focus_distance') if name not in names)
    return names


def built_mod_base(camera):
    """The first mod action's row value in this build: DEFAULT plus the body's
    own native prefix (29 X70 1.10 stock actions, 27 on the X100T 1.11), from
    the compiled picker contract's choice count."""
    owner = camera.symbols.get('bindings_action_row')
    choices = camera.inventory.binding_choices.get(owner, {})
    if 'count' not in choices:
        return MOD_BASE
    return choices['count'] - len(choices['mod_actions'])


def row_value(camera, item, option):
    """The function-list row value of catalog index `option` in this build."""
    if not item.startswith(('bindings_row_', 'bindings_action_row')) or option < MOD_BASE:
        return option
    names = list(action_candidates())
    name = names[option - MOD_BASE]
    built = built_mod_actions(camera)
    assert name in built, f'{item}: action {name} is absent from this build'
    return built_mod_base(camera) + built.index(name)


def choose_row(camera, guide, item, option, label, *, tree_path=None):
    option = row_value(camera, item, option)
    from tools.walkthroughs.menu_labels import new_style
    if tree_path is not None and new_style(camera):
        from ._menu import choose
        with guide.step(label):
            choose(camera, tree_path, option)
        return
    if camera.menu()['pointer'] != camera._nodes().get(camera.symbols[item]):
        camera.open_menu_item(item)
    menu = camera.menu()
    choices = [row['value'] for row in menu['raw_items']
               if 0 <= row['value'] < camera.inventory.items[camera.symbols[item]]['choice_capacity']]
    assert option in choices, f'{item}: choice {option} is absent'
    current = menu['selected_item']['value']
    direction = 'down'
    if current in choices and option in choices:
        start, target = choices.index(current), choices.index(option)
        if menu['wraps_navigation']:
            if (start - target) % len(choices) < (target - start) % len(choices):
                direction = 'up'
        elif target < start:
            direction = 'up'
    with guide.step(label):
        camera.until(direction, lambda menu: menu['selected_item']['value'] == option, len(choices))
    camera.press('menu')
