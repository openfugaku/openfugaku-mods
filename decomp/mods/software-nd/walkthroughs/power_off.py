"""Software ND gives the user's own settings back, however ND ends.

Software ND shoots in CONTINUOUS LOW, ELECTRONIC SHUTTER and FINE through
stock's settings, and stock saves its settings to flash at POWER off. After a
restart that flash is the only place the user's values can come from. The
stored values are read from stock's settings bank.
"""
import json

from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.drive import CONTINUOUS, choose_focal_drive, select_burst_drive
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.framing.outcomes import apply_menu_choice, select_choice
from tools.walkthroughs.input_settings import input_setting
from tools.walkthroughs.menu_style import stock_offered
from .controls import ITEM, select_one_second, settled
from .drive import open_nd
from .preferences import PATH, loaded, saved

QUALITY = ref(menu='ui_shooting_menu_node', key=0x3d)
RESET = ref(menu='ui_setup_menu_node', key=0xa0)
SHUTTER_TYPE = ref(menu='ui_shooting_menu_node', key=0x94)
NORMAL, FINE_RAW, NORMAL_RAW = 1, 2, 3
ELECTRONIC, MECHANICAL_ELECTRONIC = 1, 2
CONTINUOUS_HIGH, CONTINUOUS_LOW = 1, 5
ADVANCED_FILTER, MOTION_PANORAMA = 13, 15 << 16
SOFTWARE_ND_FEATURE = 280
# Stock's settings bank.
BANK, BANK_BYTES = 0xc9bef0, 0x1638
STORED = dict(quality=0xd3, raw=0x33, rate=0x1ae, shutter=0x1c1, drive=0x106)
ND = dict(quality=0, raw=0, rate=7, shutter=1, drive=1)
# The image of the bank that stock saved last (profile_prepare_storage).
SAVED_IMAGE = 0x40d0bfc8 + 0x104 - 0x10


def bank(camera):
    return bytes(camera.board.read_memory(BANK, BANK_BYTES, 0))


def stored(camera):
    data = bank(camera)
    return {name: data[offset] for name, offset in STORED.items()}


def saved_image(camera):
    return {name: camera.board.read_memory(SAVED_IMAGE + offset, 1, 0)[0] for name, offset in STORED.items()}


def save_settings(camera):
    """The save stock does at POWER off, with the camera kept on."""
    from emulator.testbed.guest_calls import guest_call
    assert guest_call(camera.board, camera.symbols['profile_finalize_counters'], 0) == 0


def borrowed(camera):
    """The user's values ND keeps. After a restart they come from flash."""
    base = camera.symbols['FM_BurstSettings_loan'] + 20
    return {name: camera.word(base + 4 * index) for index, name in enumerate(STORED)}


def card(**extra):
    selection = dict(strength='nd4', **extra.pop('software_nd', {}))
    return {PATH: json.dumps({'software_nd': selection, 'controls': {'function': {'fn6': 'software_nd'}}, **extra}).encode()}


def choose(camera, guide, item, value, label):
    with guide.step(t'Choose {item.path()}'):
        camera.select_menu_item(item)
    # OK: with ND selected, RIGHT belongs to its strength picker.
    camera.press('menu', navigation=True)
    with guide.step('Choose ' + label):
        select_choice(camera, value)
    camera.press('menu')
    camera.return_to_shooting()


def start(camera, guide):
    """FINE+RAW, with the shutter mechanical and DRIVE at STILL IMAGE."""
    loaded(camera)
    camera.prepare_still_capture()
    choose(camera, guide, QUALITY, FINE_RAW, 'FINE+RAW')
    return stored(camera)


def nd_on(camera, guide):
    with guide.step('Tap Fn to select ND4'):
        camera.press('fn')
        settled(camera)
        assert camera.word('software_nd_user_selected') == 1
        assert stored(camera) == ND, stored(camera)


def nd_off(camera, guide):
    with guide.step('Tap Fn to leave ND4'):
        camera.press('fn')
        settled(camera)
        assert camera.word('software_nd_user_selected') == 0


def ended(camera):
    camera.wait_until(lambda: camera.word('software_nd_control') == camera.word('software_nd_user_selected') == 0
                      and camera.word('software_nd_context') == 0, 'ND ended', seconds=30, track_frames=False)
    settled(camera)


