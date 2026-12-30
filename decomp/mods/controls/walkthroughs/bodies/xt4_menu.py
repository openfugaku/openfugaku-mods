"""X-T4 2.12: SET UP > BUTTON/DIAL SETTING > FN1 BUTTON in the Focal menu. The row binds Fn1 to a mod setting
(lib/bindings/xp4); halation is the X-T4 mod whose settings it offers. Fn1 bound to HALATION steps HALATION's strength
one value per press on the shooting screen, and COMMAND CONTROL bound to it one value per front-dial detent; DEFAULT
hands the control back to stock. Each guide first commits every option of its row and reads fujimod_bindings after each.

The shared controls guides (../../walkthroughs) read X-Processor II stock menu references, which this body has no
model of."""
import struct

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt4_212 import focal_nav as nav

SET_UP = 'SET UP'
GROUP = 'BUTTON/DIAL SETTING'
FN1_ROW, DIAL_ROW = 'FN1 BUTTON', 'COMMAND CONTROL'
ACTION = 'HALATION'
STRENGTHS = 5    # halation strength OFF, WEAK, MEDIUM, STRONG, ULTRA
COMMAND, FN1 = 0, 1   # fujimod_bindings[]: command_control, fn1_button


def _binding(camera, control):
    return struct.unpack('<i', camera.read(camera.mod_address('fujimod_bindings') + 4 * control, 4))[0]


def _bind(camera, guide, row, choice):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, SET_UP))
    nav.enter_group(camera, GROUP)
    with guide.step(f'Choose {GROUP} > {row} > {choice}'):
        nav.set_row(camera, row, choice)
    nav.leave_group(camera)
    nav.close_page(camera)


class _Bound(dict):
    """Expected binding state by choice caption: DEFAULT hands the control to stock, any other option binds it."""

    def __missing__(self, caption):
        return 'bound'


def _walk_options(camera, guide, row, control):
    """Commit every option of `row` and read the control's fujimod_bindings entry after each; the first-opened
    option is applied last."""
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, SET_UP))
    nav.enter_group(camera, GROUP)
    names = nav.walk_picker(camera, guide, row, read=lambda: 'bound' if _binding(camera, control) else 'default',
                            expected=_Bound(DEFAULT='default'))
    assert 'DEFAULT' in names and ACTION in names, (row, names)
    assert _binding(camera, control) == 0, (row, 'the walk ends on the option it opened on, DEFAULT')
    nav.leave_group(camera)
    nav.close_page(camera)


def _strength(camera):
    return nav.mod_int(camera, 'halation_strength')


def _press_fn1(camera):
    camera.set_input('fn1_button', 'pressed', edge=True)
    camera.set_input('fn1_button', 'released', edge=False)


@walkthrough('Step HALATION with Fn1 on the X-T4', role='test')
def fn1_halation(camera, guide):
    _walk_options(camera, guide, FN1_ROW, FN1)
    _bind(camera, guide, FN1_ROW, ACTION)
    assert _binding(camera, FN1) != 0
    before = _strength(camera)
    with guide.step('Press Fn1'):
        _press_fn1(camera)
        camera.wait_until(lambda: _strength(camera) != before, 'HALATION to step')
    assert _strength(camera) == (before + 1) % STRENGTHS, (before, _strength(camera))

    _bind(camera, guide, FN1_ROW, 'DEFAULT')
    assert _binding(camera, FN1) == 0
    after = _strength(camera)
    with guide.step('Press Fn1 with FN1 BUTTON at DEFAULT'):
        _press_fn1(camera)
    camera.return_to_shooting()
    assert _strength(camera) == after
    assert camera.focal_health().error == 0


@walkthrough('Step HALATION with the front command dial on the X-T4', role='test')
def command_dial_halation(camera, guide):
    _walk_options(camera, guide, DIAL_ROW, COMMAND)
    _bind(camera, guide, DIAL_ROW, ACTION)
    assert _binding(camera, COMMAND) != 0
    before = _strength(camera)
    with guide.step('Turn the front command dial one click'):
        camera.set_input('front_command_dial', 'turn', steps=1)
        camera.wait_until(lambda: _strength(camera) != before, 'HALATION to step')
    assert _strength(camera) in ((before + 1) % STRENGTHS, (before - 1) % STRENGTHS), (before, _strength(camera))

    _bind(camera, guide, DIAL_ROW, 'DEFAULT')
    assert _binding(camera, COMMAND) == 0
    assert camera.focal_health().error == 0
