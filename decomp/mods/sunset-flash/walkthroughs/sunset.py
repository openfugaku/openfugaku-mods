"""SUNSET FLASH on the X-S10 3.11: every choice, through the Focal page's SHOOTING SETTING tab.

lib/exposure/xp4/flash-background records what stock converts for the shooting side (`FM_ExposureXp4_flashBackground`): the exposure
compensation in thirds, the flash compensation, pattern and TTL mode, Auto ISO's slowest shutter speed, face and eye
detection, the focus priorities and the flash kind. The guides raise and lower
the flash by the switch the scanner reads (physical key 60, the debug key POP: port 8, pin 4), which stock turns into
flash kind BUILT_IN. The menu's own settings (`$INPUT`) must hold the owner's values throughout.

The emulator has no flash light, so no guide shows a flash picture."""
import struct
from collections import namedtuple

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs import saved_settings
from tools.walkthroughs.fixtures import card_files, movie_recording_inputs
from tools.walkthroughs.still_photos import saved

from emulator.viewer.xs10_311 import focal_nav as nav

SWITCH, LEVEL, PHOTOMETRY = 'SUNSET FLASH', 'SUNSET FLASH BACKGROUND', 'PHOTOMETRY'
LEVELS = {'+2/3 EV': 2, '+1/3 EV': 1, 'AUTO': 0, '-1/3 EV': -1, '-2/3 EV': -2, '-1 EV': -3}
DEFAULT = 'AUTO'
STANDARD, SLOW = 1, 2          # REC_FLASH TTL modes
BUILT_IN = 1
INPUT = 0x01b880a0             # $INPUT, the menu's settings
# exposure, flash compensation, pattern, TTL mode, slowest shutter, face detection, eyes, focus priorities
OWNERS = 0x7c, 0x2f, 0x2e, 0x44, 0x88, 0x40b, 0x40e, 0xa3, 0xa4
FLASH_SWITCH = 8, 4            # GPIO port and pin; high with the flash up
SAVE_WAIT = 4_000_000_000      # lib/xpp-settings saves once REC is idle with the menu closed
Converted = namedtuple('Converted', 'calls changed kind exposure flash pattern ttl_mode slowest_shutter faces eyes '
                                    'single_af continuous_af profile')
SLOWEST_60 = 5                            # MODE_SHUTTER_SPEED_1_60
EYES_AUTO = 3
FACE_DETECTION, RIGHT_EYE_KEY = 'FACE/EYE DETECTION SETTING', 1
FACE_CHOICE, EYE_CHOICE = 0x40b, 0x40e     # in $INPUT
PROFILE_FACES, PROFILE_EYES = 0xe1, 0xc7  # the profile's face and eye detection, by stock's getters 0x01335ef4, 0x013397c8


def converted(camera):
    address = camera.inventory.symbols['FM_ExposureXp4_flashBackground']
    return Converted(*struct.unpack('<13i', camera.read(address, 52)))


def owners(camera):
    """The owner's exposure, flash, shutter limit and focus settings in the menu's settings."""
    block = bytes(camera.read(INPUT, 0x410))
    return tuple(block[at] for at in OWNERS)


def flash(camera, guide, up):
    camera.board.set_gpio_input(*FLASH_SWITCH, up)
    with guide.step('Raise the flash' if up else 'Lower the flash'):
        camera.wait_until(lambda: converted(camera).kind == (BUILT_IN if up else 0), f'the flash {"up" if up else "down"}',
                          seconds=3)


def shooting_setting(camera):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, 'SHOOTING SETTING'))


def handed_over(camera, pick):
    """A read for `nav.walk_picker`: `pick` of what stock converts after the choice just applied."""
    seen = [converted(camera).calls]

    def read():
        camera.wait_until(lambda: converted(camera).calls > seen[0], 'stock to hand the settings over', seconds=3)
        now = converted(camera)
        seen[0] = now.calls
        return pick(now)
    return read


def check(camera, guide, title, exposure, ttl_mode):
    with guide.step(title):
        now = converted(camera)
        assert (now.exposure, now.flash, now.ttl_mode) == (exposure, 0, ttl_mode), now


