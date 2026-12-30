"""Visible recording, capture, playback and information postconditions."""
from tools.walkthroughs.films.selection import selected_film
import numpy as np
from PIL import Image

from tools.walkthroughs.films.catalog import selected_photo_dimensions
from tools.walkthroughs.films.observe import live_frame, memory
from tools.walkthroughs.films.photo import assert_still_photo_pixels


def recording_thumbnail(camera, dimensions=None):
    """Display raster at 48x32; `dimensions` crops it to that photo's frame.

    Playback letterboxes or pillarboxes a photo whose aspect differs from the
    panel (X30 4:3 on a 3:2 panel shows 40-pixel side bars); only the photo
    region can be compared with the JPEG.
    """
    from emulator.display import render_rgb
    main = live_frame(camera)
    source = int(main['source'], 0)
    width, height, stride = main['width'], main['height'], main['stride']
    raw = memory(camera, source, (height - 1) * stride + width * 2)
    rgb = render_rgb(raw, width, height, stride=stride,
                     packing=main['packing'], matrix=main['matrix'])
    image = Image.fromarray(rgb)
    if dimensions is not None:
        photo_width, photo_height = dimensions
        if width * photo_height > height * photo_width:
            shown = round(height * photo_width / photo_height)
            image = image.crop(((width - shown) // 2, 0, (width + shown) // 2, height))
        elif width * photo_height < height * photo_width:
            shown = round(width * photo_height / photo_width)
            image = image.crop((0, (height - shown) // 2, width, (height + shown) // 2))
    return np.asarray(image.resize((48, 32), Image.Resampling.BOX), dtype=float)


def current_recording_thumbnail(camera):
    """Read the currently published RAM raster without running a nested wait."""
    from tools.walkthroughs.framing.memory import main_image
    if camera.check(camera.session.sample(False)) is None:
        return None
    main = main_image(camera)
    if main is None or main.rgb is None:
        return None
    return np.asarray(Image.fromarray(main.rgb).resize((48, 32), Image.Resampling.BOX), dtype=float)


def assert_photo_pixels(camera, photo, recording):
    """The new JPEG must contain the chosen look, beyond a settings readback.

    Compare the scene at a low spatial frequency: the JPEG and live view have
    independent sizing/encoding, but should retain the same tone and color.
    Pixel tolerances are explicit and cannot be satisfied by a blank frame.
    """
    evidence = camera.photo_store.get(photo['path'])
    dimensions = selected_photo_dimensions(camera)
    assert tuple(evidence.metadata['dimensions']) == dimensions
    rgb = evidence.box48x32()
    assert float(rgb.std()) > 12, 'The captured scene is empty or flat'
    error = np.abs(rgb - recording)
    assert float(error.mean()) < 12, ('JPEG does not preserve the recorded film look', float(error.mean()))
    assert float(np.quantile(error, .99)) < 40, 'JPEG colors diverge from the recording view'
    return rgb


def view_in_shooting(camera, guide, *, value, label, expected_recipe):
    camera.return_to_shooting()
    with guide.step(f'View {label} in shooting', hold=2):
        assert selected_film(camera) == value
        from tools.walkthroughs.films.observe import assert_recipe_applied
        assert_recipe_applied(camera, expected_recipe)


def photo_workflow(camera, guide, *, value, label, expected_recipe):
    camera.prepare_still_capture()
    view_in_shooting(camera, guide, value=value, label=label, expected_recipe=expected_recipe)

    photo = camera.take_photo()
    dimensions = selected_photo_dimensions(camera)
    with guide.step('View the captured photograph'):
        assert tuple(photo['dimensions']) == dimensions
        pixels = assert_still_photo_pixels(camera, photo, expected_recipe)
        if value >= 14:
            from tools.walkthroughs.films.photo import added_film_mode
            added_film_mode(camera.card_file(photo['path']), value)
    playback = camera.enter_playback(photo)
    with guide.step(f'View {label} in playback', hold=2):
        assert playback['path'] == photo['path']
        assert tuple(playback['dimensions']) == dimensions
        assert playback['decoder'] and playback['resize'] and playback['main']
        displayed = recording_thumbnail(camera, dimensions)
        assert float(np.abs(displayed - pixels).mean()) < 12, 'Playback does not show the new JPEG look'
    information = camera.show_photo_information()
    with guide.step('View the photograph information'):
        assert information['path'] == photo['path']
        assert tuple(information['dimensions']) == dimensions
        assert information['decoder'] and information['resize'] and information['main']
        assert information['info_display'] is True
        assert float(np.abs(recording_thumbnail(camera, dimensions) - pixels).mean()) < 12
    camera.half_press_shutter()
    camera.return_to_shooting()
    camera.set_display_level('standard')
