"""RESIZE on any shot of a series stacks the whole series and saves the result as a new file. Runs on a build with
focus-stacking-probe, which marks shots as a series as FOCUS BKT does."""
import io
import struct

import numpy as np
from PIL import Image, ImageFilter
from fujimod.walkthroughs import walkthrough
from tools.bringup.locators.corpus import Corpus
from tools.bringup.locators.menu_layout import enum_names
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.navigation import select_value
from tools.walkthroughs.photos import PhotoInventory
from tools.walkthroughs.text_entry import drawn_texts
from tools.walkthroughs.films.catalog import fresh_photo_dimensions
from tools.walkthroughs.target import firmware_id

WIDTH, HEIGHT = fresh_photo_dimensions(firmware_id())
RUNNING, STACKED, CORE1_STALLED = 1, 2, 9   # focus_stacking.c
SHOTS, MIXED, SCALE, ROWS, MOVED = 4, 8, 16, 56, 72    # offsets in focus_stacking_status
PROBE_DONE = 2                              # focus-stacking-probe/probe.c
ALIAS = 0x40000000
# The walkthroughs reach SHOOT WITHOUT LENS through stock's menu tree.
STOCK_MENU = card_files({'FUJIMOD/SETTINGS.JSN': b'{"menu":{"style":"stock"}}'})
LIVE, STARTED, DONE = 0, 4, 8   # offsets in struct FM_CoreJob


