"""X-T20 scene-address, tone-curve and flat-span models for LUT preparation."""

from functools import cached_property
import json
from pathlib import Path

import numpy as np


WIDTHS = (2, 2, 3, 4, 5, 5, 5, 6, 6)
NATIVE_CODES = 4096
MAX_Y = 16383
PHASES = 512
DIVISOR = PHASES ** 3
STEPS = 20
IDENTITY = np.eye(3, dtype=np.int64) * 1024
KNOTS = np.array([*range(0, 256, 16), 255], dtype=np.float32) / 255
LUMA = np.array([.299, .587, .114], np.float32)
XYZ_709 = np.array([[.4124564, .3575761, .1804375],
                    [.2126729, .7151522, .0721750],
                    [.0193339, .1191920, .9503041]])


def decode_srgb(x):
    return np.where(x <= .04045, x / 12.92, ((x + .055) / 1.055) ** 2.4)


def lab(x):
    xyz = decode_srgb(x) @ (XYZ_709 / XYZ_709.sum(axis=1)[:, None]).T.astype(np.float32)
    f = np.where(xyz > (6 / 29) ** 3, np.cbrt(xyz), xyz * (841 / 108) + 4 / 29)
    return np.stack((116 * f[..., 1] - 16, 500 * (f[..., 0] - f[..., 1]),
                     200 * (f[..., 1] - f[..., 2])), axis=-1)


def delta_e(lab1, lab2):
    """CIEDE2000, unit observer/parametric weights."""
    l1, a1, b1 = np.asarray(lab1, dtype=np.float64).T
    l2, a2, b2 = np.asarray(lab2, dtype=np.float64).T
    c_mean = (np.hypot(a1, b1) + np.hypot(a2, b2)) / 2
    g = .5 * (1 - np.sqrt(c_mean**7 / (c_mean**7 + 25**7)))
    a1, a2 = (1 + g) * a1, (1 + g) * a2
    c1, c2 = np.hypot(a1, b1), np.hypot(a2, b2)
    h1, h2 = np.arctan2(b1, a1) % (2 * np.pi), np.arctan2(b2, a2) % (2 * np.pi)
    both = (c1 * c2 != 0)
    dh = h2 - h1
    dh = np.where(both, (dh + np.pi) % (2 * np.pi) - np.pi, 0)
    dl, dc, dh = l2 - l1, c2 - c1, 2 * np.sqrt(c1 * c2) * np.sin(dh / 2)
    lm, cm = (l1 + l2) / 2, (c1 + c2) / 2
    hm = (h1 + h2) / 2
    hm = np.where(np.abs(h1 - h2) <= np.pi, hm, (hm + np.pi) % (2 * np.pi))
    hm = np.where(both, hm, h1 + h2)
    t = (1 - .17 * np.cos(hm - np.deg2rad(30)) + .24 * np.cos(2 * hm)
         + .32 * np.cos(3 * hm + np.deg2rad(6)) - .20 * np.cos(4 * hm - np.deg2rad(63)))
    sl = 1 + .015 * (lm - 50)**2 / np.sqrt(20 + (lm - 50)**2)
    sc, sh = 1 + .045 * cm, 1 + .015 * cm * t
    theta = np.deg2rad(30) * np.exp(-((np.rad2deg(hm) - 275) / 25)**2)
    rt = -2 * np.sqrt(cm**7 / (cm**7 + 25**7)) * np.sin(2 * theta)
    xl, xc, xh = dl / sl, dc / sc, dh / sh
    return np.sqrt(np.maximum(0, xl**2 + xc**2 + xh**2 + rt * xc * xh))


def ycc(rgb):
    y = np.asarray(rgb, dtype=np.float64) @ [0.299, 0.587, 0.114]
    return np.stack((y, 128 + (rgb[..., 2] - y) / 1.772,
                     128 + (rgb[..., 0] - y) / 1.402), axis=-1)


def grid(knots):
    b, g, r = np.meshgrid(knots, knots, knots, indexing="ij")
    return np.stack((r, g, b), axis=-1).reshape(-1, 3)


