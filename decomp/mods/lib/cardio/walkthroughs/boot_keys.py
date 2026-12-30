"""MENU (the OK button) pressed while the camera powers on.

Pressing MENU while the camera starts once froze or crashed it, repeatably. Each guide turns POWER off, then on with the
boot_load card (54 recipes, card films, SETTINGS.JSN with pins, favorites, a
dial binding, the X100VI theme and the TILES film icons) and presses a key at
a fixed guest time after the cold boot's first instruction: before idle REC
(stock ignores it), around idle REC, or while FujiMod still loads the card.
The camera must reach idle REC, finish loading the card, keep its task stacks,
and answer MENU afterwards.

The emulator reaches idle REC about 1.43 s after power on and loads this card
about 0.5 s later; the camera is slower, so the times only pick boot phases.
Not reproduced here as of card 20261107h: these guides pass on 07h and 07b.

menu_at_rec presses just before idle REC and holds past it. On unpaced bodies
stock consumes that press into a menu before the strict boot's idle-REC gate,
so the boot never reports ready; the guide only runs where the paced pump's
MENU/OK gate makes the pre-REC press harmless (the unpaced ignored-press
phases are still covered by menu_before_rec and menu_held_from_power_on).
"""
from tools.walkthroughs.card_json import card_json
import json

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files
from emulator.viewer.native_menu import TICKS_PER_SECOND
from decomp.mods.lib.bindings.gen_catalog import stock_actions
from tools.walkthroughs.applicability import needs_linked

from .boot_load import FILES, UI_TASK, TIMER_TASK, UILIB_TASK, stack_headroom
from .boot_load import status, task_stacks, wait_card_loaded

HOLD_SECONDS = 0.12
ISO = next(action for action in stock_actions('x70-110') if action['id'] == 'iso')
ISO_800 = next(value for value in ISO['values'] if value['number'] == 800)


def _card():
    files = dict(FILES)
    settings = card_json(files['FUJIMOD/SETTINGS.JSN'])
    settings['recipes']['active'] = 1
    settings['controls'] = {'dial': {'version': 3, 'exposure_compensation_dial': {
        'action': 'iso', 'positions': [ISO_800['name']] * 19}}}
    settings['menu'] = {'style': 'x100vi'}
    settings['film_icons'] = {'pack': 'tiles'}
    files['FUJIMOD/SETTINGS.JSN'] = json.dumps(settings).encode('ascii')
    return files


CARD = _card()


def _events(camera, start, schedule):
    events = []
    for at, key, hold in schedule:
        control = camera._key_control(key)
        events.append((start + round(at * TICKS_PER_SECOND), control, False, key))
        events.append((start + round((at + hold) * TICKS_PER_SECOND), control, True, key))
    return sorted(events)


def _actuator(board, control, seconds):
    """The checked contact actuator for `control` on the panel installed now.

    The builder boots on a provisional panel without the firmware's ADC
    calibration and installs the calibrated one at REC; a key whose contact
    the installed panel lacks cannot be pressed yet."""
    from emulator.testbed.contact_inputs import ContactInputs
    from tools.raw_exposure.remote import connect_controls
    installed = {row['id']: row for row in card_json(board.native.control_state())['inputs']}
    row = installed.get(control)
    if row is None or row.get('supported') is not True:
        raise RuntimeError(f'The native panel cannot press {control} {seconds:.3f} s after power on: '
                           + str(row and row.get('unavailable')))
    contacts = ContactInputs(board, driver=connect_controls(board), ready=lambda *a: True,
                             advance=lambda ticks: None)
    return contacts._actuator(control)['id']


def _apply_due(board, events, start, log):
    while events and board.virtual_ticks >= events[0][0]:
        _, control, release, key = events.pop(0)
        seconds = (board.virtual_ticks - start) / TICKS_PER_SECOND
        board.native.contact_input(_actuator(board, control, seconds), None, release)
        log.append(dict(key=key, release=release, seconds=seconds))


