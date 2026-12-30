"""Keep a centered sensor target centered in panoramic teleconverter captures."""
from hashlib import sha256
from io import BytesIO
import struct

import numpy as np
from PIL import Image
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.framing.outcomes import (
    apply_menu_choice, manual_focus, photograph, select_choice,
)
from tools.walkthroughs.framing.size import choose_size
from tools.walkthroughs.teleconverter import offered
from tools.walkthroughs.input_settings import input_setting

ZOOMS = ('OFF', '35mm', '50mm')


def _centered(payload):
    """Locate the bright cross in the decoded saved image, independently of packets."""
    with Image.open(BytesIO(payload)) as image:
        image.load()
        pixels = np.asarray(image.convert('RGB'), dtype=np.float32).mean(axis=2)
    # A luminance threshold relative to the scene survives AE and film curves.
    target = pixels > (float(np.percentile(pixels, 10)) + float(pixels.max())) / 2
    rows, columns = np.nonzero(target)
    assert len(rows) > pixels.size // 100, 'Missing center target'
    center = (float(columns.mean()), float(rows.mean()))
    expected = ((pixels.shape[1] - 1) / 2, (pixels.shape[0] - 1) / 2)
    error = tuple((a - b) / size for a, b, size in zip(center, expected, pixels.shape[::-1]))
    assert max(abs(value) for value in error) < 0.015, (center, expected, error)
    return dict(center=center, expected=expected, fractional_error=error,
                sha256=sha256(payload).hexdigest())


def target_ready(camera, guide):
    # Symmetric cross in a uniform field: its centroid is the optical center,
    # regardless of the teleconverter's magnification or the panoramic mask.
    pixels = np.full((3264, 4896, 3), 32, dtype=np.uint8)
    pixels[1592:1672, 1648:3248] = 224
    pixels[1132:2132, 2408:2488] = 224
    with guide.fixture('Centered cross RGB sensor scene'):
        rgb = pixels.tobytes()
        selection = camera.set_scene_rgb(4896, 3264, rgb)
        guide.report['center_scene'] = dict(sha256=sha256(rgb).hexdigest(), **selection)
    manual_focus(camera, guide)
    quality = ref(menu='ui_shooting_menu_node', key=0x3d)
    with guide.step(t'Choose {quality.path()}'):
        camera.select_menu_item(quality)
    camera.open_menu_item(quality)
    with guide.step('Choose FINE'):
        select_choice(camera, 0)
    camera.press('menu')
    choose_size(camera, guide, 0)
    camera.return_to_shooting()
    camera.set_display_level('standard')


def _capture(camera, guide, zoom, raw):
    quality = ref(menu='ui_shooting_menu_node', key=0x3d)
    teleconverter = ref(menu='ui_shooting_menu_node', key=0x6b)
    with guide.step(t'Choose {teleconverter.path()}'):
        camera.select_menu_item(teleconverter)
    camera.open_menu_item(teleconverter)
    with guide.step(f'Choose {ZOOMS[zoom]}'):
        select_choice(camera, zoom)
    camera.press('menu')
    if raw:
        # Exercise the native quality transition; RAW Teleconverter preserves
        # the selected zoom when that mod is part of this image.
        with guide.step(t'Choose {quality.path()}'):
            camera.select_menu_item(quality)
        camera.open_menu_item(quality)
        with guide.step('Choose FINE+RAW'):
            select_choice(camera, 2)
        camera.press('menu')
    active_zoom = 0 if raw and 'teleconverter_resolve_compatibility' not in camera.symbols else zoom
    apply_menu_choice(camera, guide, 'shape_aspect_item', 1, '65:24')
    camera.return_to_shooting()
    with guide.step(f'Frame the centered target at {ZOOMS[active_zoom]}'):
        assert camera.word(camera.symbols['ui_input_settings'] + 0x688) == active_zoom
        assert input_setting(camera, 'ccd_raw') == (2 if raw else 0)

    def verify(camera, guide):
        native = ('FM_teleconverter_upscale' in camera.symbols and
                  camera.word('FM_teleconverter_upscale') == 0)
        dimensions = ((4896, 1808), (3920, 1448), (2736, 1008))[active_zoom] if native else (4896, 1808)
        photograph(camera, guide, 1, dimensions=dimensions)
        photo = guide.report['photos'][-1]['files'][0]
        (camera.output / 'capture.jpg').write_bytes(camera.card_file(photo['path']))
        result = dict(selected_zoom=ZOOMS[zoom], capture_zoom=ZOOMS[active_zoom], raw=raw, path=photo['path'],
                      jpeg=_centered(camera.card_file(photo['path'])))
        if raw:
            path = photo['path'][:-4] + '.RAF'
            payload = camera.card_file(path)
            assert payload.startswith(b'FUJIFILMCCD-RAW ')
            preview, size, _, _, raw_offset, raw_size = struct.unpack_from('>6I', payload, 84)
            assert raw_offset + raw_size == len(payload)
            with Image.open(BytesIO(payload[preview:preview + size])) as image:
                assert image.size == (1920, 712), image.size
            (camera.output / 'raf-preview.jpg').write_bytes(payload[preview:preview + size])
            result['raf_preview'] = _centered(payload[preview:preview + size])
        guide.report.setdefault('teleconverter_centering', []).append(result)
    camera.verify_option('shape_aspect_item', 1, verify)


def _guide(zoom, raw):
    title = (f'Switch {ZOOMS[zoom]} teleconversion to a centered 65:24 FINE+RAW photo'
             if raw else f'Save a centered 65:24 FINE photo at {ZOOMS[zoom]}')
    @walkthrough(title, start_from=target_ready)
    def selected(camera, guide):
        _capture(camera, guide, zoom, raw)
    selected.walkthrough_factory = True
    return selected


if offered():
    target_ready = walkthrough('Prepare the centered teleconverter target', role='test')(target_ready)
    for _zoom, _name in enumerate(('off', '35mm', '50mm')):
        for _raw in (False, True):
            globals()[f'{"raw_jpeg" if _raw else "jpeg"}_{_name}'] = _guide(_zoom, _raw)
