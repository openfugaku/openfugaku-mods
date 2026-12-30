"""Generate eight display looks on a 33³ LogC3 EI800 input cube."""
from pathlib import Path
import numpy as np

DESCRIPTIONS = {
    "Teal-orange": "Teal shadows below display luma 0.62, warm upper mids, with an orange-hue skin mask preserving the source.",
    "Selective red": "Preserve chromatic reds within 18° of red, feather to a monochrome image by 46°.",
    "Green rotation": "Rotate hues around green up to 55° toward yellow-green, feathering the effect outside that band.",
    "Bleach bypass": "Increase contrast around mid-grey and reduce saturation progressively with brightness.",
    "Cross-process": "Apply three different S curves and cross-channel terms that twist hue with tone and colour.",
    "Split toning": "Add blue to shadows and amber to highlights, with a near-neutral midtone transition.",
    "Red-filter B&W": "Convert linear RGB to monochrome with 0.82/0.15/0.03 weights, followed by contrast.",
    "Low-chroma boost": "Boost weak but nonzero chroma up to about threefold, returning to unity at high chroma.",
}
LUMA = np.array([.2126, .7152, .0722])


def smooth(lo, hi, x):
    x = np.clip((x - lo) / (hi - lo), 0, 1)
    return x * x * (3 - 2 * x)


def rec709(x):
    return np.where(x < .018, 4.5 * x, 1.099 * np.maximum(x, 0) ** .45 - .099).clip(0, 1)


def generate(directory, edge=33):
    directory.mkdir(exist_ok=True)
    b, g, r = np.meshgrid(*[np.linspace(0, 1, edge)] * 3, indexing="ij")
    log = np.stack((r, g, b), axis=-1).reshape(-1, 3)
    linear = np.maximum(0, np.where(log > .1496582,
        (10 ** ((log - .385537) / .247190) - .052272) / 5.555556,
        (log - .092809) / 5.367655))
    rgb = rec709(linear)
    r, g, b = rgb.T
    y = (rgb @ LUMA)[:, None]
    chroma = np.ptp(rgb, axis=1)
    # Opponent hue has R/G/B at 0/120/240 degrees.
    hue = np.degrees(np.arctan2(np.sqrt(3) * (g - b), 2 * r - g - b))
    chromatic = smooth(.015, .14, chroma)

    def band(center, inner, outer):
        distance = np.abs((hue - center + 180) % 360 - 180)
        return chromatic * (1 - smooth(inner, outer, distance))

    def contrast(x, midpoint, steepness):
        return .5 + .5 * np.tanh((x - midpoint) * steepness)

    skin = band(34, 17, 47)[:, None]
    shadows = (1 - smooth(.03, .62, y)) * smooth(0, .13, y)
    upper = smooth(.25, .75, y) * (1 - smooth(.83, 1, y))
    green = band(120, 27, 62)
    angle = np.deg2rad(-55 * green)
    centered = rgb - rgb.mean(axis=1, keepdims=True)
    rotated = (centered * np.cos(angle[:, None]) +
               np.cross(np.full(3, 1/np.sqrt(3)), centered) * np.sin(angle[:, None]))
    rotated += y - (rotated @ LUMA)[:, None]
    warm = np.array([.17, .032, -.15])
    cool = np.array([-.12, -.014, .19])
    scale = 1 + 2.2 * smooth(0, .065, chroma) * (1 - smooth(.14, .48, chroma))
    mono = rec709(linear @ [.82, .15, .03])[:, None]
    looks = {
        "Teal-orange": rgb + (1 - skin) * (shadows * [-.18, .07, .19] + upper * warm),
        "Selective red": y + (rgb - y) * band(0, 18, 46)[:, None],
        "Green rotation": rotated,
        "Bleach bypass": contrast(y, .47, 3.8) + (rgb - y) * (.93 - .84 * smooth(.18, .82, y)),
        "Cross-process": contrast(rgb, [.42, .53, .59], [3.7, 2.4, 4.4])
                         + np.stack((.25 * (g - b), -.22 * (r - b), .24 * (r - g)), axis=1),
        "Split toning": rgb + 1.35 * (shadows * cool + upper * warm),
        "Red-filter B&W": np.broadcast_to(contrast(mono, .48, 3.15), rgb.shape),
        "Low-chroma boost": y + (rgb - y) * scale[:, None],
    }
    for name, result in looks.items():
        path = directory / (name.lower().replace(" ", "-") + ".cube")
        with path.open("w") as stream:
            stream.write(f'TITLE "{name}"\n# LogC3 EI800 input; Rec.709 display RGB output\n'
                         f'# {DESCRIPTIONS[name]}\nLUT_3D_SIZE {edge}\nDOMAIN_MIN 0 0 0\nDOMAIN_MAX 1 1 1\n')
            np.savetxt(stream, np.clip(result, 0, 1), fmt="%.9f")
        yield name, "LogC3", path
