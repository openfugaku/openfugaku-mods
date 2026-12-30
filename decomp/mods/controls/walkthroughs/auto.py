"""Physical Auto lever bindings and stock SR Auto behavior."""
from fujimod.walkthroughs import ref, walkthrough
from .controls import _choose, _wait, _position_map, _option, _verify_choice, function_row

ITEM = 'bindings_row_auto_mode_selector_lever'


def _lever(camera, guide, position, predicate):
    with guide.action():
        try:
            camera.set_control_position('auto_mode_selector_lever', position, predicate)
        except AssertionError as error:
            details = {name: camera.word(camera.symbols[name]) for name in ('fujimod_binding_actions_applied',)}
            details['bindings'] = [camera.word(camera.symbols['fujimod_bindings'] + 4 * i) for i in range(4)]
            details['notches'] = [camera.word(camera.symbols['fujimod_binding_notch'] + 4 * i) for i in range(4)]
            details['records'] = [camera.board.read_memory(address + 20, 8, 0).hex() for address in (0xb631e0, 0xb631fc)]
            details['position'] = camera.control_position('auto_mode_selector_lever')
            raise AssertionError((str(error), details)) from error


def _choice_guide(option):
    from tools.walkthroughs.fixtures import card_files
    from .controls import CARD, _label, _target, _ready

    @card_files(CARD)
    @walkthrough('Auto lever: ' + _label(option), role='hero' if option else None,
                 feature='unlocked_controls' if option else None,
                 hero=ref(menu=ITEM) if option else ())
    def choice(camera, guide):
        if option == 0:
            _choose(camera, guide, ITEM, _option('iso'))
        _choose(camera, guide, ITEM, option)

        def verify(camera, guide):
            camera.return_to_shooting()
            base = camera.symbols['ui_input_settings']
            if option == 0:
                with guide.step('Move the Auto lever to AUTO for stock SR Auto'):
                    _lever(camera, guide, 'AUTO', lambda: camera.word(base + 8) != 0)
                    assert camera.word(base + 8) != 0
                with guide.step('Move the Auto lever to MANUAL'):
                    _lever(camera, guide, 'manual', lambda: camera.word(base + 8) == 0)
                    assert camera.word(base + 8) == 0
                return
            target = _target(option)
            _ready(camera, target)
            _position_map(camera, guide, 'auto_mode_selector_lever', 'AUTO', 'manual', target,
                lambda value, predicate: _lever(camera, guide, value, predicate))
        _verify_choice(camera, guide, function_row(camera, ITEM), option, verify)
    choice.__name__ = 'choice_' + str(option)
    return choice


# Both the stock regression and one reassignment cover this control row.
choice_0 = _choice_guide(0)
choice_iso = _choice_guide(_option('iso'))
