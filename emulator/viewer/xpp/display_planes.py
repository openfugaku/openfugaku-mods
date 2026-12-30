"""The display output's video plane and OSD windows, read apart from guest RAM.

`XppCamera.capture` returns the picture the output composed. A guide that checks a
crop mask, a guideline or the video scaler needs the planes themselves: a dark scene
pixel is not a mask. The register words are the ones `fujimod_framebuffer_xpp` decodes;
VIDEO_ORIGIN, VIDEO_STEP and VIDEO_PHASE are the scaler words the X-T20 2.11 commits at
0xca5b58 (decomp/mods/desqueeze/xpp/README.md). Nothing here advances the camera.
"""
import json
from types import SimpleNamespace

import numpy as np

from emulator.display import render_rgb

CONTROL, VIDEO_ENABLE, OSD_ENABLE = 0x000, 1 << 0, 1 << 2
VIDEO_FORMAT, PACKED_422 = 0x010, 0x333
OUTPUT_SIZE, VIDEO_ORIGIN, VIDEO_SIZE, VIDEO_BUFFER = 0x014, 0x028, 0x02c, 0x030
WINDOW_ENABLE, WINDOW_ORIGIN, WINDOW_SIZE, WINDOW_BUFFER, ROW_SKIP = 0x20c, 0x210, 0x220, 0x230, 0x320
VIDEO_STEP, VIDEO_PHASE, VIDEO_SOURCE_ORIGIN = 0x330, 0x334, 0x338
UNITY = 4096


def output_words(board, output):
    """The retained register words of display output `output`, by offset."""
    states = json.loads(board.native.device_states('xpp-display-output'))
    if len(states) <= output:
        raise RuntimeError(f'The board has no display output {output}')
    return {int(offset): value for offset, value in dict(states[output]['words']).items()}


def _extent(word, name):
    if word & 0xf000f000:
        raise ValueError(f'Unresolved {name} size {word:#x}')
    return (word >> 16) + 1, (word & 0xfff) + 1


def _scaled(size, step, phase):
    remaining = (size - 1) * UNITY - phase * 16
    if not step or remaining < 0:
        raise ValueError('Unresolved video Q12 scale')
    return remaining // step + 1


def video_plane(board, words, *, pixels=True):
    """The programmed video plane as the shared main-image reader reports it, or None while off."""
    size, source = words.get(VIDEO_SIZE, 0), words.get(VIDEO_BUFFER, 0)
    if not words.get(CONTROL, 0) & VIDEO_ENABLE or not (size and source):
        return None
    if words.get(VIDEO_FORMAT, 0) != PACKED_422 or words.get(VIDEO_SOURCE_ORIGIN, 0):
        raise ValueError('Unresolved video plane format or source origin')
    width, height = _extent(size, 'video plane')
    canvas = _extent(words.get(OUTPUT_SIZE, 0), 'output')
    origin, step, phase = (words.get(offset, 0) for offset in (VIDEO_ORIGIN, VIDEO_STEP, VIDEO_PHASE))
    # An output whose scaler was never programmed shows the plane at unity.
    step = step or UNITY << 16 | UNITY
    window = (_scaled(width, step >> 16, phase >> 16), _scaled(height, step & 0xffff, phase & 0xffff))
    left, top = origin >> 16, origin & 0xffff
    state = dict(source=hex(source), width=width, height=height, stride=width * 2, canvas=list(canvas),
                 window_origin=[left, top], window_size=list(window),
                 source_kind='display output video plane', packing='yycbcr', matrix='bt601-limited',
                 clip_rectangle=dict(x=0, y=0, width=canvas[0], height=canvas[1]))
    rgb = None
    if pixels:
        raw = bytes(board.read_physical(source, width * height * 2))
        rgb = render_rgb(raw, width, height, packing='yycbcr', matrix='bt601-limited')
    return SimpleNamespace(rgb=rgb, state=state)


def _window_order(enable):
    """The enabled OSD windows from the bottom up; slot 0 of the window map is the top."""
    shown = [index for index in range(4) if enable >> 4 * index & 1]
    mapped = [enable >> 16 + 4 * slot & 0xf for slot in range(4)]
    if any(index > 3 for index in mapped):
        raise ValueError(f'Unresolved OSD window map {enable:#x}')
    top_down = list(dict.fromkeys(index for index in (*mapped, *range(4)) if index in shown))
    return top_down[::-1]


def osd_plane(board, words):
    """The OSD the output lays over the video, height x width x RGBA with straight alpha.

    Windows do not blend with each other: a window hides the ones below it within its extent."""
    width, height = _extent(words.get(OUTPUT_SIZE, 0), 'output')
    osd = np.zeros((height, width, 4), np.uint8)
    if not words.get(CONTROL, 0) & OSD_ENABLE:
        return osd
    for index in _window_order(words.get(WINDOW_ENABLE, 0)):
        at = 4 * index
        if words.get(WINDOW_ORIGIN + at, 0):
            raise ValueError('Unresolved OSD window origin')
        columns, rows = _extent(words.get(WINDOW_SIZE + at, 0), 'OSD window')
        rows, stride = min(rows, height), columns + words.get(ROW_SKIP + at, 0)
        raw = bytes(board.read_physical(words.get(WINDOW_BUFFER + at, 0), (stride * (rows - 1) + columns) * 4))
        padded = np.zeros(stride * rows * 4, np.uint8)
        padded[:len(raw)] = np.frombuffer(raw, np.uint8)
        # Stored alpha, blue, green, red.
        shown = min(columns, width)
        osd[:rows, :shown] = padded.reshape(rows, stride, 4)[:, :shown, ::-1]
    return osd
