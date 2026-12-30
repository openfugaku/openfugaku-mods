"""The JPEG's embedded thumbnail and preview carry the photo's own framing.

Playback shows the 160x120 thumbnail and the 320x240 preview before it has
decoded the photo. With an added aspect ratio an uncropped preview made the
picture jump to its shape a moment after it appeared (X-E2S 1.11 camera)."""
from io import BytesIO

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.framing.exposure import auto_exposure
from tools.walkthroughs.framing.outcomes import ASPECTS, apply_menu_choice, manual_focus

# Added aspect ratios on both sides of 3:2, then the native ones.
ORDER = ('7:6', '65:24', '4:3', '5:4', '17:6', '2.35:1', '16:9', '3:2', '1:1')
SIZES = {'thumbnail': (160, 120), 'preview': (320, 240)}
# Pixels of each embedded image its lit box may differ from the photo's by.
TOLERANCE = {'thumbnail': 3, 'preview': 4}


def embedded_images(data):
    """The thumbnail and preview JPEGs inside a photo's file, by their sizes."""
    from PIL import Image
    found = {}
    offset = data.find(b'\xff\xd8\xff', 2)
    while offset >= 0:
        try:
            image = Image.open(BytesIO(data[offset:]))
            image.load()
        except (OSError, SyntaxError):
            image = None
        for name, size in SIZES.items():
            if image is not None and image.size == size:
                found.setdefault(name, image.convert('RGB'))
        offset = data.find(b'\xff\xd8\xff', offset + 3)
    return found


def lit_box(image):
    """The rectangle of the image that is not black: (left, top, width, height)."""
    import numpy as np
    lit = np.asarray(image).max(axis=2) > 32
    assert lit.any(), 'The embedded image is black'
    # The crop's border has no lit pixels, however dark the scene is at the
    # picture's edge: X-E2 4.11's 17:6 photo ends in ground lit over a third
    # of its width. A tenth ignores the few pixels JPEG rings past the edge.
    columns = np.nonzero(lit.mean(axis=0) > lit.mean(axis=0).max() / 10)[0]
    rows = np.nonzero(lit.mean(axis=1) > lit.mean(axis=1).max() / 10)[0]
    return (int(columns[0]), int(rows[0]), int(columns[-1] - columns[0] + 1), int(rows[-1] - rows[0] + 1))


def shape_error(box, dimensions):
    """How far the box's shape is from the photo's, in pixels of its height."""
    return abs(box[3] - box[2] * dimensions[1] / dimensions[0])


@walkthrough("Embedded previews share the photo's framing", role='test', feature='aspect_ratio')
def embedded_previews(camera, guide):
    manual_focus(camera, guide)
    auto_exposure(camera, guide)
    observations = guide.report.setdefault('embedded_previews', [])
    failures = []
    for label in ORDER:
        index = next(i for i, aspect in enumerate(ASPECTS) if aspect.label == label)
        apply_menu_choice(camera, guide, 'shape_aspect_item', index, label, hold=0.4)
        camera.return_to_shooting()
        with guide.step(f'Take a {label} photo'):
            photo = camera.take_photo()
        images = embedded_images(camera.card_file(photo['path']))
        assert set(images) == set(SIZES), ('Embedded images missing', label, sorted(images))
        for name, image in images.items():
            image.save(guide.output / f'{label.replace(":", "-")}-{name}.png')
        boxes = {name: lit_box(image) for name, image in images.items()}
        observations.append(dict(aspect=label, dimensions=list(photo['dimensions']), **boxes))
        for name, box in boxes.items():
            # Both images show the photo, whole and centered, at one scale.
            centered = (abs(2 * box[0] + box[2] - SIZES[name][0]) <= 2 * TOLERANCE[name]
                        and abs(2 * box[1] + box[3] - SIZES[name][1]) <= 2 * TOLERANCE[name])
            if not centered or shape_error(box, photo['dimensions']) > TOLERANCE[name]:
                failures.append(dict(aspect=label, image=name, box=box,
                                     photo=list(photo['dimensions'])))
        # The thumbnail is the preview at half its size.
        if any(abs(2 * small - large) > 2 * TOLERANCE['thumbnail']
               for small, large in zip(boxes['thumbnail'], boxes['preview'])):
            failures.append(dict(aspect=label, image='thumbnail against preview', **boxes))
    assert not failures, ("Embedded images do not share the photo's framing", failures)