def round_code(value):
    return np.floor(value + .5).astype(np.int64)


def curve_basis():
    numerators = np.zeros((NATIVE_CODES, 28), dtype=np.int64)
    widths = [16 << exponent for exponent in WIDTHS]
    start = 0
    for segment, width in enumerate(widths):
        t = np.arange(width, dtype=np.int64) * PHASES // width
        u = PHASES - t
        columns = slice(3 * segment, 3 * segment + 4)
        numerators[start:start + width, columns] = np.column_stack(
            (u**3, 3 * u * u * t, 3 * u * t * t, t**3)
        )
        start += width
    assert start == NATIVE_CODES
    assert np.all(numerators.sum(axis=1) == PHASES**3)
    return numerators


def fit_curve(weights, target):
    from scipy.optimize import Bounds, LinearConstraint, minimize
    normal = weights.T @ weights / NATIVE_CODES
    rhs = weights.T @ target / NATIVE_CODES
    initial = np.maximum.accumulate(np.clip(np.linalg.lstsq(weights, target, rcond=None)[0], 0, 1))
    result = minimize(
        lambda p: 0.5 * p @ normal @ p - rhs @ p,
        initial,
        jac=lambda p: normal @ p - rhs,
        method="SLSQP",
        bounds=Bounds(0, 1),
        constraints=LinearConstraint(np.diff(np.eye(28), axis=0), 0, np.inf),
        options={"ftol": 1e-14, "maxiter": 500},
    )
    if not result.success:
        raise RuntimeError(result.message)
    coefficients = np.floor(np.clip(result.x, 0, 1) * MAX_Y + 0.5).astype(np.int64)
    assert np.all(np.diff(coefficients) >= 0)
    return coefficients


CURVE_NUMERATORS = curve_basis()
BASIS = CURVE_NUMERATORS / DIVISOR
SLOPE = np.diff(BASIS, axis=0) * (NATIVE_CODES - 1)


def training_axis():
    return np.linspace(0, 1, 17) ** 1.5


def training_tints(count, scale=1):
    rng = np.random.default_rng(20261205)
    light = rng.random((count, 1)) ** 1.7 * scale
    return light * np.exp(rng.normal(0, .24, (count, 3)))


def samples(model):
    # Equal-sized broad and correlated samples plus a neutral ramp. No scored RAF participates.
    broad = grid(training_axis()) * model.clip
    tinted = training_tints(len(broad), model.clip.min())
    neutral = np.repeat(np.linspace(0, model.clip.max(), 1024)[:, None], 3, axis=1)
    return np.clip(np.concatenate((broad, tinted, neutral)), 0, model.clip)


def project(x, initial_matrix, channels):
    x = x.copy()
    offsets = x[:6].reshape(3, 2)
    offsets[:] = np.clip(offsets, -.7, .7)
    if np.linalg.det(matrix_of(x, initial_matrix)) < .1:
        return None
    points = x[6:].reshape(channels, 28)
    points[:] = np.maximum.accumulate(np.clip(points, 0, 1), axis=1)
    return x


def matrix_of(x, initial_matrix):
    offsets = x[:6].reshape(3, 2)
    return initial_matrix + np.column_stack((offsets, -offsets.sum(axis=1)))


def smooth_rgb(x, address, initial_matrix, channels, derivative=False):
    z = address @ matrix_of(x, initial_matrix).T
    pos = np.clip(z, 0, 1) * 4095
    i = np.minimum(pos.astype(np.int32), 4094)
    d = (pos - i)[..., None]
    weights = BASIS[i] * (1 - d) + BASIS[i + 1] * d
    points = x[6:].reshape(channels, 28)
    rgb = np.einsum("nck,ck->nc", weights, np.broadcast_to(points, (3, 28)))
    if not derivative:
        return rgb
    slope = np.einsum("nck,ck->nc", SLOPE[i], np.broadcast_to(points, (3, 28)))
    slope *= (z > 0) & (z < 1)
    return rgb, weights, slope


