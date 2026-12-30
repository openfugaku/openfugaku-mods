"""INTERVAL PRIORITY MODE through native input: the row follows INTERVAL TIMER
SHOOTING, each choice is applied and saved, and in a dim scene at ISO 200 a
1-second interval run takes no exposure longer than the interval only with ON."""
import json

from emulator.viewer.native_menu import TICKS_PER_SECOND
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.developed_effects import SCENE_HEIGHT, SCENE_WIDTH
from tools.walkthroughs.framing.outcomes import apply_menu_choice

from .number_of_times import FEATURE_KEY, INTERVAL, choose_times, observe, open_number_of_times
from .shooting import jpegs
from .smoothing import PHOTOMETRY_ROW, SOFTWARE_ND_ROW, assert_hidden, gray_scene
from tools.walkthroughs import saved_settings

SETTINGS = 'FUJIMOD/SETTINGS.JSN'
CHOICES = (('ON', 'on', 1), ('OFF', 'off', 0))
SCENE = 40               # sRGB stripes 20 and 40
DIM_STOPS = 3.0          # at ISO 200 and F1.4 (XF23mm) stock exposes these stripes for about 1.3 s
FRAMES = 3
INTERVAL_SECONDS = 1.02  # a 1 s Tv: whole frame periods plus the curtains' light offset (1.014 s)
PRIORITY = ref(menu='interval_priority_item')
ISO_200 = ref(menu='ui_isoauto_columns_menu_node', key=8)  # the X-E2S row for ISO 200


def saved(camera, stored, value):
    """The applied value is live at once and reaches SETTINGS.JSN."""
    assert camera.word(camera.symbols['FM_intervalTimer_priority']) == value, value

    def ready():
        document = saved_settings.saved(camera)
        if not isinstance(document, dict):
            return False
        return document.get('interval_timer', {}).get('priority', 'off') == stored
    camera.wait_until(ready, f'{SETTINGS} interval_timer.priority = {stored}', seconds=15)


def exposure_seconds(camera):
    """The light time of the last RAW capture, from the curtain comparators;
    None before one, or for a closed-shutter LONG EXPOSURE NR dark frame."""
    state, = json.loads(camera.board.native.device_state_values('exr2-isp-image-input'))
    exposure = state['state'].get('raw_exposure')
    if not exposure or exposure.get('shutter_closed'):
        return None
    return exposure['exposure']['seconds']


