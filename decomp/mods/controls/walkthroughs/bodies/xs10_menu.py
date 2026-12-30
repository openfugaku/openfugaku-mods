"""X-S10 3.11: SET UP > BUTTON/DIAL SETTING > COMMAND CONTROL and REC BUTTON in the Focal menu, through the keypad.

The build places one row per control in the stock BUTTON/DIAL SETTING table (lib/menu-tree/xpp), which the Focal page draws;
lib/bindings/xp4 lists DEFAULT and then each bindable action whose mod is on the card and whose name the card's
binding vocabulary holds. On the X-S10 card those are ASPECT RATIO, SURROUND VIEW, NEXT FRAMING GUIDELINE and
halation's three settings, HALATION, HALATION COLOR and HALATION SIZE, on both controls; RANDOM EFFECTS is not on the
card. With snap-focus on the card, REC BUTTON also lists its trigger SNAP FOCUS, after SURROUND VIEW. The other commands that mods declare come last: zone-focus's SET HYPERFOCAL and
raw-view's RAW VIEW ASSIST. SNAP FOCUS and SET HYPERFOCAL act in MF only; the binding and the row do not depend on the
focus mode.
The guide walks each row's picker through the shared published-state navigation (`emulator.viewer.xs10_311.focal_nav`):
it applies every choice, DEFAULT last, and reads the control's binding back from fujimod_bindings[] by its saved name
in the linked fujimod_binding_names table. It does not press REC or turn the dial; snap-focus/walkthroughs/bodies/xs10_button.py presses REC and
binds REC BUTTON with `choose`. The button row is named REC BUTTON (CONTROLS_FN1_KEY_IS_REC_BUTTON): stock gives the key
it binds, 0x21, to the movie record button.
"""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xs10_311 import focal_nav as nav

SET_UP = 'SET UP'
GROUP = 'BUTTON/DIAL SETTING'
# (caption, saved binding name, a symbol of the mod that provides it, whether only REC BUTTON lists it), in picker
# order: lib/bindings/xp4's actions[], with the triggers after SURROUND VIEW, then the commands that mods declare for
# a button, in declaration order. A choice is listed while its mod is on the card.
CHOICES = (('ASPECT RATIO', 'aspect_ratio', 'shape_aspect_item', False),
           ('SURROUND VIEW', 'surround_view', 'shape_surround_item', False),
           ('SNAP FOCUS', 'snap_focus', 'FM_FocusXp4_presetMoves', True),
           ('NEXT FRAMING GUIDELINE', 'next_framing_guideline', 'shape_guideline_item', False),
           ('HALATION', 'halation_strength', 'halation_strength_item', False),
           ('HALATION COLOR', 'halation_color', 'halation_color_item', False),
           ('HALATION SIZE', 'halation_size', 'halation_size_item', False),
           ('RAW VIEW ASSIST', 'raw_view', 'raw_view_enabled', True),
           ('SET HYPERFOCAL', 'set_hyperfocal', 'zone_view', True))
# lib/bindings/xp4 control_names order (fujimod_bindings[] index).
COMMAND, REC = 0, 1
ROWS = ((COMMAND, 'COMMAND CONTROL'), (REC, 'REC BUTTON'))


def _linked(camera, name):
    try:
        camera.mod_address(name)
    except KeyError:
        return False
    return True


def choices(camera, control):
    """{caption: saved binding name} of the choices the control's row lists on this card, in picker order."""
    return {'DEFAULT': 'stock', **{label: name for label, name, symbol, button in CHOICES
                                   if (control == REC or not button) and _linked(camera, symbol)}}


def _binding(camera, control):
    """The saved name of the control's live binding."""
    binding = camera.word(camera.mod_address('fujimod_bindings') + 4 * control)
    name = camera.word(camera.mod_address('fujimod_binding_names') + 4 * binding)
    return camera.read(name, 32).split(b'\0')[0].decode('ascii')


def _open_group(camera):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, SET_UP))
    nav.enter_group(camera, GROUP)


def choose(camera, guide, control, label):
    """Bind ROWS[control] to the choice `label` from the shooting screen and close the page."""
    title = ROWS[control][1]
    _open_group(camera)
    nav.open_picker(camera, title)
    with guide.step(f'Choose {title} > {label}'):
        nav.apply_choice(camera, list(choices(camera, control)).index(label))
    nav.wait_row_shows(camera, title, label)
    nav.leave_group(camera)
    nav.close_page(camera)


def _walk(camera, guide, control, title):
    expected = choices(camera, control)
    assert _binding(camera, control) == 'stock', (title, _binding(camera, control))
    _open_group(camera)
    listed = nav.walk_picker(camera, guide, title, lambda: _binding(camera, control), expected)
    assert listed == list(expected), (title, listed)
    assert _binding(camera, control) == 'stock', (title, _binding(camera, control))
    nav.leave_group(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0


@walkthrough('Choose COMMAND CONTROL bindings on the X-S10', role='test')
def command_control_row(camera, guide):
    _walk(camera, guide, *ROWS[COMMAND])


@walkthrough('Choose REC BUTTON bindings on the X-S10', role='test')
def fn1_button_row(camera, guide):
    _walk(camera, guide, *ROWS[REC])
