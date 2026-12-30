"""Exercise action bindings through native control input."""
import json
import struct
from fractions import Fraction

from tools.walkthroughs.input_settings import drange_address
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.live_view import live_look
from tools.walkthroughs.menu_labels import open_value
from ._menu import choose, control_label, function_path, new_style
from .picker import action_candidates, choose_row, ring_action_names, row_value

from decomp.mods.recipes.import_recipe import file_document
from decomp.mods.lib.bindings.gen_catalog import stock_actions

# These guides drive the X70 1.10 physical-input adapter. Resolve its stock
# catalog by registered firmware ID, as the target's generator does.
STOCK_ACTIONS = {row['id']: row for row in stock_actions('x70-110')}
ACTION_NAMES = ('stock', *STOCK_ACTIONS, *action_candidates())
def _option(name):
    return ACTION_NAMES.index(name)

# ui_input_settings fields each stock action changes.
EXPOSURE, ISO, WHITE_BALANCE, FILM_SIMULATION, TELECONVERTER = (
    _option(name) for name in ('exposure_compensation', 'iso', 'white_balance', 'film_simulation', 'teleconverter'))
LABELS = {0: 'DEFAULT', EXPOSURE: 'EXPOSURE COMP.', ISO: 'ISO', WHITE_BALANCE: 'WHITE BALANCE',
          FILM_SIMULATION: 'FILM SIMULATION', TELECONVERTER: 'DIGITAL TELE-CONV.'}
FIELDS = {EXPOSURE: 0x98, ISO: 0x88, WHITE_BALANCE: 0x34, FILM_SIMULATION: 0x8c, TELECONVERTER: 0x688}
# Mod actions enrolled in the standard set, in saved-name order (after the
# stock actions), and the state each changes.
MOD_ACTIONS = (('ASPECT RATIO', 'shape_aspect_ratio'), ('SELECT CUSTOM SETTING', 'recipes_recall_value'),
               ('SURROUND VIEW', 'shape_surround_view'))
MOD_NAMES = ('aspect_ratio', 'select_recipe', 'surround_view')
OPTIONS = [0, EXPOSURE, ISO, WHITE_BALANCE, FILM_SIMULATION, TELECONVERTER,
           *(_option(name) for name in MOD_NAMES)]
SETTLE = 12_000_000
# Stock 0x103c528 forwards every third 0x20e/0x20f scanner event.
RING_CYCLES_PER_STEP = 3
# Profile image byte of UI_SETP_SHUTTER_STEP (profile_setting_read_cases.h).
SHUTTER_STEP = 0x180


def _recipe_card():
    """Seven recall slots backed by real recipe files."""
    films = ('Provia', 'Velvia', 'Astia', 'Classic Chrome', 'Pro Neg. Hi', 'Pro Neg. Std', 'Monochrome STD')
    files = {}
    for index, film in enumerate(films):
        files[f'FUJIMOD/RECIPES/REC{index:05d}.JSN'] = json.dumps(
            file_document({'v': 1, 'name': f'Recipe {index + 1:02d}', 'author': 'Walkthrough fixture',
             'description': f'Card recipe {index + 1:02d}', 'film_simulation': film,
             'iso': (200, 400, 800)[index % 3], 'dynamic_range': 'dr100', 'white_balance': 'auto',
             'white_balance_red': 0, 'white_balance_blue': 0, 'highlight': 0, 'shadow': 0, 'color': 0,
             'sharpness': 0, 'high_iso_nr': 0}), separators=(',', ':')).encode('ascii')
    slots = {f'c{slot}': f'REC{slot - 1:05d}.JSN' for slot in range(1, 8)}
    slots['active'] = 0
    files['FUJIMOD/SETTINGS.JSN'] = json.dumps({'recipes': slots}).encode('ascii')
    return files


CARD = _recipe_card()


def _signed(value):
    return value - 0x100000000 if value & 0x80000000 else value


