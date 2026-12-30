"""AE BKT SETTING through native input: the SHOOTING MENU row appears only in
AE BKT drive, and every FRAMES, STEP and SEQUENCE SETTING choice is applied,
shot and checked against the stock exposure plan and the three saved JPEGs."""
import io
import json
import struct

from PIL import Image

from emulator.viewer.menu_rows import row_statuses
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.developed_effects import SCENE_HEIGHT, SCENE_WIDTH, settle_exposure
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.framing.outcomes import apply_menu_choice
from tools.walkthroughs.menu_labels import HIDDEN, row_status as menu_row_status
from tools.walkthroughs import saved_settings
from tools.walkthroughs.stock_settings import value as stock_value

AE_BKT = 7              # DRIVE row value
AE_BKT_DRIVE = 4        # ui_input_settings.cont_mode
NATIVE_HIDDEN = 3       # native item status of a hidden row
PLAN_OFFSETS = 0x2a8    # record_capture_request_state, X-E2S 1.11 (NOTES.md)
PLAN_COUNT = 0x2d0
SETTINGS = 'FUJIMOD/SETTINGS.JSN'
FEATURE_KEY = 320
SCENE_GRAYS = (20, 80)
STRIPE_WIDTH = SCENE_WIDTH // 6
ITEM = ref(menu='ae_bkt_setting_item')

FRAMES = (('+3', (0, 1, 2)), ('+/-3', None), ('-3', (0, -1, -2)))
STEPS = ('1/3 EV', '2/3 EV', '1 EV', '1 1/3 EV', '1 2/3 EV', '2 EV', '2 1/3 EV', '2 2/3 EV', '3 EV')
SEQUENCES = (('0 > - > +', (0, -1, 1)), ('- > 0 > +', (-1, 0, 1)), ('+ > 0 > -', (1, 0, -1)))
STORED_FRAMES = ('plus_3', 'pm_3', 'minus_3')
STORED_STEPS = ('1_3', '2_3', '1', '4_3', '5_3', '2', '7_3', '8_3', '3')
STORED_SEQUENCES = ('zero_minus_plus', 'minus_zero_plus', 'plus_zero_minus')


def step_offset(step):
    return (100 * (step + 1) + 1) // 3


def select_drive(camera, guide, value, title):
    from emulator.viewer.stock_menu import descriptor
    with guide.step(title):
        camera.press('drive', navigation=True)
        menu = camera.menu()
        drive = menu['parent_pointer'] or menu['pointer']
        rows = descriptor(camera.board.read_memory, drive, camera.catalog.menu_layout,
                          root_count=camera.catalog.data['menus']['root_count'])['raw_items']
        target, = (row['child_pointer'] for row in rows if row['value'] == value)
        if menu['parent_pointer']:
            camera.press('left', navigation=True)
        camera.until('down', lambda menu: menu['pointer'] == target, 16)
        camera.press('menu')
        camera.return_to_shooting()


def row_status(camera):
    status = menu_row_status(camera, ITEM)
    camera.return_to_shooting()
    return status


def sequence_status(camera):
    """SEQUENCE SETTING's native row status on the AE BKT SETTING page."""
    camera.select_menu_item(ref(menu='ae_bkt_frames_step_item'))
    menu = camera.menu()
    statuses = row_statuses(menu)
    camera.return_to_shooting()
    assert statuses.get(2, NATIVE_HIDDEN) != NATIVE_HIDDEN, statuses
    return statuses[2]


def saved(camera, key, default, expected, symbol, index):
    """The applied value is live at once and reaches SETTINGS.JSN."""
    assert camera.word(camera.symbols[symbol]) == index, (symbol, index)

    def ready():
        document = saved_settings.saved(camera)
        return isinstance(document, dict) and document.get('ae_bkt', {}).get(key, default) == expected
    camera.wait_until(ready, f'{SETTINGS} ae_bkt.{key} = {expected}', seconds=15)


