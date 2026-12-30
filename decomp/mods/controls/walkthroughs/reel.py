"""The EV dial and updater story for the homepage."""
from fractions import Fraction

from fujimod.walkthroughs import ref, walkthrough
from emulator.testbed.guest_calls import guest_call

from decomp.mods.lib.bindings.gen_catalog import stock_actions
from tools.walkthroughs.applicability import needs, needs_binding_action, needs_built
from tools.walkthroughs.fixtures import card_files, settings_loaded
from tools.walkthroughs.framing.outcomes import ASPECTS, _graphics, assert_recording, wait_for_choice_close
from tools.walkthroughs.heroes import scenario
from tools.walkthroughs.menu_labels import select_row
from tools.walkthroughs.reels import Reel, playback_scene
from tools.walkthroughs.text_entry import shown_texts

from ._menu import apply_option, control_path, focus_option, press
from .controls import _ev_dial
from .hero import EV_DIAL, aspect_dial_notches
from .picker import binding_action_index
from .selection import saved_binding

BUTTON_DIAL = 'button-dial-setting'
UNLOCKED = 'set-up--button-dial-setting--unlocked-controls'


def _assign(camera, reel, action, label):
    reel.title(BUTTON_DIAL, UNLOCKED)
    with reel.navigate():
        path = control_path(camera, EV_DIAL)
        select_row(camera, *path[:-1])
    reel.frame(1.1)
    with reel.follow():
        row = select_row(camera, *path)
    with reel.hold('UNLOCKED CONTROLS shows EV DIAL'):
        assert row['label'] == 'EV DIAL'
    with reel.follow():
        press(camera, 'ok', lambda current: current.depth == 3, 'the EV DIAL page')
    reel.frame(1)
    with reel.follow():
        opened = press(camera, 'ok', lambda current: current.picker, 'the FUNCTION choices')
    reel.frame(.7)
    index = binding_action_index(camera, action)
    with reel.follow():
        selected = focus_option(camera, opened, index)
    with reel.hold(f'Highlight {label} in the EV DIAL function list'):
        assert selected.picker_key == index
    with reel.follow():
        apply_option(camera, selected)
        wait_for_choice_close(camera)
    with reel.hold(f'EV DIAL shows FUNCTION {label}', seconds=1.6):
        assert any(label in text for text in shown_texts(camera))


def _iso_action(camera):
    actions = stock_actions(camera.catalog.firmware_id)
    return next(action for action in actions if action['id'] == 'iso')


def _ev_iso_positions(camera, iso_action):
    positions = camera.control_positions('exposure_compensation_dial')
    ordered = sorted(Fraction(position['id'].replace('−', '-')) for position in positions)
    ranks = (min(12, len(ordered) - 2), 9, 6, 3, 0)
    assert ranks[0] > ranks[1], ('EV dial has too few positions for five ISO changes', len(ordered))
    result = []
    for rank in ranks:
        notch = ordered[rank] * 3
        assert notch.denominator == 1, ('EV dial position is not a third-stop increment', ordered[rank])
        # ISO uses POSITION_BASE with key 8: rank zero starts at ISO 200.
        key = 8 + rank
        iso, = [value for value in iso_action['values'] if value['key'] == key]
        number = iso['number']
        assert isinstance(number, int), ('EV dial mapped to nonnumeric ISO', ordered[rank], iso)
        result.append((int(notch), key, number))
    numbers = [number for _, _, number in result]
    assert len(set(numbers)) == 5 and numbers == sorted(numbers, reverse=True), (
        'EV dial must offer five distinct descending ISO values', numbers)
    return result


def _setting_banner(camera, setting, key, frame, previous_ink):
    display, board = camera.focalized_ui_display, camera.board
    observed_ink = None

    def presented():
        nonlocal observed_ink
        if (camera.word('Focalized_observedSettingChange') != setting
                or camera.word('Focalized_observedSettingChangeKey') != key
                or not display.presented_after(board, frame) or display.assets_pending(board)):
            return False
        pixels, = _graphics(camera)
        # Inside the centered 180 by 96 setting plate at y120, away from its edges.
        plate = pixels[126:210, 278:442]
        dark = (plate[:, :, :3].max(axis=2) < 8) & (plate[:, :, 3] == 128)
        ink = (plate[:, :, :3].min(axis=2) >= 210) & (plate[:, :, 3] >= 230)
        if dark.mean() < .70 or ink.sum() < 200:
            return False
        observed_ink = ink.tobytes()
        return observed_ink != previous_ink

    camera.wait_until(presented, f'setting {setting}, key {key} drawn in the Focal banner', track_frames=False)
    return observed_ink


def _turn_dial(camera, reel):
    iso_action = _iso_action(camera)
    reel.title(BUTTON_DIAL, UNLOCKED + '--ev-dial')
    with reel.navigate():
        camera.return_to_shooting()
        camera.wait_until(
            lambda: saved_binding(camera, 'exposure_compensation_dial', 'iso'),
            'the saved EV dial assignment')
        camera.set_display_level('standard')
    iso_positions = _ev_iso_positions(camera, iso_action)
    with reel.wait():
        # Live view brightens after the menu closes; turn the dial once it has.
        reel.guide.pause(.4)
    previous_ink = None
    for notch, key, value in iso_positions:
        applied = camera.word('fujimod_binding_actions_applied')
        frame = camera.focalized_ui_display.frame_count(camera.board)
        with reel.hold(f'EV dial selects ISO {value}', seconds=1 if value == 200 else .4):
            _ev_dial(camera, reel.guide, notch,
                     lambda: (camera.word('fujimod_binding_actions_applied') > applied
                              and camera.word('Focalized_observedSettingChange') == iso_action['setting']
                              and camera.word('Focalized_observedSettingChangeKey') == key), capture=False)
            current = guest_call(camera.board, camera.symbols['ui_setting_current_value'], iso_action['setting'])
            assert current == key, (notch, current, key, value)
            previous_ink = _setting_banner(camera, iso_action['setting'], key, frame, previous_ink)