def _state(camera):
    """Every value a binding in these guides can change."""
    state = {action: _signed(camera.word(camera.symbols['ui_input_settings'] + offset))
             for action, offset in FIELDS.items()}
    for _, symbol in MOD_ACTIONS:
        state[symbol] = _signed(camera.word(camera.symbols[symbol]))
    return state


def _target(option):
    return option if option in FIELDS else MOD_ACTIONS[MOD_NAMES.index(ACTION_NAMES[option])][1]


def _label(option):
    if option == 0:
        return 'DEFAULT'
    name = ACTION_NAMES[option]
    if name in STOCK_ACTIONS:
        return STOCK_ACTIONS[name]['label']
    if name in MOD_NAMES:
        return MOD_ACTIONS[MOD_NAMES.index(name)][0]
    return 'MF SNAP FOCUS' if name == 'snap_focus_distance' else name.replace('_', ' ').upper()


def _wait(camera, predicate, what):
    camera.wait_until(predicate, what, seconds=SETTLE / 12_000_000)


def _wait_recipes(camera):
    """Wait for the recipe loader's native card cache."""
    from tools.walkthroughs.waits import wait_until
    def ready():
        busy, ready = struct.unpack('<2i', camera.board.read_memory(camera.symbols['recipes_status'], 8, 0))
        return ready and not busy
    wait_until(camera, ready, 'recipe card cache', instruction_limit=2_400_000_000)


def _ready(camera, target):
    if target == 'recipes_recall_value':
        _wait_recipes(camera)


def expect_live_view_change(camera, before, what, *, setting_before=None,
                            setting_expected=None):
    """A picture setting changed by a bound control must reach live view at
    once, without a picker or the Q menu closing afterward."""
    try:
        camera.wait_until(lambda: live_look(camera) != before,
                          'live view look after ' + what, seconds=1)
    except TimeoutError as error:
        after = live_look(camera)
        setting = camera.word(drange_address(camera))
        setting_change = (f', DRANGE setting before={setting_before}, after={setting}'
                          if setting_before is not None else '')
        raise TimeoutError(f'{error}; live look before={before}, after={after}'
                           f'{setting_change}') from error
    if setting_expected is not None:
        actual = camera.word(drange_address(camera))
        assert actual == setting_expected, (what, actual, setting_expected)
    assert not camera.menu_is_open()


def _presentations(camera):
    """How many changes Focal UI's shooting display has presented: 0 without it."""
    symbol = camera.symbols.get('Focalized_observedSettingChanges')
    return camera.word(symbol) if symbol is not None else 0


def _indicated(camera, since):
    """A bound choice shows its new value above the screen center: the stock
    plate, or Focal UI's plate when its shooting display presents the change
    (stock's stays hidden then). `since` is _presentations before the change."""
    def shown():
        return (camera.word(camera.symbols['bindings_indicator_shown'])
                or _presentations(camera) > since)
    # The native setter publishes its value before binding_apply returns and
    # publishes the indicator. A value-change watch can stop between them.
    _wait(camera, shown, 'Change indicator not shown')
    assert shown(), 'Change indicator not shown'


def _expect_only(before, after, target):
    changed = {name for name in before if before[name] != after[name]}
    # A recipe recall also changes the settings the recipe holds.
    if target == 'recipes_recall_value':
        assert target in changed, (before, after)
        return
    assert changed == ({target} if target is not None else set()), (before, after)


def _ev_dial(camera, guide, position, predicate, *, capture=True):
    """Move the EV dial through the stock ADC scanner to `position` thirds."""
    identifier='exposure_compensation_dial'
    selected = next(item['id'] for item in camera.control_positions(identifier)
        if Fraction(item['id'].replace('−','-'))==Fraction(position,3))
    with guide.action(capture=capture):
        camera.set_control_position(identifier, selected, predicate)


def _ring(camera, guide, predicate, direction=-1):
    """One logical ring step, through the divider and completed binding call."""
    applied = camera.word('fujimod_binding_actions_applied')
    with guide.action(capture=False):
        with camera._input():
            camera.turn_control('control_ring', direction * RING_CYCLES_PER_STEP,
                lambda: predicate() and camera.word('fujimod_binding_actions_applied') == applied + 1,
                seconds=SETTLE / 12_000_000)


