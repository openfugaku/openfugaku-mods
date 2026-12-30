"""Select each animation option using the native camera controls."""

from tools.walkthroughs.fixtures import settings_loaded
from fujimod.walkthroughs import option, ref, walkthrough
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.framing.exposure import manual_exposure
from tools.walkthroughs.menu_style import assert_owner, choose as choose_style, reopen
from tools.walkthroughs.settings_save import wait_saved
from tools.walkthroughs import saved_settings

ISO = ref(menu=1, key=0)
# Quick runs otherwise start with animations off, and choosing OFF would then save nothing.
CARD = {'FUJIMOD/SETTINGS.JSN': b'{"animations":{"enabled":true}}'}


def _wait_saved(camera, enabled):
    def persisted():
        document = saved_settings.saved(camera)
        if not isinstance(document, dict):
            return False
        # The native settings writer omits ON because it is the default.
        return document.get('animations', {}).get('enabled', True) is bool(enabled)

    wait_saved(camera, 'animation_settings', persisted, 'Animation preference saved', seconds=15)


def _open_focal_iso(camera, enabled):
    """Observe the motion policy the runtime actually gives the toolkit."""
    from fujimod.emulator import registers
    from tools.walkthroughs.call_trace import CallTrace

    reduced = set()

    class MotionPolicy(CallTrace):
        def _hit(self, cpu, routine):
            # Focal_setReducedMotion(ui, reduced) on the EXR II UI task.
            reduced.add(cpu.reg_read(registers.R1))

    with MotionPolicy(camera, {'motion': camera.symbols['Focal_setReducedMotion']}):
        camera.open_menu_item(ISO)
    assert reduced == {int(not enabled)}, reduced


def _check_xpp_motion(camera, guide, enabled):
    """The menu gets the saved motion policy, and DISP/BACK leaves ISO as it was."""
    item = camera.stock_setting_reference('UI_SETP_ISO')
    # Focal_setReducedMotion(ui, reduced)
    with camera.record_argument('Focal_setReducedMotion', 'r1') as reduced:
        with guide.step('Open the ISO value list'):
            camera.open_menu_item(item)
    assert set(reduced) == {int(not enabled)}, reduced
    original = camera.menu()['selected_item']['value']
    camera.until('down', lambda menu: menu['selected_item']['value'] != original, 1)
    with guide.step('Cancel the ISO choice'):
        camera.press('back', navigation=True)
    camera.open_menu_item(item)
    assert camera.menu()['selected_item']['value'] == original
    camera.return_to_shooting()


def _guide(enabled):
    item = ref(menu='menu_animations_item')
    targets = (item, option(item, 'ON')) if enabled else (option(item, 'OFF'),)
    @card_files(CARD)
    @walkthrough('Turn menu animations ' + ('on' if enabled else 'off'),
                 role='hero', feature='menu_animations', hero=targets)
    def animations(camera, guide):
        item = ref(menu='menu_animations_item')
        if not enabled and camera.catalog.firmware_id == 'xe2s-111':
            manual_exposure(camera, guide, iso=400)
        # SETTINGS.JSN can apply after REC: change nothing before it has.
        settings_loaded(camera, 'animation_settings')
        # Quick runs start with animations OFF (fixtures.py); a recording
        # starts from the default ON. Choosing the value already set commits
        # nothing, so first set the other one when the camera holds the target.
        if camera.word('menu_animations_enabled') == enabled:
            camera.open_menu_item(item)
            camera.until('down' if not enabled else 'up',
                         lambda menu: menu['selected_item']['value'] == int(not enabled), 4)
            camera.press('menu', navigation=True)
            camera.return_to_shooting()
            assert camera.word('menu_animations_enabled') == int(not enabled)
            _wait_saved(camera, int(not enabled))
        with guide.step('Choose MENU ANIMATIONS'):
            camera.select_menu_item(item)
        camera.open_menu_item(item)
        with guide.step('Choose ' + ('ON' if enabled else 'OFF')):
            camera.until('down' if enabled else 'up',
                         lambda menu: menu['selected_item']['value'] == enabled, 4)
        camera.press('menu', navigation=True)

        def verify(camera, guide):
            with guide.step('Return to the shooting screen', hold=.6):
                assert camera.word(camera.symbols['menu_animations_enabled']) == enabled
                camera.return_to_shooting()

            _wait_saved(camera, enabled)
            if 'FM_XppFocal_root' in camera.symbols:
                _check_xpp_motion(camera, guide, enabled)
                return
            focal_only = 'x70_menu_style_focalized_only' in camera.symbols
            if (not focal_only and 'Focalized_sessionPhase' in camera.symbols
                    and camera.word('x70_menu_style_selected') == 5):
                choose_style(camera, guide, 0, hold=.4)
                reopen(camera, guide, 0, hold=.4)
            # Focal owns the ISO picker on single-style builds. Its open and
            # cancel must leave the stock animation hooks untouched.
            instant = int(not focal_only and not enabled)
            before = camera.word(camera.symbols['instant_iso_direct_starts'])
            if focal_only:
                _open_focal_iso(camera, enabled)
            else:
                camera.open_menu_item(ISO)
            with guide.step('Open the ISO value list'):
                if focal_only:
                    assert_owner(camera, 5)
                    assert camera.focalized_ui_menu.popup_state(camera.board) == 'open'
                assert camera.word(camera.symbols['instant_iso_direct_starts']) == before + instant
                original = camera.menu()['selected_item']['value']
                camera.press('down', navigation=True)
                assert camera.menu()['selected_item']['value'] != original
            before = camera.word(camera.symbols['instant_value_list_exits'])
            camera.press('back', navigation=True)
            with guide.step('Cancel the ISO choice'):
                if focal_only:
                    camera.wait_until(
                        lambda: camera.focalized_ui_menu.popup_state(camera.board) == 'closed',
                        'the Focalized UI ISO list closes', seconds=5, track_frames=False)
                assert camera.word(camera.symbols['instant_value_list_exits']) == before + instant
                camera.open_menu_item(ISO)
                assert camera.menu()['selected_item']['value'] == original
            camera.return_to_shooting()
        camera.verify_option('menu_animations_item', enabled, verify)
    animations.walkthrough_factory = True
    return animations


on = _guide(1)
off = _guide(0)
