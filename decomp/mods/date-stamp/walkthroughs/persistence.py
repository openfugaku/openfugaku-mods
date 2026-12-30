"""The date stamp's four settings survive native POWER shutdown and a cold boot
with the same SD and NAND media, and the next photograph still carries the
stamp they describe."""
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.outcomes import apply_menu_choice

from . import stamp_pixels as pixels
from .options import CORNER, FORMAT, ON, STYLE

ON_INDEX, WHITE, TIME, LEFT = 1, 1, 3, 1
WORDS = ('date_stamp_on', 'date_stamp_style', 'date_stamp_format', 'date_stamp_corner')


def _choice(camera, guide, item, index, label):
    row = ref(menu=item)
    camera.select_menu_item(row)
    camera.open_menu_item(row)
    with guide.step(f'Read {label} after restarting'):
        assert camera.menu()['selected_item']['value'] == index
    camera.press('menu')


# It takes photographs: the body's still sensor input (without it the X30's
# first shutter press never writes a JPEG).
@still_capture_inputs
@walkthrough('Keep the date stamp after turning the camera off and on')
def power_cycle(camera, guide):
    # No warm-up shot on either side of the power cycle: the OFF shot and the
    # stamped one are both the first shot of a fresh scene, and a warm-up shot
    # costs 6 of the 60 CPU seconds.
    pixels.flat_scene(camera, guide, warmup=0, live_detail=True)
    camera.return_to_shooting()
    pixels.settle(camera)
    off = camera.card_file(camera.take_photo()['path'])
    for item, index, label in ((ON, ON_INDEX, 'ON'), (STYLE, WHITE, 'WHITE'), (FORMAT, TIME, 'TIME'),
                               (CORNER, LEFT, 'BOTTOM LEFT')):
        apply_menu_choice(camera, guide, item, index, label)
    wanted = dict(on='on', style='white', format='time', corner='left')
    camera.wait_until(lambda: pixels.settings(camera) == wanted, 'DATE STAMP saved', seconds=10)
    camera.return_to_shooting()
    with guide.fixture('Turn POWER off, then cold boot with the same SD and NAND media'):
        camera.power_cycle()
    camera.wait_until(lambda: tuple(camera.word(name) for name in WORDS) == (1, WHITE, TIME, LEFT),
                      'restore DATE STAMP', seconds=15)
    for item, index, label in ((ON, ON_INDEX, 'ON'), (STYLE, WHITE, 'WHITE'), (FORMAT, TIME, 'TIME'),
                               (CORNER, LEFT, 'BOTTOM LEFT')):
        _choice(camera, guide, item, index, label)
    assert pixels.settings(camera) == wanted
    pixels.flat_scene(camera, guide, warmup=0, live_detail=True)
    pixels.settle(camera)
    photo = camera.take_photo()
    with guide.step('View the photograph taken after restarting'):
        pixels.check(guide, camera.card_file(photo['path']), off, style='WHITE', fmt='TIME', corner='LEFT',
                     label='after power cycle')