def _recipes_status(camera):
    """recipes.h struct recipes_status: busy, ready, result, generation, active."""
    busy, _, _, _, active = struct.unpack('<5i', camera.board.read_memory(camera.symbols['recipes_status'], 20, 0))
    return busy, active


def _ring_twice(camera, guide):
    """Two adjacent ring steps each load one cached recipe."""
    start = _state(camera)['recipes_recall_value']
    generation = camera.word(camera.symbols['recipes_status'] + 12)
    requests = camera.word('recipes_menu_load_requests')
    applied = camera.word('fujimod_binding_actions_applied')
    with guide.action(), camera._input():
        camera.turn_control('control_ring', 2 * RING_CYCLES_PER_STEP,
                            lambda: _state(camera)['recipes_recall_value'] == start + 2
                            and camera.word('fujimod_binding_actions_applied') == applied + 2,
                            seconds=SETTLE / 12_000_000)
    _wait_recipes(camera)
    assert _state(camera)['recipes_recall_value'] == start + 2, _state(camera)
    assert camera.word('recipes_menu_load_requests') == requests + 2
    assert camera.word('fujimod_binding_actions_applied') == applied + 2
    assert camera.word(camera.symbols['recipes_status'] + 12) == generation + 2
    assert _recipes_status(camera)[1] == start + 3, _recipes_status(camera)


def _command(camera, predicate):
    """A right turn of the catalog's command control, through native input."""
    camera.dial(1)
    _wait(camera, predicate, 'Command control result did not arrive')


def _verify_choice(camera, guide, row, option, verify):
    """Verify the accepted native binding callback and its saved result."""
    camera.verify_option(row, row_value(camera, row, option), verify)


def function_row(camera, item):
    """The row whose commits choose a control's function: position controls
    open a page whose FUNCTION row holds it; other controls hold it directly."""
    return 'bindings_action_row' if camera.inventory.items[camera.symbols[item]]['open_page'] else item


def _choose(camera, guide, item, index, from_list=False):
    """Assign a function to a control row. `from_list` starts from the row's
    own BUTTON/DIAL SETTING list instead of navigating there from shooting."""
    if new_style(camera):
        option = row_value(camera, item, index)
        if not from_list:
            camera.return_to_shooting()
        with guide.step(f'Choose {_label(index)} for {control_label(camera, item)}'):
            caption = choose(camera, function_path(camera, item), option)
        return caption
    row = ref(menu=item)
    if not from_list:
        camera.return_to_shooting()
    with guide.step(t'Choose {row.path()}'):
        camera.select_menu_item(row)
    target = function_row(camera, item)
    if target != item:
        camera.press('right', navigation=True)  # the control's page, FUNCTION first
    camera.press('right', navigation=True)  # the function list
    declaration = camera.inventory.items[camera.symbols[target]]
    assert camera.menu()['pointer'] == camera._nodes()[declaration['address']]
    choose_row(camera, guide, target, index, f'Choose {_label(index)}')


def _position_map(camera, guide, identifier, first, last, target, move):
    """A saved position sets an absolute value, including an unchanged one."""
    if camera.control_position(identifier) == str(first):
        first, last = last, first
    first_value = None
    for turn, value in enumerate((first, last, first)):
        before = _state(camera)
        applied = camera.word('fujimod_binding_actions_applied')
        presented = _presentations(camera)
        with guide.step(f'Set {identifier} to {value}'):
            move(value, lambda: camera.word('fujimod_binding_actions_applied') == applied + 1)
            after = _state(camera)
            _indicated(camera, presented)
            if after != before:
                _expect_only(before, after, target)
            if turn == 0:
                first_value = after[target]
            elif turn == 1:
                assert after[target] != first_value, (first, last, after)
            else:
                assert after[target] == first_value, (first, after)