def _open_updates(camera):
    camera.open_menu_item(ref(menu='fujimod_setup_item'))
    board = camera.board
    def snapshot():
        return camera.focalized_ui_menu.snapshot(board)
    camera.wait_until(lambda: 'FUJIMOD SET-UP' in shown_texts(camera, title=True),
                      'the FUJIMOD SET-UP page', track_frames=False)
    for _ in range(snapshot().item_count):
        page = snapshot()
        if page.focused_label.utf8 == b'CHECK FOR UPDATES':
            camera.press('ok', capture=False)
            # The title names the focused row, so it already reads CHECK FOR
            # UPDATES on FUJIMOD SET-UP; the opened page is one level deeper.
            camera.wait_until(lambda: snapshot() is not None and snapshot().depth > page.depth,
                              'the CHECK FOR UPDATES page', track_frames=False)
            return page.depth + 1
        camera.press('down', capture=False)
        camera.wait_until(lambda: snapshot() is not None and snapshot().focused != page.focused,
                          'the next FUJIMOD SET-UP row', track_frames=False)
    raise AssertionError('FUJIMOD SET-UP did not offer CHECK FOR UPDATES')


@needs_built('focalized-ui')
@needs(ref(menu=EV_DIAL))
@needs_binding_action('iso')
@card_files({'FUJIMOD/SETTINGS.JSN': b'{"menu":{"style":"fujimod"}}'})
@walkthrough('Assign ISO to the EV dial and turn it', role='test')
def iso(camera, guide):
    reel = Reel(guide)
    with reel.wait():
        settings_loaded(camera, 'x70_menu_settings')
        assert camera.word('x70_menu_style_selected') == 5
    with scenario(guide, 'reel-iso-on-ev-dial'):
        _assign(camera, reel, 'iso', 'ISO')
        _turn_dial(camera, reel)


@needs_built('focalized-ui', 'aspect-ratio')
@needs(ref(menu=EV_DIAL))
@needs(ref(menu='shape_aspect_item'))
@needs_binding_action('aspect_ratio')
@card_files({'FUJIMOD/SETTINGS.JSN': b'{"menu":{"style":"fujimod"}}'})
@walkthrough('Assign ASPECT RATIO to the EV dial and turn it', role='test')
def controls(camera, guide):
    reel = Reel(guide)
    with reel.navigate():
        settings_loaded(camera, 'x70_menu_settings')
        assert camera.word('x70_menu_style_selected') == 5
        camera.set_display_level('standard')
        # Exercise the setting banner without an ASPECT RATIO tile and
        # without opening Q before the first turn.
        grid = camera.catalog.grid
        assert all(camera.q_assignment(slot) != 'shape_aspect_item'
                   for slot in range(grid['rows'] * grid['columns']))
        playback_scene(camera, guide, '15.webp', 'Waterfall over a rocky stream')
    with scenario(guide, 'reel-aspect-on-ev-dial'):
        _assign(camera, reel, 'aspect_ratio', 'ASPECT RATIO')
        reel.title(BUTTON_DIAL, UNLOCKED + '--ev-dial')
        with reel.follow():
            camera.return_to_shooting()
        with reel.navigate():
            camera.wait_until(
                lambda: saved_binding(camera, 'exposure_compensation_dial', 'aspect_ratio'),
                'the saved EV dial assignment')

        # Read the physical position back independently of the assigned action.
        def check_position(thirds, index):
            label = ASPECTS[index].label
            position = camera.control_position('exposure_compensation_dial')
            actual = Fraction(position.replace('−', '-')) * 3
            assert actual == thirds, position
            assert_recording(camera, index)
            reel.ev_dial = dict(thirds=int(actual), ratio=label)

        indices = {aspect.label: i for i, aspect in enumerate(ASPECTS)}
        setting = camera.qfn_setting_id(camera.inventory.items[camera.symbols['shape_aspect_item']])
        check_position(0, indices['3:2'])
        reel.frame(1.5)
        previous_ink = None
        notches = aspect_dial_notches(camera, len(ASPECTS))
        for label in ('65:24', '3:2', '1:1'):
            index = indices[label]
            thirds = notches[index]
            applied = camera.word('fujimod_binding_actions_applied')
            frame = camera.focalized_ui_display.frame_count(camera.board)
            # The framing can change before the Q artwork reaches the LCD.
            # Start the held shot on the first complete banner.
            with reel.navigate():
                _ev_dial(camera, guide, thirds,
                         lambda: camera.word('fujimod_binding_actions_applied') == applied + 1,
                         capture=False)
                check_position(thirds, index)
            with reel.hold(f'EV dial selects {label}', seconds=2):
                previous_ink = _setting_banner(camera, setting, index, frame, previous_ink)


@needs_built('focalized-ui', 'lib-fujimod-setup-page', 'ota-update')
@needs(ref(menu='fujimod_setup__build__updates_item'))
@walkthrough('Open CHECK FOR UPDATES', start_from=controls, role='test')
def updates(camera, guide):
    reel = Reel(guide)
    reel.title('check-for-updates', 'set-up--fujimod-set-up--check-for-updates')
    with reel.navigate():
        depth = _open_updates(camera)
    with reel.hold('CHECK FOR UPDATES', seconds=1.5):
        assert camera.focalized_ui_menu.snapshot(camera.board).depth == depth