def power_on_pressing(camera, guide, schedule):
    """POWER off and on, pressing (seconds after power on, key, hold) contacts
    during the cold boot; contacts due after idle REC follow at their times.
    Returns the press log and the boot's seconds to idle REC."""
    state = dict(log=[])

    def progress(board):
        # The cold boot reports each step of about a million instructions
        # on its board; times count from the first.
        if state.get('board') is not board:
            start = board.virtual_ticks
            state.update(board=board, start=start, events=_events(camera, start, schedule))
        _apply_due(board, state['events'], state['start'], state['log'])
        state['boot_seconds'] = (board.virtual_ticks - state['start']) / TICKS_PER_SECOND

    title = f'Turn POWER off and on, pressing {[(at, key) for at, key, _ in schedule]}'
    with guide.fixture(title):
        camera.power_cycle(on_progress=progress)
    board, events = camera.board, state['events']
    if events:
        with guide.fixture('The presses due after idle REC, at their times'):
            while events:
                _apply_due(board, events, state['start'], state['log'])
                camera.check(camera.session.run({'limit': 250_000, 'pixels': False}))
    guide.report['boot_keys'] = dict(schedule=schedule, presses=state['log'], boot_seconds=state['boot_seconds'])
    print('BOOT KEYS', schedule, 'idle REC after', round(state['boot_seconds'], 3), 's; presses', state['log'],
          flush=True)
    return state


def check_after(camera, guide):
    wait_card_loaded(camera)
    with guide.step('The card finished loading'):
        current = status(camera)
        assert current['result'] >= 0 and current['count'] == 54, current
    stacks = task_stacks(camera)
    watched = {task: stacks.get(task) for task in (UI_TASK, TIMER_TASK, UILIB_TASK)}
    guide.report['task_stack_untouched'] = {str(task): value for task, value in watched.items()}
    print('BOOT KEYS stack untouched bytes', watched, flush=True)
    assert all(value is not None and value >= stack_headroom(camera, task)
               for task, value in watched.items()), watched
    camera.return_to_shooting()
    with guide.step('MENU opens the SHOOTING MENU'):
        camera.press('menu')
        assert camera.menu_is_open()
    camera.return_to_shooting()


def _guide(name, title, schedule, menu_open):
    @card_files(CARD)
    @walkthrough(title, role='test')
    def guide(camera, guide):
        camera.set_focus_mode('mf')
        power_on_pressing(camera, guide, schedule)
        if menu_open:
            camera.wait_until(camera.menu_is_open, 'SHOOTING MENU opened by the press', seconds=2)
        check_after(camera, guide)
    guide.__name__ = name
    return guide


GUIDES = (
    ('menu_before_rec', 'Press MENU 0.5 s after POWER on: ignored, the camera starts', [(0.5, 'menu', HOLD_SECONDS)], False),
    ('menu_held_from_power_on', 'Hold MENU from POWER on for 3 s: the camera starts', [(0.05, 'menu', 3.0)], False),
    ('menu_at_rec', 'Press MENU just before shooting is ready, held past it: ignored, the camera starts',
     [(1.36, 'menu', 0.4)], False),
    ('menu_while_loading', 'Press MENU while the card loads: the menu opens, the card finishes loading',
     [(1.8, 'menu', HOLD_SECONDS)], True),
    ('menu_twice_while_loading', 'Press MENU, BACK and MENU again while the card loads',
     [(1.7, 'menu', HOLD_SECONDS), (1.85, 'back', HOLD_SECONDS), (2.0, 'menu', HOLD_SECONDS)], True),
    ('back_while_loading', 'Press BACK (DISP) while the card loads: the camera answers',
     [(1.8, 'back', HOLD_SECONDS)], False),
)
for _name, _title, _schedule, _open in GUIDES:
    globals()[_name] = _guide(_name, _title, _schedule, _open)
# The pre-REC MENU press is only harmless where the paced pump's MENU/OK gate
# links; see the module docstring.
menu_at_rec = needs_linked('FM_cardioPaceStatus')(menu_at_rec)
