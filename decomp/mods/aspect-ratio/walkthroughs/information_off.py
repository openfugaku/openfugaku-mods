"""The information-off display frames an added aspect ratio in every REC mode.

Stock draws that display from separate routines per group of REC modes, for the
LCD and for the viewfinder. On an X-E2S 1.11 camera the added ratios were masked
in P, S, A and M only."""
from importlib import import_module

from emulator.testbed.guest_calls import guest_call
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_capability, needs_stock
from tools.walkthroughs.framing.outcomes import ASPECTS, apply_menu_choice, assert_recording
from tools.walkthroughs.live_view_displays import wait_ms
from tools.walkthroughs.target import selected, stock_setting_ids
from .viewfinder import TOLERANCE, differences, viewfinder_opening

# Record modes, ui_name_mode_record.
SR_AUTO, NIGHTSCAPE_TRIPOD, FIREWORKS, MULTIPLE_EXPOSURE = 1, 12, 18, 31
# UILIB_SUB_SCR_RECMODE_*_OSDOFF: LCD, viewfinder, viewfinder held upright. BOKECONTROL's
# (0x3b..0x3d) are not run here: no X70, X-E2 or X-E2S menu offers its modes.
SCENES = {'SRAUTO': (0x32, 0x33, 0x34), 'SP': (0x41, 0x42, 0x43),
          'SPFIREWORKS': (0x47, 0x48, 0x49), 'MULTIEXP': (0x4d, 0x4e, 0x4f)}
REDRAW_MS = 900


def record_mode(camera):
    return camera.word(camera.symbols['ui_input_settings'])


def stock_page(camera):
    return camera.render_probe()['current_page']


def toggle_auto_mode(camera, guide):
    """Stock's AUTO MODE ON/OFF, on the Fn button."""
    with selected(camera.catalog.firmware_id, (), manifest=camera.inventory.manifest):
        choices = import_module('decomp.mods.lib.resources.qfn-stock-menu.walkthroughs.native.choices')
    choices.toggle_auto_mode(camera, guide)


def choose_ratio(camera, guide, label):
    index = next(i for i, aspect in enumerate(ASPECTS) if aspect.label == label)
    apply_menu_choice(camera, guide, 'shape_surround_item', 0, 'BLACK')
    apply_menu_choice(camera, guide, 'shape_aspect_item', index, label, hold=0.4)
    camera.return_to_shooting()
    return index


def information_off(camera, scene):
    """DISP/BACK until stock shows the scene; the viewfinder keeps a display level of its own."""
    for _ in range(4):
        if stock_page(camera) in SCENES[scene]:
            return
        camera.press('back', navigation=True, capture=False)
        # The page number changes before the display shows the page.
        wait_ms(camera, REDRAW_MS, 'the display level')
    raise AssertionError(f'DISP/BACK did not reach {scene} with information off: page {stock_page(camera):#x}')


def check(camera, guide, index, scene, mode, name):
    label = ASPECTS[index].label
    assert record_mode(camera) == mode, (name, record_mode(camera))
    with guide.step(f'{name}: {label} on the LCD with information off'):
        information_off(camera, scene)
        assert_recording(camera, index, surround=0)
    with guide.step(f'{name}: {label} in the viewfinder with information off'):
        seen = viewfinder_opening(camera, guide, index, name.lower().replace(' ', '-'),
                                  prepare=lambda: information_off(camera, scene))
        assert record_mode(camera) == mode, (name, record_mode(camera))
        guide.report.setdefault('information_off_masks', []).append(dict(seen, mode=mode, scene=scene))
        assert max(differences(seen['opening'], seen['photo'])) <= TOLERANCE, seen


def check_sr_auto(camera, guide, label):
    index = choose_ratio(camera, guide, label)
    toggle_auto_mode(camera, guide)
    check(camera, guide, index, 'SRAUTO', SR_AUTO, 'SR AUTO')


@needs_capability('viewfinder')
@needs_stock('usb_debug_event_name_callback')
@walkthrough('A wide aspect ratio is masked in SR AUTO with information off', role='test', feature='aspect_ratio')
def sr_auto_wide(camera, guide):
    check_sr_auto(camera, guide, '65:24')  # bars above and below


@needs_capability('viewfinder')
@needs_stock('usb_debug_event_name_callback')
@walkthrough('A narrow aspect ratio is masked in SR AUTO with information off', role='test', feature='aspect_ratio')
def sr_auto_narrow(camera, guide):
    check_sr_auto(camera, guide, '5:4')  # bars at the sides


def check_scene_position(camera, guide, key, scene, mode, name):
    index = choose_ratio(camera, guide, '65:24')
    toggle_auto_mode(camera, guide)
    with guide.fixture(f'SCENE POSITION {name}, by the stock setting its menu applies'):
        guest_call(camera.board, camera.symbols['ui_apply_setting'],
                   stock_setting_ids(camera.catalog.firmware_id)['UI_SETP_REC_MODE_SP1'], key)
        wait_ms(camera, REDRAW_MS, 'the scene')
    check(camera, guide, index, scene, mode, name)


@needs_capability('viewfinder')
@needs_stock('usb_debug_event_name_callback')
@walkthrough('Added aspect ratios are masked in a scene position with information off', role='test',
             feature='aspect_ratio')
def night_tripod(camera, guide):
    check_scene_position(camera, guide, 8, 'SP', NIGHTSCAPE_TRIPOD, 'NIGHT TRIPOD')


@needs_capability('viewfinder')
@needs_stock('usb_debug_event_name_callback')
@walkthrough('Added aspect ratios are masked in FIREWORKS with information off', role='test',
             feature='aspect_ratio')
def fireworks(camera, guide):
    check_scene_position(camera, guide, 13, 'SPFIREWORKS', FIREWORKS, 'FIREWORKS')


@needs_capability('viewfinder')
@needs_stock('usb_debug_event_name_callback')
@walkthrough('Added aspect ratios are masked in multiple exposure with information off', role='test',
             feature='aspect_ratio')
def multiple_exposure(camera, guide):
    index = choose_ratio(camera, guide, '65:24')
    import_module('decomp.mods.multiple-exposure-control.walkthroughs.blend').select_multiple_exposure(camera, guide)
    check(camera, guide, index, 'MULTIEXP', MULTIPLE_EXPOSURE, 'MULTIPLE EXPOSURE')
