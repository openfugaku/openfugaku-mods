"""law.py's luma drop for a patch, from the stored Y, Cb, Cr the OFF
photograph saved for it. The film renders a scene color, not its sRGB value,
so which patches deepen is read from the rendered color; and the law is
applied to each pixel pair, as the pass applies it: near the edge of a hue
row the law is steep, and a patch whose chroma varies by a few levels across
it drops by the mean of its pairs' drops, not by the drop of its mean."""
import numpy as np

from decomp.mods.lib.color_chrome import law


def pairs(block):
    """A stored Y, Cb, Cr block as the pass's 4:2:2 pairs: Y0, Y1 and the
    pair's mean Cb and Cr."""
    block = np.rint(np.asarray(block, np.float64)).astype(np.int32)
    block = block[:, :block.shape[1] // 2 * 2]
    out = np.empty((block.shape[0], block.shape[1] // 2, 4), np.uint8)
    out[..., 0], out[..., 1] = block[:, 0::2, 0], block[:, 1::2, 0]
    out[..., 2] = (block[:, 0::2, 1] + block[:, 1::2, 1] + 1) // 2
    out[..., 3] = (block[:, 0::2, 2] + block[:, 1::2, 2] + 1) // 2
    return out


def predicted(blocks, effect, blue, reala=False):
    """Each patch's mean luma drop under COLOR CHROME `effect` and FX BLUE
    `blue`, from its stored OFF block."""
    tables = law.tables(law.config(law.load(), effect, blue, reala))
    out = {}
    for name, block in blocks.items():
        before = pairs(block)
        after = law.apply(before, *tables)
        out[name] = round(float(before[..., :2].mean() - after[..., :2].astype(np.float64).mean()), 3)
    return out