def restart(camera, guide):
    with guide.fixture('Turn POWER off and on'):
        camera.power_cycle()
    loaded(camera)


def nd_guide(title, **extra):
    def decorate(function):
        return needs_linked('FM_DriveOffer_mode')(still_capture_inputs(card_files(card(**extra))(
            walkthrough(title, role='test')(function))))
    return decorate


@nd_guide('Leaving ND4 after POWER off and on restores the settings')
def leave_after_restart(camera, guide):
    start(camera, guide)
    choose(camera, guide, SHUTTER_TYPE, MECHANICAL_ELECTRONIC, 'MECHANICAL + ELECTRONIC')
    select_burst_drive(camera, guide, rate=CONTINUOUS_HIGH)
    user = stored(camera)
    assert user == dict(quality=FINE_RAW, raw=2, rate=2, shutter=MECHANICAL_ELECTRONIC, drive=CONTINUOUS), user
    nd_on(camera, guide)
    saved(camera, True)
    restart(camera, guide)
    with guide.step('ND4 is selected again'):
        assert camera.word('software_nd_user_selected') == 1
        assert stored(camera) == ND, stored(camera)
    nd_off(camera, guide)
    with guide.step('The settings are as before ND4'):
        assert stored(camera) == user, stored(camera)
        assert input_setting(camera, 'ccd_raw') == 2
        assert input_setting(camera, 'cont_mode') == CONTINUOUS


@nd_guide('Two POWER cycles with ND4 selected keep the settings in flash')
def restart_twice(camera, guide):
    user = start(camera, guide)
    nd_on(camera, guide)
    saved(camera, True)
    for _ in range(2):
        restart(camera, guide)
        with guide.step('ND4 is selected; flash has the settings from before it'):
            assert camera.word('software_nd_user_selected') == 1
            assert stored(camera) == ND, stored(camera)
            assert borrowed(camera) == user, borrowed(camera)
    nd_off(camera, guide)
    with guide.step('The settings are as before ND4'):
        assert stored(camera) == user, stored(camera)


def _damaged(camera, guide, keep):
    """Flash can hold ND's values as the user's own: chosen in the menus, or
    left there by a FujiMod version that did not restore them. Then FINE+RAW
    and ND4 are chosen; returns the values expected after ND."""
    choose(camera, guide, SHUTTER_TYPE, ELECTRONIC, 'ELECTRONIC')
    select_burst_drive(camera, guide, rate=CONTINUOUS_LOW)
    keep()
    assert stored(camera) == saved_image(camera) == ND, (stored(camera), saved_image(camera))
    choose(camera, guide, QUALITY, FINE_RAW, 'FINE+RAW')
    user = dict(ND, quality=FINE_RAW, raw=2)
    assert stored(camera) == user, stored(camera)
    nd_on(camera, guide)
    return user


@nd_guide("FINE+RAW returns when flash held ND's own values")
def saved_nd_values(camera, guide):
    loaded(camera)
    camera.prepare_still_capture()
    user = _damaged(camera, guide, lambda: restart(camera, guide))
    saved(camera, True)
    restart(camera, guide)
    assert borrowed(camera) == user, borrowed(camera)
    nd_off(camera, guide)
    with guide.step('FINE+RAW is back'):
        assert stored(camera) == user, stored(camera)
        assert input_setting(camera, 'ccd_raw') == 2


@nd_guide("FINE+RAW is saved after an ND4 photo when flash held ND's own values")
def saved_nd_values_photo(camera, guide):
    """With stock's own save instead of POWER: a photo and two restarts exceed
    a guide's time."""
    loaded(camera)
    camera.prepare_still_capture()
    select_one_second(camera)
    camera.set_focus_mode('mf')
    user = _damaged(camera, guide, lambda: save_settings(camera))
    with guide.step('Take a photo with ND4'):
        camera.take_photo()
        settled(camera)
    with guide.step('Stock saves FINE+RAW'):
        save_settings(camera)
        assert saved_image(camera) == user, saved_image(camera)
    nd_off(camera, guide)
    with guide.step('FINE+RAW is back'):
        assert stored(camera) == user, stored(camera)


