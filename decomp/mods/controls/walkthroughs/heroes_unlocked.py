"""Physical previews for the remaining unlocked control cards."""
from ._presentation import DIAL_INPUTS
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.framing.outcomes import ASPECTS, assert_recording

from .action_model import SURROUNDS
from ._menu import position_path
from .controls import (CARD, FILM_SIMULATION, WHITE_BALANCE,
                       _choose, _expect_only, _indicated, _option, _presentations, _ready,
                       _state, _target, _wait)
from .picker import choose_row
from .unlocked import position, button_picker


ASPECT_RATIO = _option('aspect_ratio')
FOCUS_PREVIEW_ASPECT = 1  # 65:24, as used by action_model.surround_preview.
FOCUS_SURROUNDS = (0, 1, 2)


def _positions(camera, identifier):
    positions = camera.control_positions(identifier)
    assert positions, identifier + ' has no positions in the physical body catalog'
    return positions


def _aspect_index(state):
    code = state['shape_aspect_ratio']
    matches = [index for index, aspect in enumerate(ASPECTS) if aspect.code == code]
    assert len(matches) == 1, ('Unknown aspect ratio code', code)
    return matches[0]


def _position_steps(camera, guide, identifier, selected, target, title, *, aspect=False):
    seen = set()
    for index, item in enumerate(selected):
        before = _state(camera)
        applied = camera.word('fujimod_binding_actions_applied')
        presented = _presentations(camera)
        with guide.step(title + ': ' + item['label'], hold=.6, still=index == 2):
            position(camera, guide, identifier, item['id'],
                     lambda: camera.word('fujimod_binding_actions_applied') == applied + 1
                     and _state(camera)[target] != before[target])
            after = _state(camera)
            _expect_only(before, after, target)
            assert after[target] not in seen, (identifier, item, seen, after)
            seen.add(after[target])
            _indicated(camera, presented)
        if aspect:
            assert_recording(camera, _aspect_index(after))
    assert len(seen) == len(selected) == 4, (identifier, seen)
    return seen


@card_files(CARD)
@walkthrough('Set 65:24 for the focus selector preview', role='test', feature='unlocked_controls')
def focus_preview(camera, guide):
    camera.return_to_shooting()
    choose_row(camera, guide, 'shape_aspect_item', FOCUS_PREVIEW_ASPECT,
               'Choose 65:24 for the focus selector preview')
    camera.return_to_shooting()
    with guide.step('View the 65:24 frame'):
        assert camera.word('shape_aspect_ratio') == ASPECTS[FOCUS_PREVIEW_ASPECT].code
    assert_recording(camera, FOCUS_PREVIEW_ASPECT)


@card_files(CARD)
@walkthrough('Assign FILM SIMULATION to the shutter dial', role='hero',
             feature='unlocked_controls', hero=ref(menu='bindings_row_shutter_speed_dial'))
def shutter_dial(camera, guide):
    guide.input_badges = DIAL_INPUTS
    control = 'shutter_speed_dial'
    _choose(camera, guide, 'bindings_row_' + control, FILM_SIMULATION)
    camera.return_to_shooting()
    target = _target(FILM_SIMULATION)
    _ready(camera, target)
    # These physical positions have C ranks 2, 3, 5 and 0. The stock spread
    # maps them to film option indices 1, 2, 3 and 0 on the 16-notch dial.
    catalog = {item['id']: item for item in _positions(camera, control)}
    positions = [catalog[key] for key in ('1', '2', '8', 'B')]
    if positions[0]['id'] == camera.control_position(control):
        positions = positions[1:] + positions[:1]
    seen = _position_steps(camera, guide, 'shutter_speed_dial', positions, target, 'Turn SHUTTER DIAL')
    assert len(seen) == 4


@card_files(CARD)
@walkthrough('Assign ASPECT RATIO to the aperture ring', role='hero',
             feature='unlocked_controls', hero=ref(menu='bindings_row_aperture_ring'))
def aperture_ring(camera, guide):
    guide.input_badges = DIAL_INPUTS
    control = 'aperture_ring'
    _choose(camera, guide, 'bindings_row_' + control, ASPECT_RATIO)
    camera.return_to_shooting()
    target = _target(ASPECT_RATIO)
    _ready(camera, target)
    # These physical positions have C ranks 0, 2, 4 and 6. On the 17-notch
    # aperture ring, the default spread maps them to aspect option indices
    # 0, 1, 2 and 3.
    catalog = {item['id']: item for item in _positions(camera, control)}
    positions = [catalog[key] for key in ('2.8', 'F3.6', 'F4.5', '5.6')]
    if positions[0]['id'] == camera.control_position(control):
        positions = positions[1:] + positions[:1]
    seen = _position_steps(camera, guide, 'aperture_ring', positions, target, 'Turn APERTURE RING', aspect=True)
    assert any(ASPECTS[_aspect_index({'shape_aspect_ratio': value})].label == '65:24' for value in seen), seen


@card_files(CARD)
@walkthrough('Assign SURROUND VIEW to the focus mode selector', start_from=focus_preview,
             role='hero', feature='unlocked_controls', hero=ref(menu='bindings_row_focus_mode_selector'))
