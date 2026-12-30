from .outcomes import ASPECTS,LINE_WEIGHT,SURROUNDS,body_firmware,expected_frame,stock_window
from ..stock_settings import block_fields, value


def _captured_graphics_absent(camera):
    """Whether the recorded composition contains only the native image."""
    capture = camera.guide.report['captures'][-1]
    scanout = capture.get('output_metadata', {}).get('scanout')
    return scanout is not None and not any(plane.get('visible', True)
                                          for plane in scanout.get('graphics', []))


def _captured_osd(camera):
    """Read the exact overlay qualified for the illustrated LCD composite."""
    capture = camera.guide.report['captures'][-1]
    qualified = capture['frame_memory']
    # A settled scanout record names frames, not an OSD buffer.
    if qualified is None or qualified.get('source_kind') == 'settled display scanout':
        return _scanout_osd(camera, capture, capture['output_metadata']['scanout']['instance'])
    if qualified.get('source_kind') == 'native display composition':
        return _scanout_osd(camera, capture, qualified['instance'])
    buffer = camera.osd_memory.read_buffer(qualified['instance'])
    assert buffer is not None and buffer.selected, 'No selected stock OSD memory buffer'
    assert (hex(buffer.source) == qualified['source']
            and any(plane['source'] == qualified['source'] and pixels == buffer.pixels[:len(pixels)]
                    for plane, pixels in camera._illustrated_graphics)), (
                'OSD memory changed after the illustrated capture', qualified)
    return buffer


def _scanout_osd(camera, capture, instance):
    """Read the stock OSD plane a composition capture recorded in scanout.

    The LCD can show a newly rendered stock surface before the display
    shadows name it, so the plane's own RAM bytes, not the shadow
    selection, are the overlay the screenshot shows."""
    from emulator.viewer.frame_memory import OsdBuffer
    planes = [plane for plane in capture['output_metadata']['scanout'].get('graphics', [])
              if plane['layer'] == 1 and plane['enabled']]
    assert len(planes) == 1, ('Composition has no single stock OSD plane', planes)
    plane = planes[0]
    source, stride = int(plane['source'], 0), plane['stride_bytes'] // 4
    memory = camera.osd_memory
    pixels = memory.raw(memory.physical(source), plane['stride_bytes'] * plane['height'], memory.inspect)
    published = (plane['height'] - 1) * plane['stride_bytes'] + plane['width'] * 4
    assert any(saved == plane and raw == pixels[:published]
               for saved, raw in camera._illustrated_graphics), (
        'OSD memory changed after the illustrated capture', plane)
    return OsdBuffer(instance, source, source, plane['width'], plane['height'], stride, pixels, plane['channel'])


def _captured_live_view(camera, osd):
    """Compose the video plane selected at the illustrated frame boundary."""
    from types import SimpleNamespace
    from PIL import Image
    from emulator.scanout import main_plane_state, observe
    from .memory import compose_live_view

    capture = camera.guide.report['captures'][-1]
    scanout = capture.get('output_metadata', {}).get('scanout')
    if scanout is None:
        return compose_live_view(camera, osd)
    selected = main_plane_state(scanout)
    assert selected is not None, 'No native image plane in the illustrated capture'
    current = observe(camera.board.native, selected['instance'], main_video=True)
    assert current is not None and current.rgb is not None, 'No native live-view scanout'
    fields = ('source', 'width', 'height', 'stride', 'clip_rectangle',
              'canvas', 'window_origin', 'window_size')
    assert all(current.state.get(field) == selected.get(field) for field in fields), (
        'Native image plane changed after the illustrated capture', selected, current.state)
    main = Image.fromarray(current.rgb)
    assert osd.size == main.size, (osd.size, main.size)
    composed = main.convert('RGBA')
    composed.alpha_composite(osd)
    return SimpleNamespace(image=composed.convert('RGB'), main=main, state=selected)


def _display_planes(camera):
    """The OSD, its first shown window's source and the video plane an X-Processor Pro LCD shows."""
    from types import SimpleNamespace
    from PIL import Image
    from .memory import main_canvas, main_image
    osd = Image.fromarray(camera.osd_plane())
    scene = main_image(camera)
    assert scene is not None and scene.rgb is not None, 'No native live-view image'
    main = main_canvas(scene)
    composed = main.convert('RGBA')
    composed.alpha_composite(osd)
    return osd, SimpleNamespace(image=composed.convert('RGB'), main=main, state=scene.state)


