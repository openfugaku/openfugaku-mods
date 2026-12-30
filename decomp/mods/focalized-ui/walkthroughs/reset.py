"""SET-UP > RESET asks stock's RESET … OK? and resets."""
from fujimod.walkthroughs import ref, walkthrough

from .hero import IMAGE_QUALITY

RESET = ref(menu='ui_setup_menu_node', key=0xa0)


def _quality(camera):
    camera.open_menu_item(IMAGE_QUALITY)
    value = camera.menu()['cursor']
    camera.return_to_shooting()
    return value


def _brightness(camera):
    """Mean level of the LCD. Stock's menu model reads the same for its
    RESET popup and the RESET … OK? dialog over it; the dialog is a light
    panel over the dark menu."""
    from io import BytesIO
    from PIL import Image, ImageStat
    frame = camera.board.scanout(1, png=True)
    return sum(ImageStat.Stat(Image.open(BytesIO(frame.png)).convert('L')).mean)


@walkthrough('Confirm SHOOTING MENU RESET on stock\'s dialog')
def shooting_reset(camera, guide):
    default = _quality(camera)
    changed = 0 if default else 1
    camera.open_menu_item(IMAGE_QUALITY)
    camera.select_menu_item(ref(menu=1, key=changed, via=IMAGE_QUALITY))
    camera.press('ok', navigation=True)
    camera.return_to_shooting()
    assert _quality(camera) == changed
    camera.open_menu_item(RESET)
    assert _brightness(camera) < 100
    # Stock's menu model still names the RESET popup's row, which the dialog
    # covers, so no screenshot of the dialog can show that row selected.
    camera.press('ok', navigation=True, capture=False)
    camera.wait_until(lambda: _brightness(camera) > 150, 'RESET SHOOTING MENU OK?',
                      seconds=15, track_frames=False)
    assert not camera.focalized_ui_menu.open(camera.board)
    camera.press('up', navigation=True, capture=False)
    camera.press('ok', navigation=True, capture=False)
    # Stock keeps its menu up while it resets, then leaves it.
    camera.wait_until(lambda: not camera.focalized_ui_menu.stock_shown(camera.board), 'SHOOTING MENU RESET',
                      seconds=15, track_frames=False)
    with guide.step('IMAGE QUALITY is back to its default'):
        assert _quality(camera) == default
