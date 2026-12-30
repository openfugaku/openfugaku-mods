"""EV dial, command control and CONTROL RING SETTING card previews."""
from ._presentation import DIAL_INPUTS
from fractions import Fraction
from fujimod.walkthroughs import ref, walkthrough
from .controls import (RING_SETTING, WHITE_BALANCE, _choose, _command, _ev_dial,
                       _expect_only, _ready, _ring, _ring_key, _state, _target, _option,
                       STOCK_ACTIONS, _label, function_row)
from .picker import action_candidates, binding_action_index, binding_action_names
from ._menu import choose, focus_option, function_path, open_picker, press as menu_press
from .selection import saved_binding
from tools.walkthroughs.heroes import observe_options, scenario
from tools.walkthroughs.menu_labels import open_value
from tools.walkthroughs.settings_save import wait_saved
from tools.walkthroughs.applicability import needs, needs_binding_action, needs_capability

EV_DIAL, COMMAND = 'bindings_row_exposure_compensation_dial', 'bindings_row_command_control'


def _caption_text(value):
    if value and 0xf000 <= ord(value[0]) <= 0xfaff:
        return value[1:]
    return value


def _runtime_binding_address(camera):
    row_address = camera.symbols[EV_DIAL]
    controls = [control
                for catalog in camera.inventory.binding_choices.values()
                for control in catalog.get('accepted_apply', {}).get('controls', [])
                if control['row_owner'] == row_address]
    assert len(controls) == 1, ('EV dial has no unique compiled binding control', controls)
    return camera.symbols['fujimod_bindings'] + 4 * controls[0]['control']


