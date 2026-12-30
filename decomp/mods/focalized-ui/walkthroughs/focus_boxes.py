"""Stock's focus frames stay visible over the Focalized UI shooting display.

Stock draws the AF area corners and the face frame with the image engine's
hardware rectangles, and the MF focus frame as an outline in its OSD, which
Focal redraws. A Focal surface that covered either would hide them.
"""
from io import BytesIO

import numpy as np
from PIL import Image

from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import face_results
from tools.walkthroughs.navigation import select_value

FACE_DETECTION = ref(menu=0x31, key=6)
AF_AREA_GRAY = (195, 195, 195)


def _pixels(guide):
    return _decoded((guide.output / guide.report['steps'][-1]['screenshot']).read_bytes())


def _decoded(png):
    with Image.open(BytesIO(png)) as image:
        return np.asarray(image.convert('RGB')).astype(int)


def _center_white(pixels):
    """White pixels in the middle half, away from the white text along the edges."""
    height, width = pixels.shape[:2]
    window = (slice(height // 4, 3 * height // 4), slice(width // 4, 3 * width // 4))
    white = np.zeros(pixels.shape[:2], bool)
    white[window] = np.all(pixels[window] == 255, axis=2)
    return white


def _green(pixels):
    r, g, b = pixels[..., 0], pixels[..., 1], pixels[..., 2]
    return (g > r + 80) & (g > b + 80)


def _outline(mask, minimum):
    """The bounding box of `mask`, asserted to be a rectangle outline."""
    rows, columns = np.nonzero(mask)
    assert rows.size, 'no frame pixels'
    top, bottom, left, right = rows.min(), rows.max(), columns.min(), columns.max()
    assert right - left >= minimum and bottom - top >= minimum, (left, top, right, bottom)
    for edge in (mask[top, left:right + 1], mask[bottom, left:right + 1],
                 mask[top:bottom + 1, left], mask[top:bottom + 1, right]):
        assert edge.mean() > 0.9, (left, top, right, bottom, edge.mean())
    assert not mask[top + 6:bottom - 5, left + 6:right - 5].any(), 'filled, not an outline'
    return int(left), int(top), int(right), int(bottom)


@face_results('box172x120')
@walkthrough('Face, AF and MF frames over the shooting display', role='test')
def frames(camera, guide):
    camera.start_scene()
    camera.set_focus_mode('afs')
    with guide.step('AF-S shows the AF area'):
        pass
    pixels = _pixels(guide)
    assert np.all(pixels == AF_AREA_GRAY, axis=2).sum() >= 150, 'AF area frame is not visible'
    assert not _green(pixels).any(), 'a face frame shows before face detection'

    camera.open_menu_item(FACE_DETECTION)
    select_value(camera, 0)  # ON
    camera.press('ok', navigation=True)
    camera.return_to_shooting()
    # Stock frames the detected face in live view once its detector reports it.
    with guide.step('Face detection frames the face'):
        camera._capture(allow_selection_change=True, pixels=lambda png: _green(_decoded(png)).any())
    guide.report['face_frame'] = _outline(_green(_pixels(guide)), 40)

    camera.set_focus_mode('mf')
    # Stock repaints the shooting display on its own events after the selector
    # moves, so the step captures the first presented frame with an outline.
    with guide.step('MF shows the focus frame'):
        camera._capture(allow_selection_change=True,
                        pixels=lambda png: _center_white(_decoded(png)).any())
    guide.report['mf_frame'] = _outline(_center_white(_pixels(guide)), 40)
