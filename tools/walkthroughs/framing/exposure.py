"""Native exposure selection for the declared walkthrough scene."""
from fujimod.walkthroughs import ref
from tools.walkthroughs.stock_settings import block_fields, record_mode, value


def _body_aperture_ring(controls):
    """Whether the body itself carries the aperture ring these helpers drive.

    An interchangeable-lens body's catalog ring belongs to its mounted lens.
    Its still guides expose the declared scene through program AE, as they did
    before the lens gain a turnable ring."""
    ring = controls.get('aperture_ring')
    return ring is not None and ring.get('location') != 'lens'


def auto_exposure(camera, guide):
    """Select automatic shutter exposure through the declared physical controls."""
    from fujimod.emulator.catalog import resolve_firmware
    from .outcomes import guide_step
    controls = resolve_firmware(camera.catalog.firmware_id)['physical_controls']['controls']
    aperture_ring = 'aperture_ring' in controls
    with guide_step(guide, 'Set shutter speed and aperture to A' if aperture_ring
                    else 'Set shutter speed to A', hold=1.5):
        camera.return_to_shooting()
        camera.set_control_position('shutter_speed_dial', 'A',
            lambda: record_mode(camera) in (0x21, 0x23))
        if aperture_ring:
            camera.set_control_position('aperture_ring', 'A',
                lambda: record_mode(camera) == 0x21)
        if settle := getattr(camera, '_settle_exposure', None):
            settle()
        else:
            # This adapter publishes no per-frame exposure to watch converge.
            from tools.walkthroughs.developed_effects import settle_exposure
            settle_exposure(camera)
        mode = record_mode(camera)
        # A lensless interchangeable-body fixture has no aperture-ring input.
        # Aperture-priority AE still meters the declared scene automatically.
        assert mode in ((0x21,) if aperture_ring else (0x21, 0x23))
    guide.report['framing_exposure'] = dict(mode='Program AE' if mode == 0x21 else 'Aperture-priority AE',
        iso_setting=value(camera, 'iso'),
        white_balance=(value(camera, 'white_balance') if block_fields(camera) is not None
                       else camera.word(camera.symbols['ui_input_settings'] + 0x34)))


def choose_iso(camera, guide, iso):
    """Select a fixed ISO through the native ISO list."""
    from tools.walkthroughs.navigation import select_value
    from tools.walkthroughs.menu_labels import new_style, open_value
    sensitivities = (200, 250, 320, 400, 500, 640, 800, 1000, 1250, 1600, 2000, 2500, 3200, 4000, 5000, 6400)
    index = sensitivities.index(iso)
    if select_stock := getattr(camera, 'change_stock_setting_by_label', None):
        from tools.walkthroughs.target import stock_setting_ids
        setting = stock_setting_ids(camera.catalog.firmware_id)['UI_SETP_ISO']
        camera.return_to_shooting()
        with guide.step(f'Choose ISO {iso}'):
            committed = select_stock(setting, str(iso), f'ISO {iso}')
            assert committed['committed_option'] == committed['preview_option'], committed
        camera.return_to_shooting()
        return
    with guide.step(f'Choose ISO {iso}'):
        if new_style(camera):
            # Focalized UI draws the shooting menu: reach its ISO row by the
            # label it shows instead of opening stock's own menu engine.
            open_value(camera, ref(menu=1, key=0))
        else:
            camera.open_menu_item(ref(menu=1, key=0))
        select_value(camera, index + 8)
    # The ISO picker belongs to stock. Confirmation returns through the native
    # shooting menu while its pixels are still being handed back to Focalized UI.
    camera.press('menu', capture=False)
    camera.return_to_shooting()
    # UI_ISO_200 starts at 8; MODE_ISO_200 starts at 10. Both lists
    # have this order (ui_names_tail.c / ui_enum_names.c).
    assert value(camera, 'iso') == index + 10