@card_files(CARD)
@walkthrough('Assign ASPECT RATIO to the EV dial')
def ev_dial(camera, guide):
    item = 'bindings_row_exposure_compensation_dial'
    for index in (_option('aspect_ratio'),):
        _choose(camera, guide, item, index)

        def verify(camera, guide):
            camera.return_to_shooting()
            target = _target(EXPOSURE if index == 0 else index)
            _ready(camera, target)
            if index == 0:
                for value in (1, 0):
                    before = _state(camera)
                    with guide.step(f'Turn the stock EV dial to {value}/3'):
                        _ev_dial(camera, guide, value, lambda: _state(camera)[target] != before[target])
                        _expect_only(before, _state(camera), target)
            else:
                _position_map(camera, guide, 'exposure_compensation_dial', '+3', '−3', target,
                    lambda value, predicate: _ev_dial(camera, guide, int(Fraction(value.replace('−','-'))*3), predicate))
        _verify_choice(camera, guide, function_row(camera, item), index, verify)


def _command_control_action(name):
    index = _option(name)

    @card_files(CARD)
    @walkthrough('Exercise ' + _label(index) + ' on the command control')
    def action(camera, guide):
        item = 'bindings_row_command_control'
        _choose(camera, guide, item, index)

        def verify(camera, guide):
            camera.return_to_shooting()
            if index == 0:
                # Stock moves shutter speed one third of a stop in S, where the
                # shutter dial is off A: the profile's shutter step changes.
                step = camera.catalog.stock_symbols()['g_00c9bef0'] + SHUTTER_STEP

                def shutter_dial(position, label):
                    with guide.step(label):
                        with guide.action():
                            camera.set_control_position('shutter_speed_dial', position,
                                                        lambda: camera.control_position('shutter_speed_dial') == position)
                            camera.advance(SETTLE)
                shutter_dial('250', 'Set the shutter dial to 1/250 s')
                before, first = _state(camera), camera.board.read_memory(step, 1, 0)[0]
                with guide.step('Press the command control right: shutter speed moves one third'):
                    _command(camera, lambda: camera.board.read_memory(step, 1, 0)[0] != first)
                    _expect_only(before, _state(camera), None)
                shutter_dial('A', 'Return the shutter dial to A')
                return
            target = _target(index)
            _ready(camera, target)
            before = _state(camera)
            presented = _presentations(camera)
            with guide.step(f'Press the command control right: it sets {_label(index)}'):
                _command(camera, lambda: _state(camera)[target] != before[target])
                _expect_only(before, _state(camera), target)
                _indicated(camera, presented)
        _verify_choice(camera, guide, function_row(camera, item), index, verify)

    action.walkthrough_factory = True
    return action


for _name in MOD_NAMES:
    globals()['command_control_' + _name] = _command_control_action(_name)


# SHOOTING MENU > CONTROL RING SETTING (stock node, root 0xac): stock keys 0
# (DEFAULT), 2 ISO, 3 WHITE BALANCE, 4 FILM SIMULATION, 7 DIGITAL TELE-CONV.;
# lib/bindings appends 8 EXPOSURE COMP. and 9.. the mod actions, saved on the
# card.
RING_SETTING = ref(menu=0xac)
RING_STOCK_CHOICES = [(0, TELECONVERTER, 'DEFAULT'), (2, ISO, 'ISO'),
                      (3, WHITE_BALANCE, 'WHITE BALANCE'),
                      (4, FILM_SIMULATION, 'FILM SIMULATION'),
                      (7, TELECONVERTER, 'DIGITAL TELE-CONV.')]
def _ring_key(camera, name):
    """Resolve the generator's appended action block in the compiled table."""
    keys = camera.inventory.native_settings[camera.symbols['bindings_ring_native']]['keys']
    names = ring_action_names(camera)
    assert len(keys) > len(names), 'The native ring table lacks its appended action block'
    return keys[len(keys) - len(names) + names.index(name)]


