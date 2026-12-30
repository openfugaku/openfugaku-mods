"""Synthetic X4 measurements shared by host and ARM qualification.

These are pixel-domain checks, not an ISO sensor model or camera timing.
The seeded sigma=6 luma fixture approximates noisy dark ISO-1600 material.
"""
import numpy as np
from decomp.mods.lib.halation.tests import oracle
from decomp.mods.lib.halation.tests import halation_scenes


def measure(run):
    c = oracle.Config(gain=256, reduction=4, tint=0)
    size = 512
    def pack(y):
        return halation_scenes.pack(y, np.full_like(y, 128), np.full_like(y, 128))
    result = {}
    for name, half_width in (('square', 4), ('rectangle', 32)):
        y = np.zeros((size, size), np.uint8)
        y[252:260, 256-half_width:256+half_width] = 255
        p = pack(y)
        out, t = run(p, c)
        np.testing.assert_array_equal(out, oracle.process(p, c, t, (t['add'], t['tint']))[0])
        d = halation_scenes.luma(out)-y
        # Curvature outside the emitter, including every reduction-cell join.
        outside = np.ones_like(y, bool)
        outside[248:264, 252-half_width:260+half_width] = False
        curvature = max(int(np.abs(np.diff(d, n=2, axis=a))[outside[1:-1, :] if a == 0 else outside[:, 1:-1]].max()) for a in (0, 1))
        assert curvature <= 8, (name, curvature)
        result[name] = dict(max_second_difference=curvature)
        if name == 'square':
            # Equal-radius samples around a centered compact square emitter.
            points = np.linspace(0, 2*np.pi, 64, endpoint=False)
            values = d[np.rint(255.5+24*np.sin(points)).astype(int), np.rint(255.5+24*np.cos(points)).astype(int)]
            error = float(np.ptp(values)/max(values.mean(), 1))
            assert error < 0.4, error
            result[name]['relative_angular_range_r24'] = error
    # Same luma, different chroma: source selection must suppress saturated light.
    y = np.full((size, size), 20, np.uint8); y[244:268, 244:268] = 255
    p = pack(y)
    white, t = run(p, c)
    colored = p.copy(); colored[244:268, 122:134, 3] = 240
    red, _ = run(colored, c)
    ratio = float((halation_scenes.luma(red)-y).sum()/(halation_scenes.luma(white)-y).sum())
    assert 0 < ratio < 0.8, ratio
    result['saturated_to_white_added_luma'] = ratio
    # Accumulated broad light has a hard asymptote before the selected gain.
    grid = np.full_like(y, 20)
    for yy in range(32, size, 32):
        for xx in range(32, size, 32):
            grid[yy:yy+4, xx:xx+4] = 255
    _, debug = oracle.process(pack(grid), c, t, (t['add'], t['tint']))
    assert debug['broad'].max() < 512
    result['many_sources'] = dict(max_broad_q16=int(debug['broad'].max()), bound_q16=512)
    # Added texture = noisy ON-OFF minus clean ON-OFF. Block averaging
    # isolates mottle rather than counting the intended smooth glow as noise.
    clean, _ = run(p, c)
    noisy_y = np.clip(y.astype(float)+np.random.default_rng(1600).normal(0, 6, y.shape), 0, 255).round().astype(np.uint8)
    noisy_y[244:268, 244:268] = 255
    noisy = pack(noisy_y)
    on, _ = run(noisy, c)
    residual = (halation_scenes.luma(on)-noisy_y)-(halation_scenes.luma(clean)-y)
    blocks = residual.reshape(32, 16, 32, 16).mean(axis=(1, 3))
    keep = np.ones((32, 32), bool); keep[14:18, 14:18] = False
    variance = float(blocks[keep].var())
    assert variance < 0.05, variance
    off_blocks = noisy_y.astype(float).reshape(32, 16, 32, 16).mean(axis=(1, 3))
    on_blocks = halation_scenes.luma(on).reshape(32, 16, 32, 16).mean(axis=(1, 3))
    result['noise'] = dict(added_low_frequency_variance=variance, block=16, sigma=6,
                           off_variance=float(off_blocks[keep].var()), on_variance=float(on_blocks[keep].var()),
                           on_without_clean_glow_variance=float((on_blocks-(halation_scenes.luma(clean)-y).reshape(32,16,32,16).mean(axis=(1,3)))[keep].var()))
    return result