@walkthrough('Set how dark the sunset background is on the X-S10', role='test', feature='sunset_flash')
def background_level(camera, guide):
    camera.set_mode_dial('P')
    flash(camera, guide, True)
    before = owners(camera)
    check(camera, guide, 'SUNSET FLASH is off', 0, STANDARD)
    shooting_setting(camera)
    rows = nav.row_labels(camera)
    at = rows.index(PHOTOMETRY)
    assert rows[at:at + 3] == [PHOTOMETRY, SWITCH, LEVEL], rows
    nav.set_row(camera, SWITCH, 'ON')
    nav.goto_row(camera, LEVEL)
    assert nav.focused(camera) == (LEVEL, DEFAULT), nav.focused(camera)
    listed = nav.walk_picker(camera, guide, LEVEL, handed_over(camera, lambda now: now.exposure), LEVELS)
    assert listed == list(LEVELS), listed
    nav.close_page(camera)
    check(camera, guide, 'AUTO: the exposure compensation stays', LEVELS[DEFAULT], SLOW)
    assert owners(camera) == before, (before, owners(camera))
    flash(camera, guide, False)
    check(camera, guide, 'With the flash down nothing changes', 0, 0)
    flash(camera, guide, True)
    check(camera, guide, 'The flash up again', LEVELS[DEFAULT], SLOW)
    assert camera.focal_health().error == 0


@walkthrough('Turn SUNSET FLASH on and off on the X-S10', role='test', feature='sunset_flash')
def switch(camera, guide):
    camera.set_mode_dial('P')
    flash(camera, guide, True)
    before = owners(camera)
    shooting_setting(camera)
    listed = nav.walk_picker(camera, guide, SWITCH, handed_over(camera, lambda now: (now.exposure, now.ttl_mode)),
                             {'OFF': (0, STANDARD), 'ON': (LEVELS[DEFAULT], SLOW)})
    assert listed == ['OFF', 'ON'], listed
    nav.set_row(camera, SWITCH, 'ON')
    nav.set_row(camera, LEVEL, '-1 EV')
    nav.close_page(camera)
    assert owners(camera) == before, (before, owners(camera))
    with guide.step(f'{saved_settings.SETTINGS} holds both choices'):
        camera.wait_until(lambda: saved_settings.section(camera, 'sunset_flash', {}) ==
                          {'sunset_flash': 'on', 'background': '-1'}, 'the saved choices', instruction_limit=SAVE_WAIT)
    assert camera.focal_health().error == 0


@movie_recording_inputs
@card_files(saved({'sunset_flash': {'sunset_flash': 'on', 'background': '-2/3'}}))
@walkthrough('SUNSET FLASH in every shooting mode on the X-S10', role='test', feature='sunset_flash')
def shooting_modes(camera, guide):
    """Starts from saved choices. AUTO and movies stay stock; S and M keep the shutter speed the owner set."""
    camera.set_mode_dial('P')
    flash(camera, guide, True)
    before = owners(camera)
    for dial, exposure, ttl_mode in (('P', -2, SLOW), ('A', -2, SLOW), ('S', -2, STANDARD), ('M', -2, STANDARD),
                                     ('AUTO', 0, None), ('F', 0, None), ('P', -2, SLOW)):
        camera.set_mode_dial(dial)
        with guide.step(f'Mode dial {dial}'):
            now = converted(camera)
            assert now.exposure == exposure and ttl_mode in (None, now.ttl_mode), (dial, now)
    assert owners(camera) == before, (before, owners(camera))


def counter(camera, name):
    return struct.unpack('<i', camera.read(camera.inventory.symbols[name], 4))[0]


def report(camera):
    """The last exposure report: the 16x16 brightness grid it used and the brightness stock then exposed for."""
    grid = struct.unpack('<256h', camera.read(camera.inventory.symbols['FM_metering_xpp_report_grid'], 512))
    return grid, counter(camera, 'FM_metering_xpp_report_value')


def expected(grid):
    """The rule of lib/metering/bright-areas, in floating point."""
    cells = sorted(grid, reverse=True)[2:]
    background, harshest = sum(cells[:100]) / 100, sum(cells[:6]) / 6
    return background + min(max(harshest - 100 - background, 67), 400)


def exposed_by_the_rule(camera, guide, replaced):
    with guide.step('The exposure is worked out by the highlight rule'):
        camera.wait_until(lambda: counter(camera, 'FM_metering_xpp_report_replacements') > replaced + 2,
                          'exposure reports from the rule', seconds=5)
        grid, used = report(camera)
        assert abs(used - expected(grid)) <= 2, (used, expected(grid))


