"""Labeled contact sheets and ink indexes for firmware artwork; host only.

Each cell holds one resource with its label printed in a strip *inside the
same cell, above the art*, so a label can never be read against the
neighboring row. Used by `tools/gvff.py sheet` and `tools/fdl.py sheet`.
"""
from pathlib import Path


def ink_box(image, threshold=128):
    """(x0, y0, x1, y1) of pixels darker than threshold on white, or None."""
    import numpy as np
    pixels = np.asarray(image.convert('L')) < threshold
    ys, xs = np.nonzero(pixels)
    if not len(ys):
        return None
    return int(xs.min()), int(ys.min()), int(xs.max()), int(ys.max())


def write(items, out, columns=12, cell=96, title=''):
    """items: (label, PIL image or None, index row dict). Writes sheet-NN.png
    pages and index.tsv into out; returns the page paths."""
    from PIL import Image, ImageDraw
    out = Path(out)
    out.mkdir(parents=True, exist_ok=True)
    strip, per_page = 14, columns * 10
    pages = []
    rows = []
    for start in range(0, len(items), per_page):
        page = items[start:start + per_page]
        lines = (len(page) + columns - 1) // columns
        sheet = Image.new('RGB', (columns * cell, lines * (cell + strip)), (70, 70, 70))
        draw = ImageDraw.Draw(sheet)
        for i, (label, image, row) in enumerate(page):
            x, y = (i % columns) * cell, (i // columns) * (cell + strip)
            draw.rectangle((x + 1, y + 1, x + cell - 2, y + strip - 1), fill=(20, 20, 20))
            draw.text((x + 3, y + 1), label, fill=(255, 230, 90))
            if image is None:
                draw.text((x + 6, y + strip + 30), 'ERR', fill=(255, 90, 90))
            else:
                image = image.convert('RGB')
                image.thumbnail((cell - 4, cell - 4))
                sheet.paste(image, (x + 2, y + strip + 2))
            rows.append(row)
        path = out / f'sheet-{start // per_page:02d}.png'
        sheet.save(path)
        pages.append(path)
    if rows:
        keys = list(rows[0])
        lines = ['\t'.join(keys)] + ['\t'.join(str(r.get(k, '')) for k in keys) for r in rows]
        (out / 'index.tsv').write_text((f'# {title}\n' if title else '') + '\n'.join(lines) + '\n')
    return pages
