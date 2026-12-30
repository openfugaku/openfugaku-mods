"""Fit the X-T20's live neutral curves and the matching 17³ residual."""

import struct
from zlib import crc32

import numpy as np

from . import prepare_model as model
from .add_live_fit import HEADER, NODES


BASE = struct.Struct("<9h84H2x")


def decode_input(kind, code):
    if kind == "F-LOG":
        return model.decode_flog(code)
    if kind == "LOG C3":
        knee = 5.367655 * .010591 + .092809
        return np.where(code <= knee, (code - .092809) / 5.367655,
                        (10 ** ((code - .385537) / .247190) - .052272) / 5.555556)
    if kind == "REC.709":
        return np.where(code < 4.5 * .018, code / 4.5, ((code + .099) / 1.099) ** (1 / .45))
    raise ValueError(f"unsupported input transfer {kind!r}")


def neutral_scene(address_model, addresses):
    # Invert the effective address, including the DR400 gain. Sampling a
    # linear ramp in each calibrated domain also captures the gain fade.
    scene = np.linspace(0, 1, 4 * model.NATIVE_CODES)[:, None] * address_model.clip
    codes = address_model.neutral_address(scene)
    result = []
    for channel in range(3):
        levels, first = np.unique(codes[:, channel], return_index=True)
        result.append(np.interp(addresses[..., channel], levels, scene[first, channel]))
    return np.stack(result, axis=-1)


def scene_from_address(address_model, addresses):
    if address_model.inverse is None:
        return neutral_scene(address_model, addresses)
    return address_model.inverse(np.clip(addresses, 0, model.NATIVE_CODES - 1))


def sensor_scene(address_model, samples):
    """Addresses of the sample scenes, and the scenes those addresses stand for.

    Many RGB samples are no colours the sensor can record. Where the model
    has a table for the channel interaction, its inverse replaces them with
    the scene that reaches the same address.
    """
    address = address_model.address(samples)
    if address_model.inverse is None:
        return address, np.clip(samples, 0, address_model.clip)
    return address, scene_from_address(address_model, address)


def residual_nodes(address_model, look, matrix, points):
    design = address_model.gamut if look.kind == "F-LOG" else model.IDENTITY
    grid = model.grid(model.KNOTS)
    inverse = np.linalg.inv(matrix / 1024).T
    addresses, out_of_range = [], []
    for channel, curve in enumerate(points):
        levels, first, count = np.unique(model.curve_table(curve), return_index=True,
                                         return_counts=True)
        code = grid[:, channel] * model.MAX_Y
        addresses.append(np.interp(code, levels, first + (count - 1) / 2))
        out_of_range.append(code >= levels[-1])

    # Inside the reachable range, invert the quantized curves to compensate
    # for their fit error. The analytic shaper continues above the endpoint
    # and supplies interpolation anchors the hardware base cannot reach.
    # A model of the channel interaction stays at the endpoint instead: the
    # other channels still need its correction there.
    mixed = np.stack(addresses, axis=1)
    scene = scene_from_address(address_model, mixed @ inverse)
    if address_model.inverse is None:
        analytic_scene = np.maximum(decode_input(look.kind, look.unshape(grid)), 0) @ inverse
        scene = np.where(np.any(out_of_range, axis=0)[:, None], analytic_scene, scene)
    return model.pack_residual(look.apply(look.coordinates(scene, design)), grid)


def fit(address_model, look, matrix):
    addresses = np.broadcast_to(np.arange(model.NATIVE_CODES)[:, None],
                               (model.NATIVE_CODES, 3))
    rays = neutral_scene(address_model, addresses).T
    neutral = np.broadcast_to(rays[..., None], (*rays.shape, 3))
    mixed = model.mix_address(address_model.neutral_address(neutral), matrix)
    shaped = look.shaped(look.coordinates(np.clip(neutral, 0, address_model.clip), matrix))
    channels = np.arange(3)
    points = np.stack([
        model.fit_curve(weights, target) for weights, target in zip(
            model.BASIS[mixed[channels, :, channels]], shaped[channels, :, channels], strict=True)
    ])
    return points, residual_nodes(address_model, look, matrix, points)


def encode(recipe, matrix, points, nodes):
    body = BASE.pack(*matrix.ravel().tolist(), *points.ravel().tolist()) + nodes.tobytes()
    return HEADER.pack(b"LVN1", crc32(recipe), crc32(body), NODES) + body
