"""The aspect mask in the viewfinder frames the photo, as it does on the LCD.

The viewfinder is a 1024x768 panel with square pixels; the LCD stretches the
640-column canvas by 9/8. On an X-E2S 1.11 camera a 1:1 mask drawn with the
LCD's geometry did not match the photo in the viewfinder."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_capability, needs_stock
from tools.walkthroughs.framing.outcomes import ASPECTS, apply_menu_choice
from tools.walkthroughs.live_view_displays import electronic_finder, eye_sensor

# Display pixels the mask's opening may differ from the photo's rectangle by.
TOLERANCE = 4


def viewfinder_graphics(camera):
    """The OSD windows of display engine 0, composed at the panel's own size."""
    import numpy as np
    from emulator.viewer.graphics_memory import compose_graphics
    memory = camera.osd_memory
    planes = memory.read_graphics(0, stock_buffer=memory.read_buffer(0))
    assert planes is not None, 'No coherent published viewfinder OSD windows'
    width, height = memory.canvas_size(0)
    return np.asarray(compose_graphics(memory.inspect, width, height, planes))


def photo_rectangle(aspect, scene):
    """The photo's rectangle within the live view stock shows, in panel pixels.

    Stock clips its live view window to the field of a native aspect ratio
    (16:9 and 1:1); an added one is a centered part of the 3:2 field."""
    width, height = ASPECTS[aspect].dimensions[0]
    clip = scene['clip_rectangle']
    left, top, window_width, window_height = clip['x'], clip['y'], clip['width'], clip['height']
    if width * window_height >= height * window_width:
        fitted = window_width, round(window_width * height / width)
    else:
        fitted = round(window_height * width / height), window_height
    return (left + (window_width - fitted[0]) // 2, top + (window_height - fitted[1]) // 2, *fitted)


def mask_opening(pixels, scene):
    """The rectangle the black mask leaves open over live view, in panel pixels."""
    import numpy as np
    masked = (pixels[:, :, :3].max(axis=2) < 8) & (pixels[:, :, 3] >= 250)
    canvas_width, canvas_height = scene['canvas']
    x_scale, y_scale = canvas_width / pixels.shape[1], canvas_height / pixels.shape[0]
    clip = scene['clip_rectangle']
    left, top, width, height = clip['x'], clip['y'], clip['width'], clip['height']
    window = masked[int(top / y_scale) + 1:int((top + height) / y_scale) - 1,
                    int(left / x_scale) + 1:int((left + width) / x_scale) - 1]
    columns = np.nonzero(window.mean(axis=0) < .5)[0]
    rows = np.nonzero(window.mean(axis=1) < .5)[0]
    assert columns.size and rows.size, 'The mask covers the whole live view'
    x = (int(left / x_scale) + 1 + columns[0]) * x_scale
    y = (int(top / y_scale) + 1 + rows[0]) * y_scale
    return (round(x), round(y), round((columns[-1] - columns[0] + 1) * x_scale),
            round((rows[-1] - rows[0] + 1) * y_scale))


def differences(opening, photo):
    """Edge distances; an opening that reaches the window's edge has no bar to draw."""
    return [abs(a - b) for a, b in ((opening[0], photo[0]), (opening[1], photo[1]),
                                   (opening[0] + opening[2], photo[0] + photo[2]),
                                   (opening[1] + opening[3], photo[1] + photo[3]))]


def viewfinder_opening(camera, guide, index, name='viewfinder', *, prepare=None):
    """What the mask leaves open in the viewfinder, beside the photo's own rectangle there.

    `prepare` runs once the viewfinder is lit, to choose its own display level."""
    from PIL import Image
    from tools.walkthroughs.framing.memory import main_canvas, main_image
    aspect = ASPECTS[index]
    eye_sensor(camera, True)
    if prepare is not None:
        prepare()
    with camera.display_output('viewfinder'):
        scene = main_image(camera)
        assert scene is not None and scene.rgb is not None, 'No live view in the viewfinder'
        assert scene.state['canvas'][0] > 720, ('The output is not the viewfinder', scene.state)
        graphics = viewfinder_graphics(camera)
        opening = mask_opening(graphics, scene.state)
        panel = main_canvas(scene).convert('RGBA')
        panel.alpha_composite(Image.fromarray(graphics, 'RGBA'))
        panel.convert('RGB').save(guide.output / f'{name}-{aspect.label.replace(":", "-")}.png')
    photo = photo_rectangle(index, scene.state)
    eye_sensor(camera, False)
    return dict(aspect=aspect.label, opening=opening, photo=photo,
                live_view=scene.state['clip_rectangle'], canvas=scene.state['canvas'])


@needs_capability('viewfinder')
@needs_stock('usb_debug_event_name_callback')
@walkthrough('Every aspect ratio masks the viewfinder to the photo', role='test', feature='aspect_ratio')
def viewfinder_mask(camera, guide):
    apply_menu_choice(camera, guide, 'shape_surround_item', 0, 'BLACK')
    observations = guide.report.setdefault('viewfinder_masks', [])
    failures = []
    for index, aspect in enumerate(ASPECTS):
        apply_menu_choice(camera, guide, 'shape_aspect_item', index, aspect.label, hold=0.4)
        camera.return_to_shooting()
        with guide.step(f'{aspect.label} in the viewfinder'):
            eye_sensor(camera, True)
            electronic_finder(camera)
            observations.append(viewfinder_opening(camera, guide, index))
            if max(differences(observations[-1]['opening'], observations[-1]['photo'])) > TOLERANCE:
                failures.append(observations[-1])
    assert not failures, ('The viewfinder mask does not frame the photo', failures)
