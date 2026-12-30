"""Wait for the extended photometry glyph, not only its native Q value."""
from hashlib import sha256
from io import BytesIO
from pathlib import Path

import numpy as np
from PIL import Image

from fujimod.walkthroughs import walkthrough
from tools.gvff import render
from tools.walkthroughs.per_theme import for_stock_style

from . import photometry


def _silhouette(image, center, *, light=False):
    """Normalize the connected center ink; the stock brackets stay separate."""
    image = image.convert('RGB')
    width, height = image.size
    x, y = center
    if not 0 <= x < width or not 0 <= y < height:
        raise ValueError('Glyph center lies outside the image')
    pixels = np.asarray(image)
    ink = pixels.min(axis=2) > 155 if light else pixels.max(axis=2) < 100
    pending, seen = [(x, y)], set()
    while pending:
        x, y = pending.pop()
        if not (0 <= x < width and 0 <= y < height) or (x, y) in seen or not ink[y, x]:
            continue
        seen.add((x, y))
        pending.extend(((x-1, y), (x+1, y), (x, y-1), (x, y+1)))
    if not seen:
        return None
    xs, ys = zip(*seen)
    box = min(xs), min(ys), max(xs)+1, max(ys)+1
    mask = Image.new('1', image.size)
    for point in seen:
        mask.putpixel(point, 1)
    return np.asarray(mask.crop(box).resize((64, 64), Image.Resampling.NEAREST)), box, len(seen)


def _templates(camera):
    """Independent host GVFF raster of the artwork actually linked in this image."""
    from decomp.tools import mod
    elf = mod.read_elf((Path(camera.inventory.build)/'mods.elf').read_bytes())
    names = {3: 'highlight_icon_q'}
    if photometry.choice_count(camera) == 5:
        names[4] = 'highlight_icon_raw_highlight_q'
    result = {}
    for value, name in names.items():
        symbol = elf['symbols'][name]
        section, = [section for section in elf['sections'].values()
                    if not section['nobits'] and 0 <= symbol['value']-section['address']
                    <= len(section['data'])-symbol['size']]
        offset = symbol['value']-section['address']
        blob = section['data'][offset:offset+symbol['size']]
        # x70_vectors_measure stretches the 80x48 artwork from 640 to 720 LCD units.
        template = render(blob, size=(90, 48), background=(1, 1, 1, 1))
        silhouette = _silhouette(template, (45, 24))
        assert silhouette is not None
        result[value] = dict(mask=silhouette[0], asset_sha256=sha256(blob).hexdigest())
    return result


def _measure(png, templates, expected, *, light):
    image = Image.open(BytesIO(png)).convert('RGB')
    if image.size != (720, 480):
        raise ValueError('Photometry Q exceeds the checked native LCD geometry')
    # Native 4x4 Q, row 2/column 4: center (90+3*180, 96+96).
    # Crop to its glyph area so another tile/background cannot qualify it.
    observed = _silhouette(image.crop((590, 168, 670, 216)), (40, 24), light=light)
    if observed is None:
        return dict(passed=False, error='No connected Q glyph center')
    mask, box, count = observed
    distances = {value:float(np.count_nonzero(mask != row['mask'])/mask.size)
                 for value, row in templates.items()}
    # Native and Cairo antialiasing differ. Center silhouette must agree
    # within 12%, and every other linked extended glyph must differ by 25%.
    passed = distances[expected] < .12 and all(
        distance > .25 for value, distance in distances.items() if value != expected)
    return dict(passed=passed, expected=expected, distances=distances,
                center_box=box, ink_pixels=count)


@walkthrough('Photometry Q artwork follows the selected mode', role='test',
             start_from=photometry.assign_q, feature='highlight_metering')
def q_artwork(camera, guide):
    assert (camera.catalog.grid['rows'], camera.catalog.grid['columns']) == (4, 4)
    templates = _templates(camera)
    guide.report['photometry_q_artwork'] = []
    # Both transition directions matter: RAW must replace HL, and HL must
    # replace RAW. A logical value can change before native paint completes.
    values = (3, 4, 3) if 4 in templates else (3,)
    for value in values:
        camera.return_to_shooting()
        camera.press('q', navigation=True, capture=False)
        photometry._wait_for_q_grid(camera)
        camera.select_q_tile(2, 4)
        # Focal Q uses white ink (focal_q_paints.h) and applies the turn directly.
        focal = camera.focalized_ui_menu.native_q(camera.board)
        for _ in range(5):
            if photometry.photometry_value(camera) == value:
                break
            photometry.turn_q_photometry(camera, guide)
        assert photometry.photometry_value(camera) == value
        observations = []
        def qualifies(png):
            measured = _measure(png, templates, value, light=focal)
            observations.append(measured)
            return measured['passed']
        camera.capture(pixels=qualifies)
        assert observations[-1]['passed']
        guide.report['photometry_q_artwork'].append(dict(
            value=value, asset_sha256=templates[value]['asset_sha256'],
            observations=observations))
        with guide.step(photometry.LABELS[value] + ' artwork in Q'):
            assert photometry.q_photometry(camera) == value
        camera.press('q', navigation=True)
        camera.return_to_shooting()


for_stock_style(q_artwork)