def change_quality(camera, guide):
    """NORMAL+RAW chosen while ND4 is on; the values expected after ND."""
    user = start(camera, guide)
    nd_on(camera, guide)
    choose(camera, guide, QUALITY, NORMAL_RAW, 'NORMAL+RAW')
    return dict(user, quality=NORMAL_RAW)


@nd_guide('IMAGE QUALITY chosen during ND4 stays after leaving it')
def change_during_nd(camera, guide):
    user = change_quality(camera, guide)
    with guide.step('A settings save that keeps the camera on leaves ND4 as it is'):
        before = bank(camera)
        save_settings(camera)
        assert saved_image(camera) == user, saved_image(camera)
        assert bank(camera) == before
        flash = camera.board.nand.medium().to_bytes()
        save_settings(camera)
        assert camera.board.nand.medium().to_bytes() == flash, 'An unchanged save wrote to flash'
        assert camera.word('software_nd_user_selected') == 1
        assert input_setting(camera, 'cont_mode') == CONTINUOUS
    nd_off(camera, guide)
    with guide.step('NORMAL+RAW is kept; the other settings are as before ND4'):
        assert stored(camera) == user, stored(camera)


@nd_guide('IMAGE QUALITY chosen during ND4 stays after POWER off and on')
def change_then_restart(camera, guide):
    user = change_quality(camera, guide)
    saved(camera, True)
    restart(camera, guide)
    nd_off(camera, guide)
    with guide.step('NORMAL+RAW is kept; the other settings are as before ND4'):
        assert stored(camera) == user, stored(camera)


@nd_guide('NORMAL without RAW chosen during ND4 stays after leaving it')
def change_to_normal(camera, guide):
    user = start(camera, guide)
    nd_on(camera, guide)
    choose(camera, guide, QUALITY, NORMAL, 'NORMAL')
    nd_off(camera, guide)
    with guide.step('NORMAL is kept without RAW'):
        assert stored(camera) == dict(user, quality=NORMAL, raw=0), stored(camera)
        assert input_setting(camera, 'ccd_raw') == 0


@nd_guide('Changing ND4 to ND8 keeps the settings from before ND4')
def change_strength(camera, guide):
    user = start(camera, guide)
    nd_on(camera, guide)
    apply_menu_choice(camera, guide, ITEM, 4, 'ND8')
    camera.return_to_shooting()
    settled(camera)
    with guide.step('ND8 is selected'):
        assert camera.word('software_nd_user_selected') == 1
        assert camera.word(camera.symbols['software_nd_control'] + 4) == 3
        assert stored(camera) == ND, stored(camera)
        assert borrowed(camera) == user, borrowed(camera)
    nd_off(camera, guide)
    with guide.step('The settings are as before ND4'):
        assert stored(camera) == user, stored(camera)


def _drive_guide(key, label):
    @nd_guide(f'Leaving ND4 returns to {label} and keeps RAW')
    def restored(camera, guide):
        start(camera, guide)
        with guide.step(f'Choose {label} in DRIVE'):
            choose_focal_drive(camera, key, lambda: stored(camera)['drive'] in (13, 15), label)
            settled(camera)
        user = bank(camera)
        mode = camera.word('ui_input_settings')
        assert stored(camera)['quality'] == FINE_RAW and stored(camera)['raw'] == 2, stored(camera)
        with guide.step('Tap Fn to select ND4'):
            camera.press('fn')
            settled(camera)
            assert camera.word('software_nd_user_selected') == 1
        nd_off(camera, guide)
        with guide.step(f'{label} is back and every stored setting is as before ND4'):
            assert bank(camera) == user, stored(camera)
            assert camera.word('ui_input_settings') == mode
    restored.walkthrough_factory = True
    return restored


advanced_filter = _drive_guide(ADVANCED_FILTER, 'ADVANCED FILTER')
motion_panorama = _drive_guide(MOTION_PANORAMA, 'MOTION PANORAMA')