def fit_color(address, target, matrix, start, channels):
    target_lab = lab(target)
    initial = np.r_[np.zeros(6), np.tile(start, channels)]
    if channels == 3:
        initial = np.r_[start[:6], np.tile(start[6:], channels)]
    x = initial
    damping = .001
    for _ in range(STEPS):
        rgb, weights, slope = smooth_rgb(x, address, matrix, channels, True)
        rendered_lab = lab(rgb)
        err = (rendered_lab - target_lab).reshape(-1)
        objective = float(np.mean(err ** 2))
        deriv = np.stack([(lab(rgb + perturb) - rendered_lab) / 1e-5
                          for perturb in np.eye(3) * 1e-5], axis=2)
        jac = np.zeros((len(rgb), 3, len(x)))
        for ch in range(3):
            values = slope[:, ch, None] * (address[:, :2] - address[:, 2:])
            jac[:, :, ch*2:ch*2+2] = deriv[:, :, ch, None] * values[:, None]
            k = 6 + (ch * 28 if channels == 3 else 0)
            jac[:, :, k:k+28] += deriv[:, :, ch, None] * weights[:, ch, None]
        jac = jac.reshape(-1, len(x))
        hessian = jac.T @ jac / len(err)
        direction = np.linalg.solve(hessian + damping * np.diag(np.diag(hessian) + .1),
                                    -jac.T @ err / len(err))
        for fraction in (1, .5, .25, .125, .0625):
            candidate = project(x + fraction * direction, matrix, channels)
            if candidate is None:
                continue
            delta = lab(smooth_rgb(candidate, address, matrix, channels)) - target_lab
            if np.mean(delta ** 2) < objective:
                x = candidate
                damping = max(.001, damping * .7)
                break
        else:
            damping *= 5
    qmat = round_code(matrix_of(x, matrix) * 1024)
    qmat[:, 2] = 1024 - qmat[:, :2].sum(axis=1)
    assert np.all((-4096 <= qmat) & (qmat <= 4095))
    return qmat, round_code(x[6:].reshape(channels, 28) * MAX_Y), x


class FaceTable:
    """A continuous RGB map that keeps the scale of its input.

    The input's largest channel m picks one of three faces. The node values
    are the output divided by m, trilinear over m and the other two
    channels' ratios to m (the next channels in R, G, B order). Below the
    first and above the last level the node values stay constant.
    """

    def __init__(self, data):
        self.levels = np.array(data["levels"], dtype=np.float64)
        self.nodes, self.scale = data["nodes"], data["scale"]
        self.values = np.asarray(data["values"], dtype=np.int32).reshape(
            3, self.levels.size, self.nodes, self.nodes, 3)

    def __call__(self, rgb):
        shape = np.shape(rgb)
        rgb = np.maximum(np.asarray(rgb, dtype=np.float64), 0).reshape(-1, 3)
        rows = np.arange(len(rgb))
        face = rgb.argmax(axis=1)
        largest = np.maximum(rgb[rows, face], 2.0 ** -40)
        level = np.interp(largest, self.levels, np.arange(self.levels.size))
        positions = [level] + [rgb[rows, (face + k) % 3] / largest * (self.nodes - 1) for k in (1, 2)]
        lower = [np.minimum(position.astype(np.int64), count - 2) for position, count in
                 zip(positions, (self.levels.size, self.nodes, self.nodes), strict=True)]
        total = np.zeros((len(rgb), 3))
        for corner in np.ndindex(2, 2, 2):
            weight = np.prod([np.where(bit, position - low, 1 - (position - low))
                              for bit, position, low in zip(corner, positions, lower, strict=True)], axis=0)
            level, first, second = (low + bit for low, bit in zip(lower, corner, strict=True))
            total += weight[:, None] * self.values[face, level, first, second]
        return (total * (self.scale * largest)[:, None]).reshape(shape)