def dark_scene(camera, guide):
    # Dark stripes preserve visible scene detail and room for positive EV.
    with guide.fixture(f'Gray stripes at sRGB {SCENE_GRAYS[0]} and {SCENE_GRAYS[1]}'):
        row = b''.join(bytes([SCENE_GRAYS[x // STRIPE_WIDTH % 2]]) * 3 for x in range(SCENE_WIDTH))
        camera.set_scene_rgb(SCENE_WIDTH, SCENE_HEIGHT, row * SCENE_HEIGHT)
    settle_exposure(camera)


def shoot(camera, guide, title, expected):
    """One AE BKT press: three JPEGs, the plan's offsets as expected, and
    the saved frames ordered by exposure where their offsets differ."""
    plan = camera.symbols['record_capture_request_state']
    camera.return_to_shooting()
    settle_exposure(camera)
    with guide.step(title):
        photo = camera.take_photo(expected_count=3, hold_frames=3)
    count = camera.word(plan + PLAN_COUNT)
    offsets = list(struct.unpack('<3h', bytes(camera.board.read_memory(plan + PLAN_OFFSETS, 6, 0))))
    assert count == 3 and offsets == list(expected), (count, offsets, expected)
    means = []
    for row in photo['photos']:
        with Image.open(io.BytesIO(camera.card_file(row['path']))) as image:
            gray = image.convert('L').resize((256, 170))
            means.append(sum(gray.getdata()) / (256 * 170))
    # The emulator meters the first frame on its own; frames 2 and 3 share
    # one metering, so their brightness follows their offsets.
    if offsets[1] != offsets[2]:
        assert (means[1] - means[2]) * (offsets[1] - offsets[2]) > 0, (offsets, means)
    guide.report.setdefault('ae_bkt_shots', []).append(dict(offsets=offsets, means=means))
    camera.return_to_shooting()


def listed_row(camera, guide):
    """X-Processor Pro lists AE BKT SETTING in every drive mode, as stock lists its other BKT settings."""
    with guide.step(t'Choose {ITEM.path()}'):
        camera.select_menu_item(ITEM)
    camera.open_menu_item(ITEM)
    with guide.step(t'{ITEM}', 'Choose the frames, step and order of the bracket.'):
        rows = {row['value'] for row in camera.menu()['raw_items']}
        assert len(rows) == 2, camera.menu()
    for name in ('ae_bkt_frames_step_item', 'ae_bkt_sequence_item'):
        camera.select_menu_item(ref(menu=name))
    camera.return_to_shooting()


@still_capture_inputs
@walkthrough('Open AE BKT SETTING in AE BKT drive', role='hero',
             feature='ae_bkt_setting', hero=ITEM)
def row(camera, guide):
    if getattr(camera, 'menu_graph', None) is not None:
        listed_row(camera, guide)
        return
    camera.prepare_still_capture()
    with guide.step('The SHOOTING MENU has no AE BKT SETTING in STILL IMAGE drive'):
        assert row_status(camera) == HIDDEN
    select_drive(camera, guide, AE_BKT, 'Select AE BKT in DRIVE')
    assert stock_value(camera, 'cont_mode') == AE_BKT_DRIVE
    item = ITEM
    with guide.step(t'Choose {item.path()}'):
        assert row_status(camera) != HIDDEN
        camera.shooting_menu()
        camera.select_menu_item(item)
    camera.open_menu_item(item)
    with guide.step(t'{item}', 'Choose the frames, step and order of the bracket.'):
        assert camera.menu()['setting_id'] == camera.setting_id(
            camera.inventory.items[camera.symbols['ae_bkt_setting_item']]), camera.menu()
    camera.return_to_shooting()


@still_capture_inputs
@walkthrough('Choose each AE BKT SEQUENCE SETTING', start_from=row)
def sequences(camera, guide):
    dark_scene(camera, guide)
    step = step_offset(0)
    for index, (label, order) in enumerate(SEQUENCES):
        apply_menu_choice(camera, guide, 'ae_bkt_sequence_item', index, label)
        saved(camera, 'sequence', 'zero_minus_plus', STORED_SEQUENCES[index], 'FM_aeBktSetting_sequence', index)
        shoot(camera, guide, f'Shoot AE BKT {label}', [m * step for m in order])


def choose_steps(camera, guide, indices):
    dark_scene(camera, guide)
    for index in indices:
        label = STEPS[index]
        apply_menu_choice(camera, guide, 'ae_bkt_step_item', index, label)
        saved(camera, 'step', '1_3', STORED_STEPS[index], 'FM_aeBktSetting_step', index)
        shoot(camera, guide, f'Shoot AE BKT at {label}', [m * step_offset(index) for m in SEQUENCES[0][1]])


@still_capture_inputs
@walkthrough('Choose AE BKT STEP 1/3 to 1 EV', start_from=row)
def steps_to_1(camera, guide):
    choose_steps(camera, guide, (0, 1, 2))


@still_capture_inputs
@walkthrough('Choose AE BKT STEP 1 1/3 to 2 EV', start_from=row)
def steps_to_2(camera, guide):
    choose_steps(camera, guide, (3, 4, 5))


@still_capture_inputs
@walkthrough('Choose AE BKT STEP 2 1/3 to 3 EV', start_from=row)
def steps_to_3(camera, guide):
    choose_steps(camera, guide, (6, 7, 8))


@still_capture_inputs
@walkthrough('Choose each AE BKT FRAMES', start_from=row)
def frames(camera, guide):
    dark_scene(camera, guide)
    step = step_offset(0)
    statuses = [sequence_status(camera)]
    for index, (label, multiples) in enumerate(FRAMES):
        apply_menu_choice(camera, guide, 'ae_bkt_frames_item', index, label)
        saved(camera, 'frames', 'pm_3', STORED_FRAMES[index], 'FM_aeBktSetting_frames', index)
        statuses.append(sequence_status(camera))
        assert (statuses[-1] == statuses[0]) == (multiples is None), statuses
        shoot(camera, guide, f'Shoot AE BKT {label} frames',
              [m * step for m in (multiples or SEQUENCES[0][1])])


@card_files({SETTINGS: json.dumps({'mods': {'hidden': [FEATURE_KEY]},
                                   'ae_bkt': {'step': '3', 'sequence': 'plus_zero_minus'}}).encode('ascii')})
@still_capture_inputs
@walkthrough('Hidden AE BKT SETTING leaves stock AE BKT')
def hidden(camera, guide):
    camera.prepare_still_capture()
    select_drive(camera, guide, AE_BKT, 'Select AE BKT in DRIVE')
    with guide.step('The SHOOTING MENU has no AE BKT SETTING while the feature is hidden'):
        assert row_status(camera) == HIDDEN
    dark_scene(camera, guide)
    shoot(camera, guide, 'Shoot stock AE BKT', [0, step_offset(0), -step_offset(0)])
