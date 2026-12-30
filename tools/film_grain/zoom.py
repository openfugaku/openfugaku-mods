"""GRAIN EFFECT at 35 and 50 mm against 28 mm, on the host (no firmware, no emulator).

At 35 and 50 mm the encoder keeps a centered 3920 x 2612 or 2744 x 1828 window of the plane and scales it up to
4896 x 3264 after the grain (film-grain/grain.c), so lib/grain filters the zoomed template finer
(the zoomed kernels in grain.c). This runs the maintained C engine (host.Engine, bit-exact with the firmware's C) on a flat
plane, scales the window up nearest-neighbor as the emulator's warp does (Q12 centered nearest), and compares the
grain with 28 mm's: sd, half-width of the horizontal autocorrelation (film-grain/walkthroughs/zoom.py), axial and
diagonal lags 1 to 3, and the radial power spectrum. No JPEG: the camera's FINE tables are all ones.

    python -m tools.film_grain.zoom            # the table for the zoomed kernels
    python -m tools.film_grain.zoom --fit      # fit those kernels and print the rows to paste into grain.c
"""
import json
import re
import sys

import numpy as np

from .statistics import ENGINE_SIZES, STRENGTHS

ZOOM = {'28mm': 0, '35mm': 3279, '50mm': 2295}
SCALE = {'28mm': 1., '35mm': 4896 / 3920, '50mm': 4896 / 2744}
LAGS = {'h1': (1, 0), 'v1': (0, 1), 'd1': (1, 1), 'a1': (1, -1), 'h2': (2, 0), 'v2': (0, 2), 'h3': (3, 0), 'v3': (0, 3)}
SPECTRUM_BINS = 10
LEVEL = 138                     # the zoom guide's flat gray (luma level 8)
SEEDS = (1234, 9, 37, 71)


def settings():
    """(GRAININESS, SIZE label) -> (engine strength in Q4 luma sd, engine size)."""
    return {(graininess, label): (STRENGTHS[graininess][label], ENGINE_SIZES[label])
            for graininess in ('WEAK', 'STRONG') for label in ENGINE_SIZES}


def large_taps():
    """Each distinct LARGE taps and gain a target lists for 28 mm (grain_large_taps): (GRAININESS, taps) -> the
    firmwares that list it. The zoomed LARGE rows are shared, so they must match every one of them."""
    from .host import ROOT
    found = {}
    for path in sorted((ROOT / 'decomp/mods/targets').glob('*.json')):
        listed = json.loads(path.read_text()).get('grain_large_taps')
        if listed:
            for graininess, taps in (('STRONG', listed[:4]), ('WEAK', listed[4:])):
                found.setdefault((graininess, tuple(taps)), []).append(path.stem)
    return found


def cases():
    """(GRAININESS, SIZE label, firmwares) -> (engine strength, engine size, LARGE's taps or None)."""
    rows = {(graininess, 'SMALL', 'every body'): (*settings()[graininess, 'SMALL'], None)
            for graininess in ('WEAK', 'STRONG')}
    for (graininess, taps), firmwares in large_taps().items():
        rows[graininess, 'LARGE', '+'.join(firmwares)] = (*settings()[graininess, 'LARGE'], taps)
    return rows