@nd_guide('Playback and the AUTO lever end ND4 and restore the settings')
def playback_auto_lever(camera, guide):
    user = start(camera, guide)
    lever, moved = 'auto_mode_selector_lever', camera.symbols['ui_input_settings'] + 8
    nd_on(camera, guide)
    with guide.step('Open playback and move the AUTO lever to AUTO'):
        camera.press('play')
        camera.wait_until(lambda: camera.word('software_nd_user_selected') == 0, 'ND4 drained', seconds=15)
        camera.set_control_position(lever, 'AUTO', lambda: True)
    with guide.step('Half-press the shutter to return to shooting'):
        camera.half_press_shutter()
        camera.wait_until(lambda: camera.word(moved) == 1, 'AUTO', seconds=15)
        ended(camera)
        assert stored(camera) == user, stored(camera)
    with guide.step('Move the lever back'):
        camera.set_control_position(lever, 'manual', lambda: camera.word(moved) == 0)
        assert stored(camera) == user, stored(camera)
        assert input_setting(camera, 'ccd_raw') == 2
        assert input_setting(camera, 'cont_mode') == 0


def _stock_drive_guide(label, key, setting, drive):
    @stock_offered
    @nd_guide(f"{label} in stock's DRIVE menu ends ND4 and restores the other settings")
    def chosen(camera, guide):
        user = start(camera, guide)
        nd_on(camera, guide)
        with guide.step(f'Choose {label} in DRIVE'):
            open_nd(camera)
            camera.press(key)
            assert camera.menu()['setting_id'] == setting
            camera.press('menu')
        with guide.step(f'{label} is selected; the other settings are as before ND4'):
            ended(camera)
            assert stored(camera) == dict(user, drive=drive), stored(camera)
            assert input_setting(camera, 'ccd_raw') == 2
            assert input_setting(camera, 'cont_mode') == drive
    chosen.walkthrough_factory = True
    return chosen


stock_drive_menu = _stock_drive_guide('STILL IMAGE', 'up', 0x26a, 0)
stock_drive_continuous = _stock_drive_guide('CONTINUOUS', 'down', 0x2f8, CONTINUOUS)


@nd_guide('Hiding SOFTWARE ND with ND4 selected ends it and restores the settings')
def hide(camera, guide):
    user = start(camera, guide)
    nd_on(camera, guide)
    apply_menu_choice(camera, guide, f'fm_feature_row_{SOFTWARE_ND_FEATURE}', 1, 'HIDE')
    camera.return_to_shooting()
    with guide.step('ND4 is off and the settings are as before'):
        ended(camera)
        assert stored(camera) == user, stored(camera)
        assert input_setting(camera, 'ccd_raw') == 2
        saved(camera, False)


@nd_guide('ND4 saved on the SD card stays off while SOFTWARE ND is hidden',
          software_nd=dict(selected=True), mods=dict(hidden=[SOFTWARE_ND_FEATURE]))
def hidden_selected(camera, guide):
    loaded(camera)
    camera.prepare_still_capture()
    with guide.step('ND4 is off and DRIVE is at STILL IMAGE'):
        ended(camera)
        assert stored(camera)['drive'] == 0, stored(camera)


@stock_offered
@nd_guide('SHOOTING MENU RESET with ND4 selected ends it and leaves the defaults')
def reset(camera, guide):
    start(camera, guide)
    nd_on(camera, guide)
    camera.open_menu_item(RESET)
    with guide.step('Choose SHOOTING MENU RESET'):
        assert camera.menu()['cursor'] == 0
    for key in ('ok', 'up', 'ok'):
        camera.press(key, navigation=True, capture=False)
    camera.wait_until(lambda: not camera.menu_is_open(), 'SHOOTING MENU RESET', seconds=15, track_frames=False)
    with guide.step('ND4 is off and the settings are the defaults'):
        ended(camera)
        assert stored(camera) == dict(quality=0, raw=0, rate=7, shutter=0, drive=0), stored(camera)
        assert input_setting(camera, 'ccd_raw') == input_setting(camera, 'cont_mode') == 0


@nd_guide('POWER off and on without ND leaves the stock settings as they were')
def never_selected(camera, guide):
    start(camera, guide)
    before = bank(camera)
    restart(camera, guide)
    with guide.step('Every stored setting is as before'):
        assert bank(camera) == before