def dim_scene(camera, guide):
    """The same stripes with DIM_STOPS less scene light: darker pixels fail the
    black-frame check."""
    white = camera.board.imaging_hardware['capture_color']['radiometry']['white_luminance'] / 2 ** DIM_STOPS
    with guide.fixture(f'Gray stripes at sRGB {SCENE // 2} and {SCENE}, white {white:.3g} cd/m2'):
        row = b''.join(bytes([(SCENE // 2, SCENE)[x // 64 % 2]]) * 3 for x in range(SCENE_WIDTH))
        camera.set_scene_rgb(SCENE_WIDTH, SCENE_HEIGHT, row * SCENE_HEIGHT, white_luminance=white)


def dark_run(camera, guide, value, label):
    """A FRAMES-frame 1-second interval run at ISO 200 in a dim scene;
    returns each new exposure in seconds once the run has ended."""
    apply_menu_choice(camera, guide, 'interval_priority_item', 1 - value, label)
    saved(camera, 'on' if value else 'off', value)
    camera.return_to_shooting()
    with guide.step('Set the focus mode selector to M; AF finds nothing to focus on in the dark'):
        camera.set_focus_mode('mf')
    item = ISO_200
    with guide.step(t'Choose {item.path()}: with ISO AUTO, stock raises ISO before it slows the shutter'):
        camera.shooting_menu()
        camera.select_menu_item(item)
        camera.press('ok', navigation=True)
        camera.return_to_shooting()
    dim_scene(camera, guide)
    open_number_of_times(camera, guide, 'NUMBER OF TIMES')
    choose_times(camera, FRAMES)
    for key in ('left', 'up', 'left', 'down'):
        camera.press(key, navigation=True)
    with guide.step(f'Start a 1-second interval run with INTERVAL PRIORITY MODE {label}'):
        shot = jpegs(camera)
        camera.press('ok', navigation=True)
    # Stock's exposures longer than the interval keep it busy from the first
    # frame; the run closing the menu is START's effect.
    camera.press('ok', capture=False, consumed=lambda: not camera.menu_active())
    seconds = []

    def frames():
        # Reading the image input serializes its frame: at most once a virtual second.
        if camera.board.virtual_ticks - frames.read >= TICKS_PER_SECOND:
            frames.read = camera.board.virtual_ticks
            exposure = exposure_seconds(camera)
            if exposure is not None and (not seconds or exposure != seconds[-1]):
                seconds.append(exposure)
        return (jpegs(camera) or 0) >= shot + FRAMES and camera.render_probe()['ui_idle']
    frames.read = camera.board.virtual_ticks
    camera.wait_until(frames, f'{FRAMES} interval frames', seconds=60, track_frames=False)
    guide.report['exposure_seconds'] = seconds
    return seconds


@still_capture_inputs
@walkthrough('Open INTERVAL PRIORITY MODE', role='hero', feature='interval_timer', hero=PRIORITY)
def row(camera, guide):
    camera.prepare_still_capture()
    item = PRIORITY
    with guide.step(t'Choose {item.path()}'):
        camera.shooting_menu()
        camera.select_menu_item(item)
        menu = camera.menu()
        # Stock's SHOOTING list places the row after INTERVAL TIMER SHOOTING.
        # Focalized UI places it in its own tree; opening it checks the setting.
        if menu.get('owner') != 'focalized-ui':
            keys = [row['value'] for row in menu['raw_items']]
            at = keys.index(INTERVAL.key)
            assert menu['cursor'] == at + 1, (menu['cursor'], [hex(k) for k in keys])
            assert keys[at + 3] in (SOFTWARE_ND_ROW, PHOTOMETRY_ROW), [hex(k) for k in keys]
    camera.open_menu_item(item)
    with guide.step(t'{item}'):
        assert camera.menu()['setting_id'] == camera.setting_id(
            camera.inventory.items[camera.symbols['interval_priority_item']]), camera.menu()
    camera.return_to_shooting()


@still_capture_inputs
@walkthrough('Each INTERVAL PRIORITY MODE choice is saved', start_from=row)
def choices(camera, guide):
    for label, stored, value in CHOICES:
        apply_menu_choice(camera, guide, 'interval_priority_item', 1 - value, label)
        saved(camera, stored, value)


@still_capture_inputs
@walkthrough('INTERVAL PRIORITY MODE ON keeps exposures within the interval', start_from=row)
def run_on(camera, guide):
    seconds = dark_run(camera, guide, 1, 'ON')
    with guide.step('Every exposure is no longer than the 1-second interval'):
        assert seconds and all(s <= INTERVAL_SECONDS for s in seconds), seconds


@still_capture_inputs
@walkthrough('INTERVAL PRIORITY MODE OFF leaves stock exposures', start_from=row)
def run_off(camera, guide):
    seconds = dark_run(camera, guide, 0, 'OFF')
    with guide.step('In the same scene, stock exposures are longer than the interval'):
        assert any(s > INTERVAL_SECONDS for s in seconds), seconds


@still_capture_inputs
@walkthrough('Hiding INTERVAL TIMER SHOOTING removes INTERVAL PRIORITY MODE', start_from=row)
def hidden(camera, guide):
    apply_menu_choice(camera, guide, f'fm_feature_row_{FEATURE_KEY}', 1, 'HIDE')
    with guide.step('The SHOOTING MENU has no INTERVAL PRIORITY MODE'):
        assert_hidden(camera, PRIORITY)