def focus_mode_selector(camera, guide):
    guide.input_badges = DIAL_INPUTS
    control = 'focus_mode_selector'
    _choose(camera, guide, 'bindings_row_' + control, _option('surround_view'))
    for notch, value in enumerate(FOCUS_SURROUNDS):
        choose_row(camera, guide, 'bindings_position_' + str(notch), value,
                   'Set ' + SURROUNDS[value] + ' for ' + _positions(camera, 'focus_mode_selector')[notch]['label'],
                   tree_path=position_path(camera, 'bindings_row_' + control, control, notch))

    camera.return_to_shooting()
    target = 'shape_surround_view'
    positions = _positions(camera, 'focus_mode_selector')
    if positions[0]['id'] == camera.control_position('focus_mode_selector'):
        positions = positions[1:] + positions[:1]
    for index, item in enumerate(positions):
        before = _state(camera)
        applied = camera.word('fujimod_binding_actions_applied')
        presented = _presentations(camera)
        value = FOCUS_SURROUNDS[_positions(camera, 'focus_mode_selector').index(item)]
        with guide.step('FOCUS MODE SELECTOR: ' + item['id'] + ' shows ' + SURROUNDS[value],
                        hold=.6, still=index == 1):
            position(camera, guide, 'focus_mode_selector', item['id'],
                     lambda: _state(camera)[target] == value
                     and camera.word('fujimod_binding_actions_applied') == applied + 1)
            after = _state(camera)
            assert after[target] == value, (item, value, after)
            _expect_only(before, after, target)
            _indicated(camera, presented)
        assert_recording(camera, FOCUS_PREVIEW_ASPECT, surround=value)


@card_files(CARD)
@walkthrough('Assign WHITE BALANCE to AE-L/AF-L', role='hero',
             feature='unlocked_controls', hero=ref(menu='bindings_row_af_ae_lock_button'))
def ae_af_lock(camera, guide):
    guide.input_badges = DIAL_INPUTS
    control = 'af_ae_lock_button'
    _choose(camera, guide, 'bindings_row_' + control, WHITE_BALANCE)
    camera.return_to_shooting()
    target = _target(WHITE_BALANCE)
    _ready(camera, target)
    seen = set()
    for index in range(4):
        before, after = button_picker(camera, guide, control, target, 'WHITE BALANCE')
        assert after[target] not in seen, (seen, after)
        seen.add(after[target])
    assert len(seen) == 4, seen


@card_files(CARD)
@walkthrough('Assign FILM SIMULATION to DRIVE', role='hero',
             feature='unlocked_controls', hero=ref(menu='bindings_row_drive_button'))
def drive_button(camera, guide):
    guide.input_badges = DIAL_INPUTS
    control = 'drive_button'
    _choose(camera, guide, 'bindings_row_' + control, FILM_SIMULATION)
    camera.return_to_shooting()
    for _ in range(4):
        button_picker(camera, guide, control, FILM_SIMULATION, 'FILM SIMULATION')


def _next_picker_value(camera):
    menu = camera.menu()
    selected = menu['selected_item']['value']
    choices = [item['value'] for index, item in enumerate(menu['raw_items'])
               if menu['item_statuses'][index] != 3]
    assert selected in choices and len(choices) > 1, (selected, choices, menu)
    current_index = choices.index(selected)
    next_value = choices[(current_index + 1) % len(choices)]
    if menu['wraps_navigation']:
        direction = 'down'
        if (current_index - choices.index(next_value)) % len(choices) < \
                (choices.index(next_value) - current_index) % len(choices):
            direction = 'up'
    else:
        if current_index == len(choices) - 1:
            next_value = choices[current_index - 1]
            direction = 'up'
        else:
            direction = 'down'
    camera.until(direction, lambda state: state['selected_item']['value'] == next_value, len(choices))
    assert camera.menu()['selected_item']['value'] == next_value
    return next_value


@card_files(CARD)
@walkthrough('Open FILM SIMULATION from Q and apply a film', role='hero',
             feature='unlocked_controls', hero=ref(menu='bindings_row_quick_menu_button'))
def q_button(camera, guide):
    guide.input_badges = DIAL_INPUTS
    control = 'quick_menu_button'
    _choose(camera, guide, 'bindings_row_' + control, FILM_SIMULATION)
    camera.return_to_shooting()
    target = _target(FILM_SIMULATION)
    _ready(camera, target)
    before = _state(camera)
    with guide.step('Press Q to open the FILM SIMULATION picker', hold=.6):
        camera.open_function_picker(camera.symbols['x70_qfn_fn_view'], 'quick_menu_button')
        menu = camera.menu()
        assert menu['selected_item'] is not None and menu['raw_items'], menu
        assert _state(camera) == before, _state(camera)
    with guide.step('Choose the next FILM SIMULATION', hold=.6):
        selected = _next_picker_value(camera)
        assert camera.menu()['selected_item']['value'] == selected
    presented = _presentations(camera)
    camera.press('menu', navigation=True)
    camera.return_to_shooting()
    with guide.step('The selected FILM SIMULATION is applied', hold=.6, still=True):
        _wait(camera, lambda: _state(camera)[target] != before[target],
              'The FILM SIMULATION picker did not apply its choice')
        after = _state(camera)
        _expect_only(before, after, target)
    _indicated(camera, presented)
    if camera.word('bindings_indicator_shown'):
        from tools.walkthroughs.binding_indicator import value_plate_visible
        assert value_plate_visible(camera), 'The committed Q value indicator was not drawn'


@card_files(CARD)
@walkthrough('Assign ASPECT RATIO to the command control press', role='hero',
             feature='unlocked_controls', hero=ref(menu='bindings_row_command_control_press'))
def command_press(camera, guide):
    guide.input_badges = DIAL_INPUTS
    control = 'command_control_press'
    _choose(camera, guide, 'bindings_row_' + control, ASPECT_RATIO)
    camera.return_to_shooting()
    target = _target(ASPECT_RATIO)
    _ready(camera, target)
    seen = set()
    for index in range(4):
        before, after = button_picker(camera, guide, 'command_control', target, 'ASPECT RATIO')
        aspect_index = _aspect_index(after)
        assert after[target] not in seen, (seen, after)
        seen.add(after[target])
        assert_recording(camera, aspect_index)
    assert len(seen) == 4, seen
