from fujimod.walkthroughs import ref
from .outcomes import ASPECTS,SURROUNDS,assert_aspect,assert_recording,expected_frame,_graphics

def _assign_tile(camera, guide, item='shape_aspect_item', row=2, column=4):
    reference = ref(menu=item)
    tile = (row-1)*4+column-1
    custom_tile = camera.q_assignment(0)
    with guide.step('Choose the tile you want to change', f'Row {row}, column {column}.'):
        camera.select_q_tile(row, column)
        assert camera.menu()['selected_item']['value'] == tile
    camera.press('menu')
    assert any(row['value'] == camera.assignment_key(item)
               for row in camera.menu()['raw_items']), camera.menu()
    guide.pause(1.5)

    with guide.step(t'Choose {reference}'):
        key = camera.assignment_key(item)
        camera.until('up', lambda m: m['selected_item']['value'] == key, 50)
        assert camera.menu()['selected_item']['value'] == key
    camera.press('menu')
    assert camera.q_assignment(tile) == item
    assert camera.q_assignment(0) == custom_tile

    with guide.step('Press DISP/BACK to return to shooting'):
        assert camera.q_assignment(tile) == item
    camera.return_to_shooting()
    assert camera.q_assignment(tile) == item


def _dial_to(camera, item, index):
    for _ in range(camera.inventory.items[camera.symbols[item]]['choice_capacity']+1):
        current = camera.q_preview(item)
        if current == index:
            return
        camera.dial(1 if index > current else -1)
    raise AssertionError(('Native Q dial did not select the choice', item, index))


def _assert_shooting(camera, aspect, *, surround=0):
    # Mode 3 alone also occurs while Q is open. Check the native menu
    # cursor and published scene/masks in the illustrated step itself.
    camera.menu()
    camera.set_display_level('info_off')
    assert_recording(camera, aspect, surround=surround)


def _assert_shooting_screenshot(camera, aspect):
    """Check the saved LCD composite, including the unobscured scene."""
    import numpy as np
    from PIL import Image
    from .memory import main_image, main_canvas
    main = np.asarray(main_canvas(main_image(camera)))
    shot = camera.output / camera.guide.report['steps'][-1]['screenshot']
    pixels = np.asarray(Image.open(shot).convert('RGB'))
    assert pixels.shape == main.shape, (pixels.shape, main.shape)
    x, y, width, height = expected_frame(aspect, 100, pixels.shape[1])
    # Sample the retained scene above and below REC's central warning band.
    # Edge information, the center AF box and a real SD warning are overlays
    # on shooting view; none should be mistaken for the full Q glass/grid.
    differences = []
    for upper, lower in ((3, 4), (6, 7)):
        region = (slice(y+height*upper//10, y+height*lower//10),
                  slice(x+width*3//10, x+width*7//10))
        differences.append(np.abs(pixels[region].astype(int)-main[region].astype(int)))
    unchanged = sum(int((difference.max(axis=2) <= 2).sum()) for difference in differences) / sum(
        difference.shape[0]*difference.shape[1] for difference in differences)
    assert unchanged > .8, ('Published LCD still obscures the shooting scene', unchanged, str(shot))
    camera.guide.report.setdefault('shooting_screenshots', []).append(dict(
        screenshot=camera.guide.report['steps'][-1]['screenshot'], visible_scene_fraction=unchanged))
