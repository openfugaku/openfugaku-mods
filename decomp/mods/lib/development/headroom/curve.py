"""The headroom view's display curve, independent of firmware and register encoding.

Adapters supply their native Bezier segment widths in input samples. The
returned control points use a 14-bit output, shared by the ARM32 film stages.
White and log strength are provisional model inputs, not sensor calibration.
"""
import math


def log_curve(widths, *, white, strength, input_extent=4096):
    """Return monotone cubic Bezier controls, including the first endpoint."""
    widths = tuple(widths)
    if (not widths or any(not isinstance(w, int) or w <= 0 for w in widths)
            or sum(widths) != input_extent
            or not math.isfinite(white) or not 0 < white < input_extent
            or not math.isfinite(strength) or strength <= 0):
        raise ValueError('Invalid headroom curve geometry or parameters')
    scale = 16383 / math.log1p(strength)

    def value(x):
        return scale * math.log1p(strength * min(x / white, 1))

    def slope(x):
        return scale * strength / (white + strength * x) if x < white else 0

    points, start = [0], 0
    for width in widths:
        end = start + width
        a, d = value(start), value(end)
        b = min(d, a + slope(start) * width / 3)
        c = max(b, d - slope(end) * width / 3)
        points.extend(round(v) for v in (b, c, d))
        start = end
    return points
