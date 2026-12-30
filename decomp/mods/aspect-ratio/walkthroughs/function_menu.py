from tools.walkthroughs.framing.function import assign_function, function_shows, open_function
"""One Fn assignment, then every ratio's complete photograph workflow."""
import struct

from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.native_objects import native_objects
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.size import choose_size
from tools.walkthroughs.framing.outcomes import (ASPECTS, SURROUNDS, apply_menu_choice, assert_recording,
                       image_size, manual_focus, photograph, select_choice)

# Captions a chooser may draw for a ratio in place of its label.
ASPECT_CAPTIONS = {'2.35:1': ('2.35:1', '47:20')}

button_dial = ref(menu=0x7a)
function_setting = ref(menu=0x7a, key=0)




def _aspects(first, stop):
    @still_capture_inputs
    @walkthrough(f'Aspect Ratios {first+1}–{stop} with Fn, capture and playback')
    def aspects(camera, guide):
        camera.prepare_still_capture()
        # Fn records a native commit only for a change, so a segment that
        # starts on its own ratio first applies a neighbor.
        manual_focus(camera, guide)
        if image_size(camera) != 0:
            choose_size(camera, guide, 0)
        if camera.word('shape_aspect_ratio') == ASPECTS[first].code:
            other = first + 1 if first + 1 < len(ASPECTS) else first - 1
            apply_menu_choice(camera, guide, 'shape_aspect_item', other, ASPECTS[other].label)
            camera.return_to_shooting()
        assign_function(camera, guide, 'shape_aspect_item')
        for index, aspect in list(enumerate(ASPECTS))[first:stop]:
            with guide.step('Press the Wi-Fi function button'):
                open_function(camera, 'shape_aspect_item')
                assert function_shows(camera, 'shape_aspect_item')
            with guide.step(f'Choose {aspect.label}'):
                select_choice(camera, index)
                assert camera.menu()['selected_item']['value'] == index
            camera.press('menu')
            camera.verify_option('shape_aspect_item', index,
                lambda camera, guide: photograph(camera, guide, index))
            # photograph() has returned to REC before this loop reopens Fn.
            assert not camera.word(camera.symbols['menu_cursor'] + camera.inventory.menu['cursor_active'])
            assert camera.render_probe()['ui_mode'] == camera.catalog.modes['record']
    aspects.walkthrough_factory = True
    return aspects


for _first in range(0, len(ASPECTS), 1):
    globals()[f'aspect_ratio_{_first+1}'] = _aspects(_first, _first+1)


@walkthrough('ASPECT RATIO through Fn', role='test', feature='aspect_ratio')
def function_row(camera, guide):
    """The declared row through the Fn picker, without capture and playback.

    The per-ratio guides above also photograph and play back a JPEG, which
    exceeds the 60-CPU-second walkthrough limit on a slow host.
    """
    camera.prepare_still_capture()   # a body with an interchangeable lens shows no scene without the fixture
    manual_focus(camera, guide)
    assign_function(camera, guide, 'shape_aspect_item')
    with guide.step('Press the Wi-Fi function button'):
        open_function(camera, 'shape_aspect_item')
        assert function_shows(camera, 'shape_aspect_item')
    with guide.step('See every aspect ratio whole'):
        for index, aspect in enumerate(ASPECTS):
            select_choice(camera, index)
            assert_value_whole(camera, index, aspect.label)
    with guide.step('Choose 65:24'):
        select_choice(camera, 1)
        assert camera.menu()['selected_item']['value'] == 1
    camera.press('menu')
    assert camera.word('shape_aspect_ratio') == ASPECTS[1].code
    with guide.step('View the 65:24 framing'):
        assert camera.render_probe()['ui_mode'] == camera.catalog.modes['record']


# The native Fn view's value column starts here and ends at the screen's
# right edge (lib/resources qfn_frontend.c).
FN_COLUMN_LEFT, FN_COLUMN_RIGHT = 475, 640
BITMAP_MAGIC = 0x58424d52  # lib/resources x70_bitmaps.h: a mod picture


def assert_value_whole(camera, index, label):
    """The selected ratio's value is drawn whole in the picker's value column."""
    menu = camera.menu()
    if menu.get('owner') == 'focalized-ui':
        # Focalized UI condenses each label to its row and counts any it clips.
        assert camera.word('FM_FocalRenderer_unfitLabels') == 0, ('value runs past its row', label)
        return
    if 'x70_qfn_fn_view' not in camera.symbols:
        # The X-Processor Pro engine's chooser has no pictures: the row draws its caption.
        captions = camera.native_menu_labels()
        assert captions[menu['cursor']] in ASPECT_CAPTIONS.get(label, (label,)), (label, captions)
        return
    # The native column shows the ratio's own picture, scaled in proportion.
    # The node's records pointer is two pointers before its end: +0x1c on the
    # 36-byte X70 node, +0x24 on the 44-byte X100T node.
    records = camera.word(camera.symbols['x70_qfn_fn_view'] + camera.inventory.menu['node_size'] - 8)
    picture = camera.word(records + 32 * (index + 1) + 4 * 5)
    magic, width, height = struct.unpack('<I2H', bytes(camera.board.read_memory(picture, 8, 0)))
    assert magic == BITMAP_MAGIC, (label, 'the value column shows its caption, not its picture')
    camera.wait_until(lambda: any(resource == picture and box[0] >= FN_COLUMN_LEFT
                                  for resource, _, box in native_objects(camera)),
                      f'{label} drawn in the value column', seconds=5)
    for resource, _, (left, top, right, bottom) in native_objects(camera):
        if resource != picture or left < FN_COLUMN_LEFT:
            continue
        assert right <= FN_COLUMN_RIGHT, (label, 'runs past the screen', right)
        assert abs((right - left) * height - (bottom - top) * width) <= 2 * height, \
            (label, 'drawn out of proportion', (right - left, bottom - top), (width, height))