class AddressModel:
    def __init__(self, base):
        data = json.loads(Path(__file__).with_name("xt20_address.json").read_text())
        calibration = data[str(base)]
        self.channels = [
            (np.asarray(channel["scene_knots"]), np.asarray(channel["address_knots_u12"]))
            for channel in calibration["channels_rgb"]
        ]
        self.clip = np.array([scene[-1] for scene, _ in self.channels])
        self.gamut = np.asarray(data["flog_scene_to_fgamut_q10"])
        self.gain = np.array(calibration.get("gain_rgb", [1, 1, 1]))
        self.anchor = np.array(calibration.get("gain_anchor_scene", [1, 1, 1]))
        # A calibration with both tables models the interaction of the channels.
        # Its channel knots then hold the response to equal scene RGB only.
        self.forward = self.inverse = None
        if "scene_to_address" in calibration:
            self.forward = FaceTable(calibration["scene_to_address"])
            self.inverse = FaceTable(calibration["address_to_scene"])

    def address(self, scene):
        if self.forward is None:
            return self.neutral_address(scene)
        return np.clip(self.forward(scene), 0, NATIVE_CODES - 1)

    def neutral_address(self, scene):
        native = np.stack([
            np.interp(scene[..., c], knots, codes)
            for c, (knots, codes) in enumerate(self.channels)
        ], axis=-1)
        weight = np.clip((self.anchor - scene) / (.5 * self.anchor), 0, 1)
        return np.clip(native * (1 + weight * (self.gain - 1)), 0, NATIVE_CODES - 1)

    def neutral_sweeps(self):
        # Each ray spans one channel's modeled native address range.
        addresses = np.arange(NATIVE_CODES)
        rays = []
        for knots, codes in self.channels:
            levels, first = np.unique(codes, return_index=True)
            rays.append(np.interp(addresses, levels, knots[first]))
        scene = np.stack(rays)
        return np.broadcast_to(scene[..., None], (3, NATIVE_CODES, 3))


def encode(kind, linear):
    if kind == "LOG C3":
        return np.where(linear > .010591, .247190 * np.log10(5.555556 * linear + .052272) + .385537,
                        5.367655 * linear + .092809)
    if kind == "F-LOG":
        return np.where(linear < .00089, 8.735631 * linear + .092864,
                        .344676 * np.log10(.555556 * linear + .009468) + .790453)
    return np.where(linear < .018, 4.5 * linear, 1.099 * linear ** .45 - .099)


def decode_flog(value):
    return np.where(value < .092864 + 8.735631 * .00089, (value - .092864) / 8.735631,
                    (10 ** ((value - .790453) / .344676) - .009468) / .555556)


def tetra(table, size, coordinates):
    position = np.clip(coordinates.astype(np.float32), 0, 1) * (size - 1)
    lower = np.minimum(position.astype(np.int64), size - 2)
    fractions = position - lower.astype(np.float32)
    order = np.argsort(-fractions, axis=-1, kind="stable")
    strides = np.array([1, size, size ** 2])
    offset = lower @ strides
    result = table[offset].copy()
    for axis in order.T:
        next_offset = offset + strides[axis]
        phase = np.take_along_axis(fractions, axis[:, None], axis=1)
        result += phase * (table[next_offset] - table[offset])
        offset = next_offset
    return np.clip(result, 0, 1)


SHAPER_WEIGHTS = {"F-LOG": (.95, .05), "LOG C3": (.95, .05), "REC.709": (.5, .5)}


class Look:
    def __init__(self, kind, table, size):
        self.kind, self.table, self.size = kind, table, size
        self.shaper_x = np.linspace(0, 1, 16385)

    def apply(self, coordinates):
        return tetra(self.table, self.size, coordinates)

    @cached_property
    def shape(self):
        # The still curves follow the look's neutral response, so the residual grid is dense where that
        # response changes. A Rec.709-input look reaches white early; a larger share of the input
        # coordinate keeps its highlight colours apart in the residual grid.
        response, coordinate = SHAPER_WEIGHTS[self.kind]
        diagonal = self.apply(np.repeat(self.shaper_x[:, None], 3, axis=1))
        return response * np.maximum.accumulate((diagonal @ LUMA).astype(float)) + coordinate * self.shaper_x

    def coordinates(self, scene, basis):
        return encode(self.kind, np.maximum(scene @ (basis / 1024).T, 0))

    def shaped(self, coordinates):
        return np.interp(coordinates, self.shaper_x, self.shape)

    def unshape(self, rgb):
        return np.interp(rgb, self.shape, self.shaper_x)


