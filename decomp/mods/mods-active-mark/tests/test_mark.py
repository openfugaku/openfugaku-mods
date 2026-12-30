"""The mark is the script F of the FujiMod wordmark; no camera access."""
from pathlib import Path
import re

from PIL import Image

DIRECTORY = Path(__file__).resolve().parents[1]
BRAND = DIRECTORY.parent / "fujimod/assets/brand.png"
# The wordmark is drawn at two picture pixels to the cell. The F is its first
# letter: the cells that touch, edge or corner, from the left end of its top bar.
CELL, WIDTH, HEIGHT, START = 2, 13, 11, (4, 0)


def mark_rows():
    source = (DIRECTORY / "mark.c").read_text()
    body = re.search(r"mark_rows\[\] = \{(.*?)\};", source, re.S).group(1)
    return [int(value, 16) for value in re.findall(r"0x[0-9a-f]+", body)]


def wordmark_rows():
    alpha = Image.open(BRAND).convert("RGBA").getchannel("A")

    def inked(x, y):
        if not (0 <= x < alpha.width // CELL and 0 <= y < alpha.height // CELL):
            return False
        cell = {alpha.getpixel((x * CELL + dx, y * CELL + dy)) for dx in range(CELL) for dy in range(CELL)}
        assert len(cell) == 1, f"cell {x},{y} is not one flat cell"
        return bool(cell.pop())

    letter, pending = set(), [START]
    while pending:
        x, y = pending.pop()
        if (x, y) in letter or not inked(x, y):
            continue
        letter.add((x, y))
        pending.extend((x + dx, y + dy) for dx in (-1, 0, 1) for dy in (-1, 0, 1))
    assert max(x for x, _ in letter) == WIDTH - 1 and max(y for _, y in letter) == HEIGHT - 1
    return [sum(1 << (WIDTH - 1 - x) for x, row in letter if row == y) for y in range(HEIGHT)]


def test_mark_is_the_wordmarks_first_letter():
    assert mark_rows() == wordmark_rows()