def return_to_information_off(camera):
    """Return to shooting with the shooting information off, as it was before the menu opened.

    An X-Processor Pro body draws its information over the frame for a while after a menu closes."""
    camera.return_to_shooting()
    if not hasattr(camera, 'osd_plane'):
        return
    try:
        camera.wait_until(lambda: camera.display_level() == 'info_off', 'the shooting information to go', seconds=6)
    except TimeoutError:
        camera.set_display_level('info_off')


def assert_preview(camera, aspect, surround=0, *, shooting=False):
    """Check crop boundaries in LCD pixels away from the native Fn strip."""
    import numpy as np
    from PIL import Image
    screenshot = camera.guide.report['steps'][-1]['screenshot']
    image = Image.open(camera.output / screenshot).convert('RGB')
    pixels = np.asarray(image)
    overlay_screenshot = osd_source = view = None
    if hasattr(camera, 'osd_plane'):
        osd, view = _display_planes(camera)
    elif _captured_graphics_absent(camera):
        osd = Image.new('RGBA', image.size)
    else:
        buffer = _captured_osd(camera)
        osd = buffer.image()
        osd_source = hex(buffer.source)
        overlay_screenshot = 'osd/' + screenshot
        destination = camera.output / overlay_screenshot
        destination.parent.mkdir(parents=True, exist_ok=True)
        osd.save(destination)
    if view is None:
        view = _captured_live_view(camera, osd)
    assert pixels.shape == (480, 720, 3), pixels.shape
    left, top, width, height = expected_frame(aspect, 100, 720, body_firmware(camera))
    yy, xx = np.mgrid[:480, :720]
    # The title, selected caption, strip and footer remain native UI. The
    # left side samples both boundaries of every landscape/portrait crop.
    sample = (xx >= 8) & (xx < 190) & (yy >= 8) & (yy < 430) & ((yy >= 60) | (xx < 90))
    if shooting:
        mode=value(camera, 'disp_mode')
        assert mode in (0,2,8),('Unsupported native shooting display level',mode)
        # Native OSD_OFF retains SHOT on the far right and the build footer.
        if mode==2:
            sample = (xx >= 8) & (xx < 640) & (yy >= 8) & (yy < 432)
            # The authored live-view wordmark occupies (5,14)..(115,36).
            # Its white glyphs are independent of the photographic crop.
            sample &= ~((xx < 120) & (yy < 40))
    outside = (xx < left-2) | (xx >= left+width+2) | (yy < top-2) | (yy >= top+height+2)
    inside = (xx >= left+3) & (xx < left+width-3) & (yy >= top+3) & (yy < top+height-3)
    # Dark scene pixels are not crop masks. Require the opaque black mask
    # itself in OSD RAM, independently of the native photo behind it.
    overlay=np.asarray(osd)
    black = (overlay[:,:,:3].max(axis=2)<8)&(overlay[:,:,3]>=240)
    # Stock HUD glyphs draw over the mask: opaque ink that is not mask black.
    # They neither prove nor disprove the mask, so the mask checks skip them.
    hud = (overlay[:,:,:3].max(axis=2)>=8)&(overlay[:,:,3]>=240)
    # The antialiased edge of stock ink (the X-E2's live view draws its date and
    # movie time over the surround band): partly transparent pixels within two
    # pixels of opaque ink are glyph edges, neither the mask nor the scene.
    opaque = overlay[:,:,3]>=240
    near = np.zeros_like(opaque)
    for dy in range(-2,3):
        for dx in range(-2,3):
            near |= np.roll(np.roll(opaque,dy,axis=0),dx,axis=1)
    fringe = near & ~opaque
    if stock_window(camera, aspect):
        # Stock's picture window frames the scene; the mod adds nothing to it.
        assert (overlay[:,:,3]>=120)[sample & ~hud & ~fringe].mean() < .02, ('The mod masks stock\'s frame', ASPECTS[aspect].label)
    elif surround == 0:
        if (sample & outside & ~hud).any():
            assert black[sample & outside & ~hud].mean() > .98, ('Missing crop bars', ASPECTS[aspect].label)
        assert black[sample & inside].mean() < .02, ('Crop covers retained scene', ASPECTS[aspect].label)
    elif surround == 1:
        translucent = (overlay[:,:,:3].max(axis=2)<8)&(overlay[:,:,3]>=120)&(overlay[:,:,3]<=135)
        # Glyph outlines are opaque black over the translucent band.
        mask_sample = sample & outside & ~hud & ~black & ~fringe
        if mask_sample.any():
            assert translucent[mask_sample].mean() > .98, ('Missing translucent surround mask', surround)
        # Compare the actual scanout's scene, rather than a simulated UI.
        # HUD ink (e.g. the live-view film icon at top left) is not scene.
        region = sample & outside & ~hud & ~fringe
        expected = np.asarray(view.main).astype(int) * .5
        difference = np.abs(pixels.astype(int)-expected).max(axis=2)
        if region.any():
            assert (difference[region] <= 4).mean() > .95, ('Incorrect surround opacity', surround)
    else:
        assert surround == 2
        # LINE's white stroke covers the retained image's own edge pixels.
        within = (xx >= left) & (xx < left+width) & (yy >= top) & (yy < top+height)
        edges = within & ((xx < left+LINE_WEIGHT) | (xx >= left+width-LINE_WEIGHT)
                          | (yy < top+LINE_WEIGHT) | (yy >= top+height-LINE_WEIGHT))
        assert (pixels.min(axis=2)[sample & edges] > 245).mean() > .9, 'Missing white LINE'
        assert black[sample & outside].mean() < .02, 'LINE also masks the scene'
    # Shooting view includes stock HUD icons inside the retained scene. Compare
    # against the qualified OSD over main-image RAM, including those icons.
    retained_difference = np.abs(pixels.astype(int)-np.asarray(view.image).astype(int)).max(axis=2)
    assert (retained_difference[sample & inside] <= 4).mean() > .98, (
        'Native LCD covers or changes the retained scene', ASPECTS[aspect].label, SURROUNDS[surround])
    camera.guide.report.setdefault('framing_preview_checks', []).append(dict(
        aspect=ASPECTS[aspect].label, surround=SURROUNDS[surround],
        frame=[left, top, width, height], screenshot=screenshot,
        osd_screenshot=overlay_screenshot, osd_source=osd_source,
        main=view.state))