def curve_table(points):
    return (CURVE_NUMERATORS @ points + DIVISOR // 2) // DIVISOR


def mix_address(address, matrix):
    return np.clip((round_code(address) @ matrix.T + 512) // 1024, 0, NATIVE_CODES - 1)


def pack_residual(target, coordinates):
    delta = (ycc(255 * target) - ycc(255 * coordinates)).astype(np.float32)
    y, cb, cr = round_code((np.clip(delta, -128, 127).astype(float) + 128) * [4, 8, 8]).T
    return (cb | (y << 11) | (cr << 21)).astype("<u4")


def add_residual(packed, nodes, dither=False):
    """Add the residual table's change to packed Y, Cb, Cr codes of flat spans.

    Without dither this is the eight-word branch of the kernel: one lookup
    at the span's mean with nearest rounding. With dither it is the smooth
    span of a prepared still (lut3d_rgb_still_dither): the one-word lookup,
    whose 8-bit fraction a 16x16 rank pattern turns into single code steps.
    The result is then the mean over that pattern, saturation included.
    """
    y, cb, cr = packed.T - np.array([0, 128, 128])[:, None]
    red, green, blue = (192, 64, 192) if dither else (653, 75, 724)
    lookup = np.clip(np.column_stack((
        y + ((359 * cr + red) >> 8),
        y - ((183 * cr + 88 * cb + green) >> 8),
        y + ((454 * cb + blue) >> 8),
    )), 0, 255)
    lower = np.minimum(lookup // 16, 15)
    width = 16 - (lower == 15)
    phase = ((lookup - lower * 16) * 256 + width // 2) // width
    strides = np.array([1, 17, 289])
    entries = (phase << 10) | strides
    entries = np.sort(entries, axis=1)[:, ::-1]
    offset = lower @ strides
    previous = np.full(len(packed), 32)
    summed = np.tile([0, 0, 0] if dither else [64, 128, 128], (len(packed), 1))
    for i in range(4):
        fraction = entries[:, i] >> 13 if i < 3 else 0
        word = nodes[offset]
        lanes = np.column_stack(((word >> 11) & 1023, word & 2047, word >> 21))
        summed += (previous - fraction)[:, None] * lanes
        previous = fraction
        if i < 3:
            offset += entries[:, i] & 1023
    if not dither:
        return np.clip(packed + (((summed >> [7, 8, 8]) & 255) - 128), 0, 255)
    base = packed + (summed >> [7, 8, 8]) - 128
    floor = np.clip(base, 0, 255)
    return floor + (np.clip(base + 1, 0, 255) - floor) * ((summed & [127, 255, 255]) / [128, 256, 256])


def flat_span(address, matrix, points, nodes, still=False):
    """Render one pixel from each replicated 16-pixel span in the chooser.

    Equal pairs take the eight-word branch with nearest residual rounding.
    still=True renders what a prepared still shows instead: the dithered
    residual's mean, which is not rounded to output codes.
    """
    codes = mix_address(address, matrix)
    tables = [curve_table(curve) for curve in np.broadcast_to(points, (3, 28))]
    rgb = np.column_stack([table[codes[:, c]] for c, table in enumerate(tables)])
    packed = np.clip(np.rint(ycc(round_code(rgb * (255 / MAX_Y)))), 0, 255).astype(np.int64)
    dither = still and nodes is not None
    if nodes is not None:
        packed = add_residual(packed, nodes, dither)

    y, cb, cr = packed.T - np.array([0, 128, 128])[:, None]
    rgb = np.column_stack((y + 1.402 * cr,
                           y - (.299 * 1.402 * cr + .114 * 1.772 * cb) / .587,
                           y + 1.772 * cb))
    return np.clip(rgb if dither else np.rint(rgb), 0, 255) / 255
