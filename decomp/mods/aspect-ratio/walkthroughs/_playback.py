"""Playback operations on a shaped photo through Focalized UI's playback menu.

Focalized UI owns the playback menu on EXR II. RAW CONVERSION, RESIZE and
CROP open from it and hand over to stock's own screens.
"""
from contextlib import contextmanager
from importlib import import_module

from tools.walkthroughs.photos import PhotoInventory

_hero = import_module('decomp.mods.focalized-ui.walkthroughs.hero')
_wait_page = _hero._wait_focalized_ui_page
_page_text = _hero._page_text
_press = import_module('decomp.mods.focalized-ui.walkthroughs.menu_walk')._press_camera_contact
_select_row = import_module('decomp.mods.focalized-ui.walkthroughs.pc_save')._select_row

SIZES = ('M', 'S', '640')


@contextmanager
def screen_on_failure(camera, name):
    """Keep the screen a failing step stopped on."""
    try:
        yield
    except Exception:
        (camera.output / f'{name}-failure.png').write_bytes(camera.capture().png())
        raise


def _scene(camera):
    return camera.render_probe()['current_page']


def _left(camera, scene, description):
    """Wait until stock shows a scene other than `scene`."""
    camera.wait_until(lambda: _scene(camera) != scene, description, seconds=30, track_frames=False)
    camera._capture(allow_selection_change=True)


def _press_until_left(camera, key, description, *, tries=2):
    """Press KEY until stock leaves the scene it shows; stock can drop a key
    that arrives while it is still drawing."""
    scene = _scene(camera)
    for attempt in range(tries):
        _press(camera, key)
        try:
            camera.wait_until(lambda: _scene(camera) != scene, description, seconds=10, track_frames=False)
            break
        except (RuntimeError, TimeoutError):
            if attempt == tries - 1:
                raise
    camera._capture(allow_selection_change=True)


class Playback:
    """The photo in playback, with Focalized UI's playback menu open."""

    def __init__(self, camera, photo):
        self.camera = camera
        camera.enter_playback(photo)
        self.inventory = PhotoInventory(camera.board, camera.photo_store)
        self.before = self.inventory.poll(strict=True)
        # Stock can drop MENU just after the photo appears.
        for attempt in range(2):
            _press(camera, 'menu')
            try:
                camera.wait_until(lambda: camera.focalized_ui_menu.open(camera.board), 'the PLAYBACK MENU',
                                  seconds=5, track_frames=False)
                break
            except (RuntimeError, TimeoutError):
                if attempt:
                    raise
        self.root = _wait_page(camera, 'FocalUI Playback',
                               lambda page: page.depth == 1 and page.item_count > 0, settle=True)

    def saved(self, description):
        """The one JPEG the operation stores."""
        camera, inventory, before = self.camera, self.inventory, self.before

        def added():
            new = inventory.poll().keys() - before.keys()
            if len(new) > 1 or any(not path.endswith('.JPG') for path in new):
                raise AssertionError(f'{description}: unexpected files {sorted(new)}')
            return bool(new)
        camera.wait_until(added, description, seconds=60, track_frames=False)
        photos = inventory.poll(strict=True)
        path, = photos.keys() - before.keys()
        return photos[path]

    def resize(self, size):
        """RESIZE to M, S or 640; stock offers all three only for an L photo."""
        camera = self.camera
        _select_row(camera, self.root, 'RESIZE')
        page = _wait_page(camera, 'Resize offers M, S and 640',
                          lambda page: page.popup_open and page.popup_count == 3, settle=True)
        target = SIZES.index(size)
        while page.popup_focused != target:
            key = 'down' if page.popup_focused < target else 'up'
            previous = page.popup_focused
            _press(camera, key)
            page = _wait_page(camera, 'Selected resize size',
                              lambda view: view.popup_open and view.popup_focused != previous, settle=True)
        _press_until_left(camera, 'ok', 'resize review')
        _press(camera, 'ok')
        return self.saved('one resized JPEG')

    def crop(self):
        """CROP two zoom steps in: OK reviews the frame, OK stores it. Stock
        grays OK out until the frame is zoomed."""
        camera = self.camera
        scene = _scene(camera)
        _select_row(camera, self.root, 'CROP')
        _left(camera, scene, 'the CROP editor')
        for _ in range(2):
            _press(camera, 'drive')
        _press_until_left(camera, 'ok', 'the CROP review')
        _press(camera, 'ok')
        return self.saved('one cropped JPEG')
