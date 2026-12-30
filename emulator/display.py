"""Decode modeled X70 display memory through the native implementation.

The diagnostic routine at 0x010e45d4 writes two luma samples in the low
halfword and two chroma bytes in the high halfword of each little-endian
word. ``yycbcr`` is the current interpretation of those words, not a
hardware-validated format for all X70 framebuffers. Alternative packings
and color matrices are explicit so captures can test the interpretation.
"""

from __future__ import annotations

import operator

import numpy as np


PACKINGS = ("yycbcr", "yycrcb", "yuyv", "uyvy", "rgb565")
MATRICES = ("bt601-limited", "bt601-full", "bt709-limited", "bt709-full")


def _positive_integer(value: object, name: str) -> int:
    try:
        result = operator.index(value)
    except TypeError as exc:
        raise ValueError(f"{name} must be a positive integer") from exc
    if isinstance(value, bool) or result <= 0:
        raise ValueError(f"{name} must be a positive integer")
    return result


def render_rgb(
    data: bytes | bytearray | memoryview,
    width: int,
    height: int,
    stride: int | None = None,
    packing: str = "yycbcr",
    matrix: str = "bt601-limited",
) -> np.ndarray:
    """Convert a packed two-byte-per-pixel buffer into H×W×3 uint8 RGB.

    ``stride`` is the distance between row starts in bytes. Padding at the
    end of the final row is optional, and trailing bytes are ignored.
    All four YUV formats are 4:2:2 and require an even width. RGB565 words
    are little-endian; the color matrix is unused for this packing.

    Unknown formats, matrices, dimensions, and truncated buffers raise
    ValueError instead of supplying plausible but invented pixels.
    """
    width = _positive_integer(width, "width")
    height = _positive_integer(height, "height")
    if packing not in PACKINGS:
        raise ValueError(f"unsupported packing {packing!r}; choose from {PACKINGS}")
    if matrix not in MATRICES:
        raise ValueError(f"unsupported matrix {matrix!r}; choose from {MATRICES}")
    if packing != "rgb565" and width % 2:
        raise ValueError("YUV 4:2:2 requires an even width")
    row_bytes = width * 2
    stride = row_bytes if stride is None else _positive_integer(stride, "stride")
    if stride < row_bytes:
        raise ValueError(f"stride {stride} is shorter than the {row_bytes}-byte row")
    try:
        raw = memoryview(data).cast("B")
    except (TypeError, ValueError) as exc:
        raise ValueError("data must be a contiguous bytes-like buffer") from exc
    required = (height - 1) * stride + row_bytes
    if raw.nbytes < required:
        raise ValueError(f"truncated buffer: need {required} bytes, have {raw.nbytes}")
    from fujimod._native.emulator import decode_display_rgb
    source = data if type(data) is bytes else bytes(raw)
    result = decode_display_rgb(source, width, height, stride, packing, matrix)
    return np.frombuffer(result, np.uint8).reshape(height, width, 3).copy()
