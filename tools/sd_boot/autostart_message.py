"""The SD autostart installer's message as the LCD shows it: read from the presented frames, against the flash writes.

The text is read with the glyphs of the mod's own source (`decomp/mods/sd-autostart/sd_autostart_message.c`), so a frame
counts only when the message is on the screen; the installer's variables say what should be there, not what is."""
from __future__ import annotations

import re
from functools import cache
from pathlib import Path

import numpy as np

SOURCE = Path(__file__).resolve().parents[2] / 'decomp/mods/sd-autostart/sd_autostart_message.c'
COLUMNS, CELL_WIDTH, CELL_HEIGHT = 26, 6, 7     # BAND_COLUMNS, CELL_W and CELL_H there
BAND_WIDTH, BAND_HEIGHT = COLUMNS * CELL_WIDTH + 4, 2 * CELL_HEIGHT + 7
TWO_LINES, ONE_LINE = (2, 12), (7,)             # the lines' first rows in the band
BLOCK = 0x20000


@cache
def glyphs():
    """{seven rows of five pixels: character}."""
    found = re.findall(r"\{'(.)', \{([^}]*)\}\}", SOURCE.read_text())
    return {tuple(int(row, 16) for row in rows.split(',')): character for character, rows in found} | {(0,) * 7: ' '}


def _line(ink):
    """The centered text of one line of band pixels (7 rows), None when any of its ink is not a glyph's."""
    for count in range(COLUMNS, 0, -1):
        left = (BAND_WIDTH - count * CELL_WIDTH) // 2
        cells = ink[:, left:left + count * CELL_WIDTH].reshape(CELL_HEIGHT, count, CELL_WIDTH)
        if cells[:, :, 5].any() or ink.sum() != cells.sum():
            continue
        text = [glyphs().get(tuple(int(row @ (16, 8, 4, 2, 1)) for row in cells[:, at, :5].astype(int)))
                for at in range(count)]
        if None not in text and text[0] != ' ' and text[-1] != ' ':
            return ''.join(text)
    return None


def read(width, height, rgba):
    """The message's one or two lines in a frame, None when the frame does not show it."""
    scale = min(3, max(1, width // 300))
    left, top = (width - BAND_WIDTH * scale) // 2, (height - BAND_HEIGHT * scale) // 2
    pixels = np.frombuffer(bytes(rgba), np.uint8).reshape(height, width, 4)
    band = pixels[top:top + BAND_HEIGHT * scale:scale, left:left + BAND_WIDTH * scale:scale, :3]
    dark, ink = (band < 64).all(axis=2), (band > 192).all(axis=2)
    if not (dark | ink).all():
        return None
    for rows in (TWO_LINES, ONE_LINE):
        lines = [_line(ink[row:row + CELL_HEIGHT]) for row in rows]
        if None not in lines and ink.sum() == sum(ink[row:row + CELL_HEIGHT].sum() for row in rows):
            return lines
    return None


def _block0(board):
    """Flash block 0, None while the chip is in the middle of a program or erase: the board refuses to give it then."""
    try:
        return bytes(board.nor_medium()[:BLOCK])
    except RuntimeError as error:
        if 'pending' not in str(error):
            raise
        return None


class Watch:
    """Looks at the LCD and at flash block 0 after every slice of `autostart_gates.run_until` and `run_for`.

    `shown` lists each new text with the instruction count of the slice that presented it (None: the frame has no
    message). `during_writes` holds the texts from the slice before the first flash change to the last change: the frame
    of a slice whose flash changed too is not known to be the earlier one."""

    def __init__(self, board, image):
        self.lines, self.block = None, bytes(image[:BLOCK])
        self.shown, self.during_writes, self.pending = [], [], []
        self.first_write = self.last_write = None
        board.after_slice = self

    def __call__(self, board):
        if self.first_write is None:
            self.pending = [self.lines]
        for frame in board.scanout_frames():
            lines = read(frame['width'], frame['height'], frame['rgba'])
            if lines != self.lines:
                self.lines = lines
                self.shown.append(dict(lines=lines, instructions=board.instructions))
                self.pending.append(lines)
        block = _block0(board)
        if block != self.block:
            self.block, self.last_write = block, board.instructions
            self.first_write = self.first_write or board.instructions
            self.during_writes += self.pending
            self.pending = []
        board.native.request_scanouts()         # a presented frame is captured only when asked for

    def result(self, working, outcome):
        """Whether `working` (None: a change that writes nothing) was up through every write, then `outcome` came and
        went, with the evidence."""
        texts = [row['lines'] for row in self.shown]
        after = texts[texts.index(working) + 1:] if working in texts else []
        return dict(passed=self.during_writes == ([] if working is None else [working]) and self.lines is None
                    and (after[:2] if working else texts[-2:]) == [outcome, None],
                    shown=self.shown, during_writes=self.during_writes, first_write=self.first_write,
                    last_write=self.last_write)
