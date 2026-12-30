"""The painted report in the viewfinder and on HDMI.

The viewfinder's and HDMI's frames are not the rear screen's 720 x 480. The
report occupies their top-left 720 x 480, where stock puts the screen's
images, and its QR code must decode from the frame each output scans out."""
from importlib import import_module
from io import BytesIO

import numpy as np
from PIL import Image
import zxingcpp

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_capability
from tools.walkthroughs.fixtures import hdmi_inputs
from .report import dismiss, long_press, shortcut_name, wait
from .report_pixels import panel_reference, qr_reference


def _open(camera, guide):
    with guide.step(f'Hold the {shortcut_name(camera)}'):
        with guide.action():
            long_press(camera)
            wait(camera, lambda: camera.word('report_phase') in (4, 5), 30)
            assert camera.word('report_phase') == 4, hex(camera.word('report_error'))
            wait(camera, lambda: camera.word('report_visible') == 1, 10)
    wait(camera, lambda: camera.word('report_painted_frames') > 0, 10)


def _painted(camera, guide, name):
    """The frame the painter last wrote, with nothing refused."""
    painted = camera.word('report_painted_frames')
    wait(camera, lambda: camera.word('report_painted_frames') > painted, 10)
    size = camera.word('report_paint_size')
    guide.report[name + '_frame'] = [size >> 16, size & 0xffff]
    assert camera.word('report_paint_refused') == 0, f'{name}: the report was not painted'
    assert camera.word('report_error') == 0, hex(camera.word('report_error'))
    return size >> 16, size & 0xffff


def _decoded(image, guide, name):
    code = zxingcpp.read_barcode(image)
    assert code is not None and code.text.startswith('https://'), f'{name}: the QR code does not decode'
    guide.report[name + '_qr_characters'] = len(code.text)


@needs_capability('viewfinder')
@walkthrough('Scan a bug report in the viewfinder')
def viewfinder(camera, guide):
    from tools.walkthroughs.live_view_displays import eye_sensor
    _open(camera, guide)
    with guide.step('Look through the viewfinder'):
        eye_sensor(camera, True)
        camera.advance(48_000_000)
        width, height = _painted(camera, guide, 'viewfinder')
        assert (width, height) != (720, 480), 'the viewfinder frame is the rear screen\'s'
        frame = camera.board.scanout(0, diagnostics=True)
        assert frame is not None and frame.rgb is not None, 'the viewfinder scans nothing out'
        pixels = frame.rgb
        assert pixels.shape[:2] == (height, width), pixels.shape
        Image.fromarray(pixels).save(camera.output/'viewfinder-report.png')
        expected = panel_reference(camera.board.read_memory, camera.symbols, True)
        assert np.array_equal(pixels[24:432, :240], expected), 'the viewfinder panel differs from the rear screen\'s'
        assert np.array_equal(pixels[:480, 240:720], qr_reference(camera.board.read_memory, camera.symbols)), \
            'the viewfinder QR code differs from the rear screen\'s'
        _decoded(Image.fromarray(pixels), guide, 'viewfinder')
    with guide.step('Look at the rear screen again'):
        eye_sensor(camera, False)
        camera.advance(24_000_000)
        assert _painted(camera, guide, 'rear') == (720, 480)
    with guide.step('Press DISP/BACK'):
        dismiss(camera)


@hdmi_inputs
@walkthrough('Scan a bug report on HDMI')
def hdmi(camera, guide):
    output = import_module('decomp.mods.hdmi-rec.walkthroughs.output')
    output._declare_sink(camera, guide)
    with guide.step('Connect HDMI for live shooting'):
        output._connector(camera, guide, connected=True, predicate=lambda: output._live_view_ready(camera))
    _open(camera, guide)
    with guide.step('View the report on HDMI'):
        camera.advance(48_000_000)
        _painted(camera, guide, 'hdmi')
        frame = output._hdmi_frame(camera, guide, live=False)
        (camera.output/'hdmi-report.png').write_bytes(frame.png)
        image = Image.open(BytesIO(frame.png))
        guide.report['hdmi_picture'] = list(image.size)
        _decoded(image, guide, 'hdmi')
    with guide.step('Press DISP/BACK'):
        dismiss(camera)