def assert_stable_color(camera, guide, *, screenshots=None):
    # Every ratio retains this central scene patch. Compare published shooting
    # captures, away from native captions, crop bars and grid lines.
    import numpy as np
    from PIL import Image
    steps = [step['screenshot'] for step in guide.report['steps']]
    observed = {row['screenshot'] for row in guide.report['framing_preview_checks']}
    screenshots = steps if screenshots is None else list(screenshots)
    assert screenshots and len(set(screenshots)) == len(screenshots)
    assert set(screenshots) <= set(steps), ('Unknown color-stability screenshot', screenshots)
    assert observed==set(screenshots),'Every selected shooting screenshot requires its own native main-image observation'
    patches = [np.asarray(Image.open(camera.output / name).convert('RGB'))[120:150, 344:376].astype(int)
               for name in screenshots]
    differences = [int(np.abs(patch - patches[0]).max()) for patch in patches]
    ratios = [float(patch[:, :, 0].mean() / patch[:, :, 2].mean()) for patch in patches]
    # Fixed presets must be pixel-stable. AUTO may finish adapting during a
    # clip; bound that change while rejecting the former ~40% R/B drift.
    auto = (value(camera, 'white_balance') if block_fields(camera) is not None
            else camera.word(camera.symbols['ui_input_settings'] + 0x34)) == 0
    tolerance = 10 if auto else 2
    ratio_tolerance = .06 if auto else .02
    assert max(differences) <= tolerance, ('Live-view color drift', differences)
    assert max(abs(ratio/ratios[0]-1) for ratio in ratios) <= ratio_tolerance, ratios
    guide.report['color_stability'] = dict(
        screenshots=screenshots, region=[344, 120, 32, 30], red_blue_ratios=ratios,
        max_channel_differences=differences, tolerance=tolerance,
        relative_ratio_tolerance=ratio_tolerance)