def manual_exposure(camera, guide, *, iso=3200):
    """1/250 at F8 and a fixed ISO. A lensless interchangeable-body fixture has
    no aperture-ring input; the dial alone selects manual exposure there.

    `iso=None` keeps the ISO the boot already declares, for a guide whose
    declared settings set it without the menu that would otherwise show it.
    """
    from fujimod.emulator.catalog import resolve_firmware
    from tools.walkthroughs.framing.memory import main_frame_bytes
    aperture_ring = 'aperture_ring' in resolve_firmware(camera.catalog.firmware_id)['physical_controls']['controls']
    before=main_frame_bytes(camera)
    assert before is not None,'No native main frame before exposure selection'
    with guide.step('1/250 · F8' if aperture_ring else '1/250'):
        camera.set_control_position('shutter_speed_dial','250',
            lambda: record_mode(camera) in (0x22,0x23,0x24))
        if aperture_ring:
            camera.set_control_position('aperture_ring','8',
                lambda: record_mode(camera)==0x24)
        # Without a ring the lens keeps its own aperture. The X-E2S fixture calls
        # that manual exposure; the X-T20's stays in shutter priority, whose
        # aperture has no lens to move.
        mode=record_mode(camera)
        assert mode==0x24 or not aperture_ring and mode==0x22,hex(mode)
        guide.report['fixed_exposure_mode']=mode
    camera.return_to_shooting()
    if iso is not None:
        choose_iso(camera, guide, iso)
    # Without declared sensor radiometry the live view shows the external RGB
    # scene unexposed, so no exposure setting changes its raster.
    # An X-Processor Pro graph board has no profile to declare it in.
    profile = getattr(camera.board, 'profile', None)
    if profile is not None and 'radiometry' in profile.board.get('capture_color', {}):
        camera.wait_until(lambda: (frame:=main_frame_bytes(camera)) is not None and frame!=before,
                          'new native frame after manual exposure',seconds=15)


def fixed_exposure(camera, guide, iso):
    """manual_exposure where the body itself has an aperture ring (the X70).

    An interchangeable-lens body's ring belongs to its mounted lens; its
    stills keep program AE, which holds one exposure on the walkthrough
    scenes there."""
    from fujimod.emulator.catalog import resolve_firmware
    if _body_aperture_ring(
            resolve_firmware(camera.catalog.firmware_id)['physical_controls']['controls']):
        manual_exposure(camera, guide, iso=iso)


def assert_live_scene(camera, guide, *, region=(90, 80, 345, 310)):
    """Reject stale menu pixels and clipped exposure in the illustrated REC scene."""
    import numpy as np
    from PIL import Image
    from .preview import _captured_graphics_absent, _captured_osd
    screenshot = guide.report['steps'][-1]['screenshot']
    pixels = np.asarray(Image.open(camera.output / screenshot).convert('RGB'))
    left, top, width, height = region
    sample = np.s_[top:top+height, left:left+width]
    scene = pixels[sample]
    if hasattr(camera, 'osd_plane'):
        visible = float((camera.osd_plane()[sample][:, :, 3] < 16).mean())
    elif _captured_graphics_absent(camera):
        visible = 1.0
    else:
        overlay = np.asarray(_captured_osd(camera).image())
        visible = float((overlay[sample][:, :, 3] < 16).mean())
    mean = float(scene.mean())
    clipped = float((scene.min(axis=2) >= 250).mean())
    guide.report.setdefault('live_scene_checks', []).append(dict(
        screenshot=screenshot, region=list(region),
        visible_fraction=visible, mean_channel_value=mean, clipped_fraction=clipped))
    assert visible > .95, ('REC scene is covered by stale UI', visible)
    assert 35 < mean < 220 and clipped < .1, ('REC scene exposure is clipped', mean, clipped)


def fixed_iso_exposure(camera, guide, iso):
    """fixed_exposure that also holds this ISO: manual_exposure where the body
    has its own aperture ring, program AE at this ISO otherwise."""
    from fujimod.emulator.catalog import resolve_firmware
    if _body_aperture_ring(
            resolve_firmware(camera.catalog.firmware_id)['physical_controls']['controls']):
        manual_exposure(camera, guide, iso=iso)
    else:
        choose_iso(camera, guide, iso)