def harsh_light(camera, guide):
    """The emulator measures one brightness everywhere. Put a bright sky in the kept history instead: each report
    averages it, and a report that saw it must expose for its highlights."""
    grid, even = report(camera)
    sky = struct.pack('<256h', *(grid[0] + (300 if cell < 48 else 0) for cell in range(256)))
    rows = camera.inventory.symbols['FM_metering_xpp_rows']

    def seen():
        camera.board.write_memory(rows, sky * 64)
        return max(report(camera)[0]) - min(report(camera)[0]) > 200

    with guide.step('A sky three stops brighter darkens the picture further'):
        camera.wait_until(seen, 'a report with the bright sky', seconds=5)
        grid, used = report(camera)
        assert abs(used - expected(grid)) <= 2 and used > even + 50, (used, expected(grid), even)


@card_files(saved({'sunset_flash': {'sunset_flash': 'on', 'background': 'auto'}}))
@walkthrough('SUNSET FLASH focuses on people and exposes for the highlights on the X-S10', role='test', feature='sunset_flash')
def people_and_bright_light(camera, guide):
    """The emulator has no lens focus and no scene brightness: the guide checks what stock is told to do, and that
    each exposure report of the look comes from the highlight rule."""
    camera.set_mode_dial('P')
    stock = converted(camera)
    replaced = counter(camera, 'FM_metering_xpp_report_replacements')
    flash(camera, guide, True)
    before = owners(camera)          # stock's own flash settings changed with the flash going up
    with guide.step('Face and eye detection, focus first, 1/60 s or faster with Auto ISO'):
        now = converted(camera)
        assert (now.faces, now.eyes, now.single_af, now.continuous_af) == (1, stock.eyes or EYES_AUTO, 1, 1), now
        automatic_iso = camera.read(INPUT + 0x78, 1)[0] <= 7
        assert now.slowest_shutter == (SLOWEST_60 if automatic_iso else stock.slowest_shutter), (automatic_iso, stock, now)
        profile = now.profile
        assert (camera.read(profile + PROFILE_FACES, 1)[0], camera.read(profile + PROFILE_EYES, 1)[0]) == (1, now.eyes)
    exposed_by_the_rule(camera, guide, replaced)
    harsh_light(camera, guide)
    assert owners(camera) == before, (before, owners(camera))
    flash(camera, guide, False)
    with guide.step('With the flash down the settings are the owner\'s'):
        now = converted(camera)
        assert now[3:12] == stock[3:12], (stock, now)
    assert camera.focal_health().error == 0


@card_files(saved({'sunset_flash': {'sunset_flash': 'on', 'background': '-1'}}))
@walkthrough('SUNSET FLASH with face detection already on, on the X-S10', role='test', feature='sunset_flash')
def owners_face_detection(camera, guide):
    """Stock meters the face and takes no photometry choice then. The owner's eye stays, and the rule still applies."""
    camera.set_mode_dial('P')
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, 'AF/MF SETTING'))
    nav.goto_row(camera, FACE_DETECTION)
    camera.press('menu_ok', until=lambda: nav.state(camera).depth == 1, description='FACE DETECTION ON and OFF')
    while nav.state(camera).row != 0:
        row = nav.state(camera).row
        camera.press('up', until=lambda: nav.state(camera).row != row, description='the row above')
    camera.press('menu_ok', until=lambda: nav.state(camera).picker, description='the eye list')
    while nav.state(camera).choice_key != RIGHT_EYE_KEY:
        choice = nav.state(camera).choice
        camera.press('down', until=lambda: nav.state(camera).choice != choice, description='the next eye choice')
    nav.apply_choice(camera, nav.state(camera).choice)
    camera.wait_until(lambda: camera.read(INPUT + FACE_CHOICE, 1)[0] == 1, 'face detection on')
    nav.close_page(camera)
    flash(camera, guide, True)
    stock_eye = camera.read(INPUT + EYE_CHOICE, 1)[0]
    with guide.step('The owner\'s eye is kept'):
        now = converted(camera)
        assert stock_eye not in (0, EYES_AUTO) and (now.faces, now.eyes) == (1, stock_eye), (stock_eye, now)
    exposed_by_the_rule(camera, guide, counter(camera, 'FM_metering_xpp_report_replacements'))
    assert camera.focal_health().error == 0
