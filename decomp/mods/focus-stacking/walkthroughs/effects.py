"""DATE STAMP, FILM BORDERS and LIGHT LEAKS are left off the shots of a series and drawn once on the stack; shots with them
drawn in are refused."""
import io
import json
import struct

import numpy as np
from PIL import Image
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files, settings_loaded, still_capture_inputs

from .stack import HEIGHT, STACKED, WIDTH, resize, scenes, status

NO_SERIES = 12  # focus_stacking.c
TAG, SERIES = 0x1f06, 0x80000000  # fm_picture_effects.h
STAMP_BITS, LEAKS, BORDERS = 0x3f, 6, 11
ALIAS = 0x40000000
PROBE_DONE = 2  # focus-stacking-probe/probe.c
SETTINGS = {'menu': {'style': 'stock'}, 'date-stamp': {'on': 'on'}, 'film-borders': {'borders': 'on'}, 'light-leaks': {'leaks': 'strong'}}
COUNTERS = ('date_stamp_shots', 'borders_shots', 'light_leaks_shots')


def effects_tag(data):
    """The MakerNote's effects value, or None."""
    maker = Image.open(io.BytesIO(data)).getexif().get_ifd(0x8769).get(0x927c)
    assert maker[:8] == b'FUJIFILM', maker[:8]
    at = struct.unpack_from('<I', maker, 8)[0]
    for entry in range(struct.unpack_from('<H', maker, at)[0]):
        tag, kind, count, value = struct.unpack_from('<HHII', maker, at + 2 + 12 * entry)
        if tag == TAG:
            assert (kind, count) == (4, 1)
            return value
    return None


def counters(camera):
    return [camera.word(camera.symbols[name]) for name in COUNTERS]


def take(camera, guide, series, text):
    camera.board.write_memory(camera.symbols['focus_stacking_probe_series'] & ~ALIAS, struct.pack('<I', series), 0)
    camera.prepare_still_capture()
    photos = []
    with guide.step(text):
        for scene in scenes():
            camera.set_scene_rgb(WIDTH, HEIGHT, scene.tobytes())
            photos.append(camera.take_photo())
    return photos, [camera.card_file(photo['path']) for photo in photos]


@still_capture_inputs
@card_files({'FUJIMOD/SETTINGS.JSN': json.dumps(SETTINGS).encode()})
@walkthrough('Effects drawn once on a stack')
def on_stack(camera, guide):
    settings_loaded(camera, 'date_stamp_settings', 'borders_settings', 'light_leaks_settings')
    before = counters(camera)
    photos, files = take(camera, guide, 1, 'Take a near and a far shot as a series, with DATE STAMP, FILM BORDERS and LIGHT LEAKS on')
    assert counters(camera) == before, (counters(camera), before)          # left off the shots
    tags = [effects_tag(data) for data in files]
    assert tags[0] == tags[1] and tags[0] & SERIES and tags[0] & STAMP_BITS and tags[0] >> LEAKS & 3 == 2 and tags[0] >> BORDERS & 7, tags
    with guide.step('Run RESIZE on the far shot'):
        result = resize(camera, photos[-1], 0)
    assert status(camera, 0) == STACKED, status(camera, 0)
    assert [a + 1 for a in before] == counters(camera), (before, counters(camera))  # each drawn once, on the stack
    drawn = [camera.word(camera.symbols[name]) for name in ('date_stamp_last_status', 'borders_last_status')]
    assert drawn == [0, 0], drawn
    assert camera.word(camera.symbols['light_leaks_last_status']) in (0, 2)  # a leak, or a frame without one
    stacked = np.asarray(Image.open(io.BytesIO(camera.card_file(result['path']))).convert('L')).astype(int)
    far = np.asarray(Image.open(io.BytesIO(files[-1])).convert('L')).astype(int)
    assert stacked.shape == (HEIGHT, WIDTH)
    edge = np.s_[:HEIGHT // 50, WIDTH // 4:-WIDTH // 4]
    assert abs(stacked[edge].mean() - far[edge].mean()) > 20, (stacked[edge].mean(), far[edge].mean())  # the rebate
    guide.report['effects'] = dict(tag=hex(tags[0]), stack_edge=float(stacked[edge].mean()), shot_edge=float(far[edge].mean()))



@still_capture_inputs
@card_files({'FUJIMOD/SETTINGS.JSN': json.dumps(SETTINGS).encode()})
@walkthrough('Shots of no series, with effects drawn in, are resized as stock does')
def drawn_in(camera, guide):
    settings_loaded(camera, 'date_stamp_settings', 'borders_settings', 'light_leaks_settings')
    # The probe's own RESIZE has run: RESIZE goes to stacking.
    camera.board.write_memory(camera.symbols['focus_stacking_probe'] & ~ALIAS, struct.pack('<I', PROBE_DONE), 0)
    before = counters(camera)
    photos, files = take(camera, guide, 0, 'Take a near and a far shot that are no series')
    assert counters(camera) == [a + 2 for a in before], (before, counters(camera))
    assert not effects_tag(files[-1]) & SERIES
    with guide.step('Run RESIZE on the far shot: it is resized as stock does'):
        result = resize(camera, photos[-1], 0)
    assert status(camera, 0) == NO_SERIES, status(camera, 0)
    assert Image.open(io.BytesIO(camera.card_file(result['path']))).width < WIDTH   # stock RESIZE's own copy