def grain(engine, strength, size, focal, seed, out=1024, level=LEVEL, first=1200):
    """The saved picture's grain, out x out pixels: a flat plane grained at the focal length's zoom, then its window
    scaled up nearest-neighbor."""
    s = SCALE[focal]
    n = int(np.ceil(out / s)) + 4
    n += n % 2
    width = (n + 31) // 32 * 32
    packed = np.full((n, width * 2), 128, np.uint8)
    packed.reshape(n, width // 2, 4)[:, :, :2] = level
    packed = engine.apply(packed, width, strength, size, seed=seed, first=first, zoom=ZOOM[focal])
    luma = packed.reshape(n, width // 2, 4)[:, :, :2].reshape(n, width)[:, :n].astype(float) - level
    index = np.floor((np.arange(out) + .5) / s).astype(int)
    return luma[np.ix_(index, index)]


def half_width(field):
    """Lag (pixels) where the horizontal autocorrelation falls to 0.5, as the zoom guide measures it."""
    c = field - field.mean()
    f = np.fft.fft2(c)
    line = np.real(np.fft.ifft2(f * np.conj(f)))[0, :32]
    line = line / line[0]
    i = next(i for i in range(1, 32) if line[i] < .5)
    return float(i - 1 + (line[i - 1] - .5) / (line[i - 1] - line[i]))


def statistics(field):
    """sd, half-width, lags (normalized autocorrelation) and the radial power spectrum's shares (10 bins to 0.5)."""
    c = field - field.mean()
    power = np.abs(np.fft.fft2(c)) ** 2
    acf = np.real(np.fft.ifft2(power))
    acf /= acf[0, 0]
    h, w = c.shape
    radius = np.hypot(np.fft.fftfreq(h)[:, None], np.fft.fftfreq(w)[None, :])
    bins = np.minimum((radius / .5 * SPECTRUM_BINS).astype(int), SPECTRUM_BINS)
    spectrum = (np.bincount(bins.ravel(), power.ravel(), SPECTRUM_BINS + 1) /
                np.bincount(bins.ravel(), None, SPECTRUM_BINS + 1))[:SPECTRUM_BINS]
    return dict(sd=float(c.std()), half_width=half_width(field),
                **{k: float(acf[dy % h, dx % w]) for k, (dx, dy) in LAGS.items()},
                spectrum=spectrum / spectrum.sum())


def measure(engine, strength, size, focal, seeds=SEEDS, out=1024, level=LEVEL):
    found = [statistics(grain(engine, strength, size, focal, seed, out, level)) for seed in seeds]
    return {k: np.mean([f[k] for f in found], axis=0) for k in found[0]}


def compare(zoomed, base):
    """Ratios and differences of a zoomed measurement against 28 mm's."""
    return dict(sd=float(zoomed['sd'] / base['sd']), half_width=float(zoomed['half_width'] / base['half_width']),
                spectrum=float(np.abs(zoomed['spectrum'] - base['spectrum']).sum()),
                **{k: float(zoomed[k] - base[k]) for k in LAGS})


def table(engine, level=LEVEL):
    rows = {}
    for (graininess, size_label, firmwares), (strength, size, taps) in cases().items():
        if taps:
            engine.large_taps(taps)
        base = measure(engine, strength, size, '28mm', level=level)
        for focal in ('35mm', '50mm'):
            measured = measure(engine, strength, size, focal, level=level)
            rows[graininess, size_label, focal, firmwares] = compare(measured, base)
    return rows


def loss(row):
    return (2 * abs(row['half_width'] - 1) + abs(row['sd'] - 1) + 2 * row['spectrum'] +
            sum(abs(row[k]) for k in LAGS))


# The zoomed rows of exr2/grain.c (bands 1 and 2): the band 0 row, then two rows. LARGE reads `kernels`; SMALL reads
# `small_store`, whose row and column taps the fit keeps equal.
ZOOMED_KERNELS = re.compile(r'(\n +\{\{0, 0, 0\}, \{128, -?\d+, -?\d+\}[^\n]*\n)((?: +\{[^\n]*\n){2})')
ZOOMED_SMALL = re.compile(r'(small_store\[3\]\[2\]\[3\] = \{\n[^\n]*\n)((?: +\{[^\n]*\n){2})')


def zoomed_rows(kernels):
    """The two zoomed kernel rows from kernels[focal, size], the probe's third size as LARGE."""
    rows = []
    for focal in ('35mm', '50mm'):
        small, large = (('{%d, %d, %d}' % kernels[focal, size]) for size in (1, 2))
        rows.append(f'    {{{{0, 0, 0}}, {small}, {large}, {large}}},\n')
    return ''.join(rows)


def kernel_source(kernels):
    """exr2/grain.c with the zoomed kernels from kernels[focal, size]."""
    from .host import ROOT
    text = (ROOT / 'decomp/mods/lib/grain/exr2/grain.c').read_text()
    replaced, count = ZOOMED_KERNELS.subn(lambda m: m[1] + zoomed_rows(kernels), text)
    small = ''.join('    {%s, %s},\n' % (('{%d, %d, %d}' % kernels[focal, 1],) * 2) for focal in ('35mm', '50mm'))
    replaced, small_count = ZOOMED_SMALL.subn(lambda m: m[1] + small, replaced)
    assert (count, small_count) == (1, 1)
    return replaced


def fit(seeds=SEEDS[:2], out=512):
    """Kernels (center 64, axial, outer) for every zoomed focal length and size: a grid in steps of 8, then
    coordinate descent. Each compile carries one candidate per (focal, size). SMALL at strength 256 (STRONG), the
    least quantized; LARGE at each strength, summed over every body's 28 mm taps."""
    from itertools import product
    from .host import Engine
    combos = [(focal, size) for focal in ('35mm', '50mm') for size in (1, 2)]
    looks = {1: [(256, None)], 2: [(strength, taps) for strength, size, taps in cases().values() if size == 2]}

    def look(engine, size, focal, strength, taps):
        if taps:
            engine.large_taps(taps)
        return measure(engine, strength, size, focal, seeds, out)
    current = Engine()
    base = {size: [look(current, size, '28mm', *case) for case in looks[size]] for size in (1, 2)}

    def evaluate(kernels):
        e = Engine(source=kernel_source(kernels))
        return {(focal, size): sum(loss(compare(look(e, size, focal, *case), reference))
                                   for case, reference in zip(looks[size], base[size])) for focal, size in combos}

    best, score = {}, dict.fromkeys(combos, float('inf'))

    def offer(trial):
        found = evaluate(trial)
        better = [c for c in combos if found[c] < score[c] - 1e-4]
        for c in better:
            best[c], score[c] = trial[c], found[c]
        return bool(better)

    for k1, k2 in product(range(-32, 49, 8), range(-16, 25, 8)):
        offer(dict.fromkeys(combos, (64, k1, k2)))
    for step in (4, 2, 1):
        while any([offer({c: tuple(v + sign * step if i == tap else v for i, v in enumerate(best[c])) for c in combos})
                   for tap in (1, 2) for sign in (1, -1)]):
            pass
        print(step, best, {c: round(v, 3) for c, v in score.items()}, file=sys.stderr)
    return best


if __name__ == '__main__':
    from .host import Engine
    if '--fit' in sys.argv:
        print(zoomed_rows(fit()), end='')
        sys.exit()
    for key, row in table(Engine()).items():
        print(' '.join(key), ' '.join(f'{k} {v:+.3f}' if k in LAGS else f'{k} {v:.3f}' for k, v in row.items()))