def scenes():
    """The same texture in two shots: the near one is sharp on the left, the far one on the right."""
    rows, columns = np.indices((HEIGHT // 8, WIDTH // 8))
    texture = 60 + 100 * ((rows // 51 + columns // 51) % 2) + np.random.default_rng(1).integers(0, 70, rows.shape)
    sharp = Image.fromarray(texture.astype(np.uint8)).resize((WIDTH, HEIGHT), Image.Resampling.BICUBIC).convert('RGB')
    blurred = sharp.filter(ImageFilter.BoxBlur(12))
    left = (0, 0, WIDTH // 2, HEIGHT)
    near, far = blurred.copy(), sharp.copy()
    near.paste(sharp.crop(left), left)
    far.paste(blurred.crop(left), left)
    return near, far


def scaled(image, scale):
    """The picture as the emulator's resize engine samples it: about the center, the pixel below (emulator/image_warp.py)."""
    rows, columns = (np.floor((size - 1) / 2 + (np.arange(size) - (size - 1) / 2) * scale / 4096).astype(int) for size in image.shape)
    return image[rows[:, None], columns]


def resize(camera, photo, option, seconds=180, watch=lambda: None, saves=True):
    """Stock RESIZE, by its menu item. option: 0 M, 1 S, 2 640. `watch` is called while it works. `saves`: a new photo is
    expected; else the stack must end with none. The X-E2 has the same route in xe2_native_menu.py."""
    items = enum_names(Corpus(camera.catalog.firmware_id), 'UI_MENUCOM_ITEM_PLAY_RESIZE')
    inventory = PhotoInventory(camera.board, camera.photo_store)
    before = inventory.poll(strict=True)
    camera.enter_playback(photo)
    # MENU is dropped while the photo's page is still being drawn.
    camera.wait_until(lambda: all(task['status'] == 0x12 for task in camera.render_probe()['tasks'].values()), 'the photo page drawn', seconds=15)
    with camera.guide.action():
        camera.press('menu', navigation=True)
        select_value(camera, items['UI_MENUCOM_ITEM_PLAY_RESIZE'])
        camera.press('right', navigation=True)
        select_value(camera, option)
        camera.press('menu', navigation=True)
        assert any('RESIZE OK?' in text for text in drawn_texts(camera)), drawn_texts(camera)
        camera.press('menu', navigation=True)
    if saves:
        camera.wait_until(lambda: watch() or len(inventory.poll().keys() - before.keys()) == 1, 'the new JPEG on the SD card',
                          seconds=seconds, track_frames=False, max_run_instructions=300_000,
                          ignored_devices=(camera.board.native_storage_nodes['sd-host'],))
    else:
        camera.wait_until(lambda: watch() or status(camera, 0) not in (0, RUNNING), 'the stack ended', seconds=seconds,
                          track_frames=False, max_run_instructions=300_000,
                          ignored_devices=(camera.board.native_storage_nodes['sd-host'],))
        camera.wait_until(lambda: all(task['status'] == 0x12 for task in camera.render_probe()['tasks'].values()), 'RESIZE ended',
                          seconds=15)
    photos = inventory.poll(strict=True)
    added = photos.keys() - before.keys()
    if not saves:
        assert not added, added
        (camera.output / 'resize-discarded.png').write_bytes(camera.capture().png())  # what playback shows after it
    else:
        path, = added
    if camera.render_probe()['ui_mode'] == camera.catalog.modes['play']:
        # Entering playback or preparing a still while still in playback stalls the guide.
        camera.tap_physical('playback_button', navigation=True, screens=camera._shooting_pages())
        camera.wait_until(camera._shooting_return_ready, 'REC after RESIZE', seconds=15)
    return photos[path] if saves else None


def mark_series(camera, on):
    """Shots taken from now on are (or are not) marked as a series; the probe leaves RESIZE to stacking."""
    camera.board.write_memory(camera.symbols['focus_stacking_probe'] & ~ALIAS, struct.pack('<I', PROBE_DONE), 0)
    camera.board.write_memory(camera.symbols['focus_stacking_probe_series'] & ~ALIAS, struct.pack('<I', on), 0)


def take_shots(camera, guide, alone=False):
    """A near and a far shot as a series; `alone`: first a shot of no series, which the series must leave out."""
    camera.prepare_still_capture()
    photos = []
    with guide.step('Take a shot of no series, then a near and a far shot as a series' if alone else 'Take a near and a far shot as a series'):
        for marked, scene in [*([(0, scenes()[1])] if alone else []), *((1, scene) for scene in scenes())]:
            mark_series(camera, marked)
            camera.set_scene_rgb(WIDTH, HEIGHT, scene.tobytes())
            photos.append(camera.take_photo())
    return photos[1:] if alone else photos


def status(camera, offset):
    return camera.word(camera.symbols['focus_stacking_status'] + offset)


@STOCK_MENU
@still_capture_inputs
@walkthrough('RESIZE on the near shot stacks the whole series')
def two_shots(camera, guide):
    photos = take_shots(camera, guide, alone=True)
    files = [camera.card_file(photo['path']) for photo in photos]
    with guide.step('Run RESIZE on the near shot'):
        result = resize(camera, photos[0], 0)
    assert status(camera, 0) == STACKED
    assert (status(camera, SHOTS), status(camera, MIXED)) == (1, 1)  # the shot of no series is left out
    warped = struct.unpack('<f', struct.pack('<I', status(camera, MOVED)))[0] > 0  # else the resize engine scaled it
    rows, missed = status(camera, ROWS), status(camera, ROWS + 4)
    assert rows >= 5 + 2 * warped and missed == 0, (rows, missed)  # core 1 helped with every shared run: sampling, looking, both shears and the fit's refine rows
    assert [camera.card_file(photo['path']) for photo in photos] == files      # the shots are untouched
    images = [Image.open(io.BytesIO(data)) for data in (*files, camera.card_file(result['path']))]
    assert images[-1].size == (WIDTH, HEIGHT)
    near, far, stacked = (np.asarray(image.convert('L')).astype(int) for image in images)
    left, right = np.s_[:, 100:WIDTH // 2 - 100], np.s_[:, WIDTH // 2 + 100:-100]
    difference = lambda a, b, half: float(np.abs(a - b)[half].mean())
    scale = status(camera, SCALE)
    error = dict(scale=scale, shots_left=difference(near, far, left), shots_right=difference(near, far, right),
                 stack_left=difference(stacked, scaled(near, scale), left), stack_right=difference(stacked, far, right))
    guide.report['stack'] = error
    print('STACK', error, flush=True)
    assert min(error['shots_left'], error['shots_right']) > 10, error
    assert abs(scale - 4096) <= 1, error                        # of 4096: the shots are of one size
    # Each half from its sharp shot. The fitted map may move a shot by a fraction of a pixel, which changes its fine
    # texture by a few levels, a small part of the difference between the shots.
    assert error['stack_left'] < error['shots_left'] / 4 and error['stack_right'] < error['shots_right'] / 4, error
    with guide.step('Show the stack, then take a photo'):
        shown = camera.enter_playback(result)
        assert tuple(shown['dimensions']) == (WIDTH, HEIGHT)
        camera.tap_physical('playback_button', navigation=True, screens=camera._shooting_pages())
        camera.wait_until(camera._shooting_return_ready, 'REC after playback', seconds=15)
        after = camera.take_photo()
        assert tuple(after['dimensions']) == (WIDTH, HEIGHT), after


@STOCK_MENU
@still_capture_inputs
@walkthrough('Core 1 stops while it helps to stack: nothing is saved')
def core_stops(camera, guide):
    photos = take_shots(camera, guide)
    files = [camera.card_file(photo['path']) for photo in photos]
    core1, stopped = camera.symbols['FM_CoreRows_core1'], []

    def stop():
        live, started, done = (camera.word(core1 + offset) for offset in (LIVE, STARTED, DONE))
        if not stopped and live and live == started != done:    # core 1 is at work: cancel it behind CPU0's back
            camera.board.write_memory(core1 & ~ALIAS, bytes(4), 0)
            stopped.append(live)

    with guide.step('Run RESIZE on the far shot, and stop core 1'):
        resize(camera, photos[-1], 0, watch=stop, saves=False)
    assert stopped and status(camera, 0) == CORE1_STALLED
    assert [camera.card_file(photo['path']) for photo in photos] == files
    with guide.step('Run RESIZE again'):
        result = resize(camera, photos[-1], 0)
    assert status(camera, 0) == STACKED
    assert Image.open(io.BytesIO(camera.card_file(result['path']))).size == (WIDTH, HEIGHT)