def _control_ring_choices(camera, guide, ring_choices):
    setting = camera.inventory.native_settings[camera.symbols['bindings_ring_native']]
    choices = setting['keys']
    for key, option, label in ring_choices:
        with guide.step(t'Choose {RING_SETTING.path()}'):
            open_value(camera, RING_SETTING)
        assert camera.menu()['pointer'] == setting['node']
        with guide.step(f'Choose {label}'):
            camera.until('down', lambda menu: menu['selected_item']['value'] == key, len(choices))
        camera.press('menu')

        def verify(camera, guide):
            if isinstance(option, str):
                from .selection import saved_binding
                camera.return_to_shooting()
                assert camera.word('bindings_ring_value') == key, (
                    'Native ring value differs from the selected key', option, key,
                    camera.word('bindings_ring_value'))
                _wait(camera, lambda: saved_binding(camera, 'control_ring', option),
                      f'Ring action {option} at key {key} was not saved')
                open_value(camera, RING_SETTING)
                with guide.step('Saved ' + label):
                    assert camera.menu()['selected_item']['value'] == key
                return
            if key in (0, 2, 3, 4, 7):
                # Retained stock behavior needs native selection and saved
                # readback. Its physical effect is unchanged by this mod.
                from .selection import saved_binding
                _wait(camera, lambda: saved_binding(camera, 'control_ring', 'stock'),
                      'Stock ring assignment did not clear the saved override')
                open_value(camera, RING_SETTING)
                with guide.step('Saved ' + label):
                    assert camera.menu()['selected_item']['value'] == key
                return
            camera.return_to_shooting()
            target = _target(option)
            _ready(camera, target)
            before = _state(camera)
            with guide.step(f'Turn the control ring: it sets {_label(option)}'):
                _ring(camera, guide, lambda: _state(camera)[target] != before[target], direction=1)
                _expect_only(before, _state(camera), target)
            if option == TELECONVERTER:
                # Stock ring actions open a DIRECT selector whose cursor is
                # inactive; finish it before opening the shooting menu again.
                with guide.step('Press MENU/OK to apply'):
                    camera.press('menu')
                    camera.return_to_shooting()
                    _expect_only(before, _state(camera), target)
            if target == 'recipes_recall_value':
                _wait_recipes(camera)
                with guide.step('Turn the control ring two clicks quickly: it moves two recipes'):
                    _ring_twice(camera, guide)
        camera.verify_option('bindings_ring_native', choices.index(key), verify)


@card_files(CARD)
@walkthrough('Choose stock control ring settings')
def control_ring(camera, guide):
    _control_ring_choices(camera, guide, RING_STOCK_CHOICES)


def _ring_mod_choices(camera):
    """EXPOSURE COMP. and every mod action the build appends to the ring's list, in list order."""
    keys = camera.inventory.native_settings[camera.symbols['bindings_ring_native']]['keys']
    names = ring_action_names(camera)
    behavior = {name: (_option(name), MOD_ACTIONS[index][0])
                for index, name in enumerate(MOD_NAMES)}
    return [(keys[-len(names)-1], EXPOSURE, 'EXPOSURE COMP.')] + [
        (_ring_key(camera, name), *behavior.get(name, (name, name.upper().replace('_', ' '))))
        for name in names]


# Each mod ring choice returns to shooting to turn the ring, so one guide for all of them
# outgrows the walkthrough CPU limit. The parts split the build's list between them and
# together choose, apply and check every choice.
RING_MOD_PARTS = 3


def _control_ring_mod_part(part):
    @card_files(CARD)
    @walkthrough(f'Choose mod control ring settings, part {part + 1} of {RING_MOD_PARTS}')
    def choices(camera, guide):
        listed = _ring_mod_choices(camera)
        _control_ring_choices(camera, guide, listed[part::RING_MOD_PARTS])

    choices.walkthrough_factory = True
    return choices


for _part in range(RING_MOD_PARTS):
    globals()[f'control_ring_mod_{_part + 1}'] = _control_ring_mod_part(_part)

