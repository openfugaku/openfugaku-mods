"""Native input evidence for per-position values and native button pickers."""
from importlib import import_module
from fujimod.walkthroughs import walkthrough
from ._menu import choose, new_style, position_path
from .controls import _choose, _wait, _option, _verify_choice, function_row
from .unlocked import position
from .picker import choose_row

# Reuse the shape owner's passive published-pixel oracle.
_shape = import_module('tools.walkthroughs.framing.outcomes')
SURROUNDS = _shape.SURROUNDS
XPAN = next(index for index, aspect in enumerate(_shape.ASPECTS) if aspect.label == '65:24')


def surround_preview(camera, guide):
    choose_row(camera, guide, 'shape_aspect_item', XPAN, 'Choose 65:24 for the surround preview')
    camera.return_to_shooting()


def _focus_position(notch, value):
    names = ('S', 'C', 'M')

    @walkthrough('Choose ' + SURROUNDS[value] + ' for focus-selector position ' + names[notch])
    def choice(camera, guide):
        surround_preview(camera, guide)
        _choose(camera, guide, 'bindings_row_focus_mode_selector', _option('surround_view'))
        camera.return_to_shooting()
        if new_style(camera):
            with guide.step(names[notch] + ': ' + SURROUNDS[value]):
                choose(camera, position_path(camera, 'bindings_row_focus_mode_selector',
                                             'focus_mode_selector', notch), value)
        else:
            camera.open_menu_item('bindings_row_focus_mode_selector')
            item = 'bindings_position_' + str(notch)
            choose_row(camera, guide, item, value, names[notch] + ': ' + SURROUNDS[value])
        def verify(camera, guide):
            camera.return_to_shooting()
            away = names[(notch + 1) % 3]
            moving = camera.control_position('focus_mode_selector') != away
            applied = camera.word('fujimod_binding_actions_applied')
            with guide.step('Move the selector away to ' + away):
                position(camera, guide, 'focus_mode_selector', away,
                         lambda: camera.word('fujimod_binding_actions_applied') == applied + int(moving))
            applied = camera.word('fujimod_binding_actions_applied')
            with guide.step(names[notch] + ' selects ' + SURROUNDS[value]):
                position(camera, guide, 'focus_mode_selector', names[notch],
                         lambda: camera.word('shape_surround_view') == value and
                         camera.word('fujimod_binding_actions_applied') == applied + 1)
                _shape.assert_recording(camera, XPAN, surround=value)
        if new_style(camera):
            verify(camera, guide)
        else:
            camera.verify_option(item, value, verify)
    choice.walkthrough_factory = True
    return choice


for _notch, _value in enumerate((2, 0, 1)):
    globals()['focus_position_' + ('s', 'c', 'm')[_notch]] = _focus_position(_notch, _value)


@walkthrough('Open a choice picker from the Q button and apply a value')
def open_picker(camera, guide):
    surround_preview(camera, guide)
    _choose(camera, guide, 'bindings_row_quick_menu_button', _option('surround_view'))
    def verify(camera, guide):
        camera.return_to_shooting()
        with guide.step('Press Q to open SURROUND VIEW'):
            camera.open_function_picker(camera.symbols['x70_qfn_fn_view'], 'quick_menu_button')
        with guide.step('Select LINE'):
            camera.until('down', lambda menu: menu['selected_item']['value'] == 2, 3)
        camera.press('menu')
        camera.return_to_shooting()
        with guide.step('LINE is applied'):
            assert camera.word('shape_surround_view') == 2
            _shape.assert_recording(camera, XPAN, surround=2)
    _verify_choice(camera, guide,
                   function_row(camera, 'bindings_row_quick_menu_button'),
                   _option('surround_view'), verify)