def _compiled_binding_ordinals(camera):
    """Read linked saved names, including declarations appended in this build."""
    name = 'fujimod_binding_names'
    address = camera.inventory.symbols.get(name)
    size = camera.inventory.symbol_sizes.get(name)
    if address is None or size is None or size == 0 or size % 4:
        raise AssertionError('The linked binding-name table is missing or malformed')
    ordinals = {}
    for index in range(size // 4):
        pointer = camera.inventory.word(address + index * 4)
        if not pointer:
            continue
        saved_name = camera.inventory.string(pointer)
        if saved_name in ordinals:
            raise AssertionError('The linked binding-name table has duplicate names: ' + saved_name)
        ordinals[saved_name] = index
    return ordinals


def _runtime_binding(camera, action, address):
    """Read the committed binding enum for the compiled EV control row."""
    names = _compiled_binding_ordinals(camera)
    assert action in names, ('EV dial action is absent from the linked binding vocabulary', action)
    actual = camera.word(address)
    expected = names[action]
    assert actual == expected, (action, actual, expected)
    return actual


@needs(ref(menu=EV_DIAL))
@needs_binding_action('aspect_ratio')
@walkthrough('Assign ASPECT RATIO to the EV dial and change the framing', role='hero',
             feature='unlocked_controls', hero=ref(menu=EV_DIAL))
def ev_dial(camera, guide):
    guide.input_badges = DIAL_INPUTS
    with scenario(guide, 'ev-dial-assignments-persist'):
        _exercise_ev_dial(camera, guide)


def _assign_ev_dial(camera, guide, action):
    guide.input_badges = DIAL_INPUTS
    row = function_row(camera, EV_DIAL)
    address = camera.symbols[row]
    item = camera.inventory.items[address]['identity']
    actions = binding_action_names(camera.inventory.binding_choices[address], camera.inventory.items)
    index = binding_action_index(camera, action)
    label = _label(_option(action))
    path = function_path(camera, EV_DIAL)
    camera.return_to_shooting()
    if action == 'stock':
        with guide.step('Assign ISO before restoring the default'):
            choose(camera, path, binding_action_index(camera, 'iso'))
    with guide.step('Choose EV dial: ' + label):
        choose(camera, path, index)

    def verify_assignment(camera, guide):
        camera.return_to_shooting()
        with guide.step('Saved EV dial: ' + label):
            wait_saved(camera, 'fujimod_bindings_settings',
                       lambda: saved_binding(camera, 'exposure_compensation_dial', action),
                       'Saved EV dial assignment')
        with guide.step('Read EV dial: ' + label):
            _, current = open_picker(camera, path)
            keys = list(current.option_keys[:current.option_count])
            assert keys == list(range(len(actions))), keys
            assert current.picker_key == index, (current.picker_key, index)
            observe_options(camera, guide, item)
        _runtime_binding(camera, action, _runtime_binding_address(camera))

    camera.verify_option(row, index, verify_assignment)


def aspect_dial_notches(camera, count):
    """Map each aspect to a representative third-stop on this body's EV dial."""
    notches = sorted(Fraction(item['id'].replace('−', '-')) * 3
                     for item in camera.control_positions('exposure_compensation_dial'))
    assert count <= len(notches) and all(notch.denominator == 1 for notch in notches)
    # Equal runs in menu order, keeping zero and the positive end for the reel.
    ranks = [(index * len(notches) + count - 1) // count for index in range(count)]
    ranks[count // 2] = len(notches) // 2
    ranks[-1] = len(notches) - 1
    return [int(notches[rank]) for rank in ranks]


def _exercise_ev_dial(camera, guide):
    """Demonstrate framing after the recording parts verify every assignment."""
    row = function_row(camera, EV_DIAL)
    binding_address = _runtime_binding_address(camera)
    option = binding_action_index(camera, 'aspect_ratio')
    expected = _compiled_binding_ordinals(camera)['aspect_ratio']
    with guide.step('Choose ASPECT RATIO for the EV dial', hold=.4):
        _, current = open_picker(camera, function_path(camera, EV_DIAL))
        observe_options(camera, guide,
                        camera.inventory.items[camera.symbols[row]]['identity'])
        current = focus_option(camera, current, option)
        caption = current.option_label.utf8.decode('utf-8', 'replace')
        assert _caption_text(caption), 'The selected native binding option has no caption'
        menu_press(camera, 'ok',
                   lambda seen: not seen.picker and camera.word(binding_address) == expected,
                   'the EV dial binding is committed')

    def verify_assignment(camera, guide):
        # Saves wait for REC with no menu open (lib/settings idle).
        camera.return_to_shooting()
        with guide.step('Read EV dial: ' + _caption_text(caption), hold=.4):
            wait_saved(camera, 'fujimod_bindings_settings',
                       lambda: saved_binding(camera, 'exposure_compensation_dial', 'aspect_ratio'),
                       'Saved EV dial assignment')
            _runtime_binding(camera, 'aspect_ratio', binding_address)

    camera.verify_option(row, option, verify_assignment)
    from tools.walkthroughs.framing.outcomes import ASPECTS
    count = len(ASPECTS)
    notches = aspect_dial_notches(camera, count)
    seen = set()
    action_hold = guide.action_hold
    guide.action_hold = .05
    try:
        # Fewer enabled choices than physical stops share neighboring notches.
        # Visit one representative of every choice, from the dial's minus end.
        for index, notch in enumerate(notches):
            applied = camera.word('fujimod_binding_actions_applied')
            with guide.step(f'EV dial: aspect ratio {index + 1}', hold=.25, still=index == 2):
                _ev_dial(camera, guide, notch,
                         lambda: camera.word('fujimod_binding_actions_applied') == applied + 1,
                         capture=False)
                aspect = camera.word('shape_aspect_ratio')
                assert aspect == ASPECTS[index].code, (notch, index, aspect)
                assert aspect not in seen, (notch, seen, aspect)
                seen.add(aspect)
        assert len(seen) == count, seen
    finally:
        guide.action_hold = action_hold


def _ev_assignment(action):
    @needs(ref(menu=EV_DIAL))
    @needs_binding_action(action)
    @walkthrough('Choose, save and read EV dial: ' + _label(_option(action)),
                 role='test', feature='unlocked_controls')
    def assignment(camera, guide):
        with scenario(guide, 'ev-dial-assignments-persist'):
            _assign_ev_dial(camera, guide, action)
    assignment.walkthrough_factory = True
    return assignment


for _action in (*STOCK_ACTIONS, *action_candidates(), 'stock'):
    globals()['ev_assignment_' + _action] = _ev_assignment(_action)


@needs_capability('control:command_control')
@walkthrough('Assign white balance to the command control', role='test', feature='unlocked_controls')
def command_ready(camera, guide):
    _choose(camera, guide, COMMAND, WHITE_BALANCE)
    camera.return_to_shooting()


@walkthrough('The command control sets white balance', start_from=command_ready, role='hero',
             feature='unlocked_controls', hero=ref(menu=COMMAND))
def command_control(camera, guide):
    guide.input_badges = DIAL_INPUTS
    target = _target(WHITE_BALANCE)
    _ready(camera, target)
    for step in range(4):
        before = _state(camera)
        applied = camera.word('fujimod_binding_actions_applied')
        with guide.step(f'Command control right {step + 1}', hold=1.2, still=step == 1):
            _command(camera, lambda: _state(camera)[target] != before[target])
            _expect_only(before, _state(camera), target)
            assert camera.word('fujimod_binding_actions_applied') == applied + 1


@needs_capability('control:control_ring')
@walkthrough('Assign ASPECT RATIO to the control ring', role='test', feature='unlocked_controls')
def ring_ready(camera, guide):
    key = _ring_key(camera, 'aspect_ratio')
    open_value(camera, RING_SETTING)
    with guide.step('Choose ASPECT RATIO'):
        camera.until('down', lambda menu: menu['selected_item']['value'] == key, 12)
    camera.press('menu')
    camera.return_to_shooting()


@walkthrough('The control ring sets the aspect ratio', start_from=ring_ready, role='hero',
             feature='unlocked_controls', hero=RING_SETTING)
def control_ring(camera, guide):
    guide.input_badges = DIAL_INPUTS
    target = 'shape_aspect_ratio'
    _ready(camera, target)
    for step in range(4):
        before = _state(camera)
        applied = camera.word('fujimod_binding_actions_applied')
        with guide.step(f'Control ring {step + 1}', hold=1.2, still=step == 2):
            _ring(camera, guide, lambda: _state(camera)[target] != before[target]
                  and camera.word('fujimod_binding_actions_applied') == applied + 1)
            _expect_only(before, _state(camera), target)
            assert camera.word('fujimod_binding_actions_applied') == applied + 1
