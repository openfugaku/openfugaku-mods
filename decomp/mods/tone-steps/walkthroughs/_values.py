"""Shared reads of the tone extensions' live state."""
import struct

from tools.walkthroughs.stock_settings import value as stock_value

FIELDS = ('rec_hight_light', 'rec_shadow', 'color')   # ui_input_settings stock fields
NAMES = ('highlight', 'shadow', 'color')
COLOR_VALUES = {4: -2, 5: -1, 0: 0, 3: 1, 2: 2}


def selected(camera, axis):
    """The exact value in effect: the extension when one is chosen, else stock."""
    key = camera.word(camera.symbols['tone_steps_live_keys'] + 4 * axis)
    added = (1.5, .5, -.5, -1.5, 2.5, 3, 3.5, 4) if axis < 2 else (4, 3, -3, -4)
    if 6 <= key < 6 + len(added):
        return added[key - 6]
    # The stock input block's field offsets differ between bodies, so read the
    # value by X70 struct name through the per-body layout.
    raw = stock_value(camera, FIELDS[axis])
    return 2 - raw if axis < 2 else COLOR_VALUES[raw]


def latched(camera):
    """The latch the processing engine reads, in half units (COLOR whole)."""
    return struct.unpack('<3i', bytes(camera.board.read_memory(camera.symbols['tone_steps_pass'], 12, 0)))


def expected_latch(highlight, shadow, color):
    return (int(highlight * 2), int(shadow * 2), int(color) if abs(color) > 2 else 0)


def diagnostics(camera):
    """Everything the latch depends on, for assertion messages."""
    return dict(keys=[camera.word(camera.symbols['tone_steps_live_keys'] + 4 * i) for i in range(3)],
                inputs=[stock_value(camera, f) for f in FIELDS], latch=latched(camera))
