"""Every binding on the remaining fixed-function controls, through native input."""
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import card_files
from .controls import (CARD, ISO, STOCK_ACTIONS, _choose, _label, _target,
                       _state, _ready, _wait, _expect_only, _position_map, _option, _verify_choice,
                       ACTION_NAMES, function_row)

# Catalog IDs, physical input IDs and two real positions. Each factory is a
# separate walkthrough segment; failed stock hardware behavior stays failing.
POSITIONS = {
    'exposure_compensation_dial': ('exposure_compensation_dial', '−3', '+3'),
    'shutter_speed_dial': ('shutter_speed_dial', '250', 'A'),
    'aperture_ring': ('aperture_ring', '8', 'A'),
    'focus_mode_selector': ('focus_mode_selector', 'M', 'S'),
}
BUTTONS = {'af_ae_lock_button': 'af_ae_lock_button', 'drive_button': 'drive_button',
           'quick_menu_button': 'quick_menu_button', 'command_control_press': 'command_control'}


def position(camera, guide, identifier, value, predicate):
    with guide.action():
        camera.set_control_position(identifier, value, predicate)


def stock_position(camera, guide, control):
    identifier, first, last = POSITIONS[control]
    base = camera.symbols['ui_input_settings']
    if control == 'exposure_compensation_dial':
        predicates = (lambda: camera.word(base + 0x98) == 0,
                      lambda: camera.word(base + 0x98) == 18)
    elif control == 'focus_mode_selector':
        predicates = (lambda: camera.word(base + 0x54) == 0,
                      lambda: camera.word(base + 0x54) in range(1, 5))
    else:
        modes = (0x22, 0x21) if control == 'shutter_speed_dial' else (0x23, 0x21)
        predicates = tuple(lambda mode=mode: camera.word(base) == mode for mode in modes)
    for value, predicate in zip((first, last), predicates):
        with guide.step(f'Set {identifier} to {value}'):
            position(camera, guide, identifier, value, predicate)
            assert predicate()


def stock_button(camera, guide, control):
    identifier = BUTTONS[control]
    base = camera.symbols['ui_input_settings']
    if control == 'command_control_press':
        from .focus_check import stock_focus_check
        stock_focus_check(camera, guide)
        return
    with guide.step('Press ' + identifier):
        camera.tap_control(identifier)
        if control == 'quick_menu_button':
            assert camera.menu()['menu_id'] == camera.catalog.grid['menu_code']
        else:
            if camera.menu()['parent_pointer']:
                camera.press('left', navigation=True)
            assert camera.menu()['parent_pointer'] == 0xa9584c
    camera.return_to_shooting()


def button_picker(camera, guide, identifier, target, label):
    """Open a bound setting, commit a different enabled value, and check it."""
    from tools.walkthroughs.navigation import select_value
    camera.return_to_shooting()
    before = _state(camera)
    with guide.step('Press ' + identifier + ' to open ' + label):
        camera.open_function_picker(camera.symbols['x70_qfn_fn_view'], identifier)
        menu = camera.menu()
        current = menu['selected_item']['value']
        assert _state(camera) == before
    choices = [row['value'] for row, status in zip(menu['raw_items'], menu['item_statuses'])
               if status == 0 and row['value'] != current]
    assert choices, ('No different enabled picker value', identifier, menu)
    selected = next((value for value in choices if value > current), choices[0])
    with guide.step('Choose a different ' + label + ' value'):
        select_value(camera, selected)
    camera.press('menu', navigation=True)
    camera.return_to_shooting()
    with guide.step('The selected ' + label + ' is applied'):
        _wait(camera, lambda: _state(camera)[target] != before[target],
              'Bound picker did not apply its selected value')
        after = _state(camera)
        _expect_only(before, after, target)
    return before, after


# Expected native ISO values, including the AUTO stop at each control's + end.
ISO_DEFAULTS = {
    'exposure_compensation_dial': (('−3', 200), ('0', 1600), ('8/3', 25600), ('+3', 'AUTO1')),
    'shutter_speed_dial': (('B', 200), ('4000', 5000), ('A', 'AUTO1')),
    'aperture_ring': (('2.8', 200), ('16', 6400), ('A', 'AUTO1')),
    'focus_mode_selector': (('C', 250), ('S', 200), ('M', 'AUTO1')),
}


def iso_defaults(camera, guide, control):
    values = STOCK_ACTIONS['iso']['values']
    for pose, expected in ISO_DEFAULTS[control]:
        before = _state(camera)
        applied = camera.word('fujimod_binding_actions_applied')
        with guide.step('Set ' + control + ' to ' + pose):
            position(camera, guide, control, pose,
                     lambda: camera.word('fujimod_binding_actions_applied') == applied + 1)
            after = _state(camera)
            _expect_only(before, after, ISO if before[ISO] != after[ISO] else None)
        index = next(i for i, value in enumerate(values)
                     if value['key'] == 28) if expected == 'AUTO1' else next(
                         i for i, value in enumerate(values) if value['number'] == expected)
        with guide.step('Press Q to read ISO ' + str(expected)):
            camera.open_function_picker(camera.symbols['x70_qfn_fn_view'], 'quick_menu_button')
            assert camera.menu()['selected_item']['value'] == index, (control, pose, expected, camera.menu())
        camera.press('back')
        camera.return_to_shooting()


def _binding_guide(control, option):
    item = 'bindings_row_' + control
    @card_files(CARD)
    @walkthrough(control.replace('_', ' ').title() + ': ' + _label(option))
    def binding(camera, guide):
        if control in ISO_DEFAULTS and option == ISO:
            _choose(camera, guide, 'bindings_row_quick_menu_button', ISO)
        if option == 0:
            # Any different binding earns the native commit; the nearest one
            # avoids traversing the whole action catalog just to restore DEFAULT.
            _choose(camera, guide, item, 1)
        _choose(camera, guide, item, option)

        def verify(camera, guide):
            camera.return_to_shooting()
            if option == 0:
                if control in POSITIONS:
                    stock_position(camera, guide, control)
                else:
                    stock_button(camera, guide, control)
                return
            target = _target(option)
            _ready(camera, target)
            if control in ISO_DEFAULTS and option == ISO:
                iso_defaults(camera, guide, control)
            elif control in POSITIONS:
                identifier, first, last = POSITIONS[control]
                _position_map(camera, guide, identifier, first, last, target,
                    lambda value, predicate: position(camera, guide, identifier, value, predicate))
            else:
                button_picker(camera, guide, BUTTONS[control], target, _label(option))
        _verify_choice(camera, guide, function_row(camera, item), option, verify)
    binding.__name__ = control + '_' + ACTION_NAMES[option]
    return binding


# Each control row gets one exercised assignment. Shared action choices are
# covered once by selection.py and the command/Snap Focus action guides.
for _control in (*POSITIONS, *BUTTONS):
    _guide = _binding_guide(_control, _option('iso'))
    globals()[_guide.__name__] = _guide
# Retain the focused regression for the stock command-press magnifier.
command_press_stock = _binding_guide('command_control_press', 0)
del _guide
