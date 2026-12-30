"""Declared separable integer filtering of packed YYCbCr and scalar Y16.

Each stored component uses its own sample grid. Edges replicate; horizontal
then vertical passes round to nearest after each pass. This is a software
interpretation of coefficient words, not a measured hardware filter law.
"""
import numpy as np


def _pass(plane, weights, axis):
    divisor = sum(weights)
    if not weights or len(weights) % 2 == 0 or divisor <= 0 or any(type(w) is not int or w < 0 for w in weights):
        raise ValueError('Filter requires an odd nonnegative integer kernel with positive sum')
    radius = len(weights) // 2
    padding = [(0, 0), (0, 0)]
    padding[axis] = (radius, radius)
    padded = np.pad(plane, padding, mode='edge').astype(np.uint32)
    total = np.zeros(plane.shape, dtype=np.uint32)
    for index, weight in enumerate(weights):
        window = [slice(None), slice(None)]
        window[axis] = slice(index, index + plane.shape[axis])
        total += padded[tuple(window)] * weight
    return ((total + divisor // 2) // divisor).astype(plane.dtype)


def _sample(plane, width, height, numerator, denominator):
    # Pixel-center coordinates in fixed rational units; clamp aligned tails.
    def axis(count, maximum):
        position = (2 * np.arange(count, dtype=np.int64) + 1) * numerator - denominator
        position = np.clip(position, 0, (maximum - 1) * 2 * denominator)
        low = position // (2 * denominator)
        return low, np.minimum(low + 1, maximum - 1), position % (2 * denominator)
    x0, x1, fx = axis(width, plane.shape[1])
    y0, y1, fy = axis(height, plane.shape[0])
    unit = 2 * denominator
    horizontal = (plane[:, x0].astype(np.int64) * (unit-fx) + plane[:, x1] * fx)
    total = horizontal[y0] * (unit-fy[:,None]) + horizontal[y1] * fy[:,None]
    return ((total + unit*unit//2) // (unit*unit)).astype(plane.dtype)


def filter_scale_packed_rows(data, *, width, height, source_pitch, destination_pitch, horizontal, vertical,
                      output_width=None, output_height=None, numerator=1, denominator=1):
    if (type(width) is not int or type(height) is not int or width < 2 or width % 2 or height < 1
            or source_pitch < width * 2
            or len(data) != height * source_pitch):
        raise ValueError('Packed filter requires complete positive even-width row spans')
    pairs = np.frombuffer(data, dtype=np.uint8).reshape(height, source_pitch)[:, :width * 2].reshape(height, width // 2, 4)
    luma = pairs[:, :, :2].reshape(height, width)
    components = (luma, pairs[:, :, 2], pairs[:, :, 3])
    filtered = [_pass(_pass(plane, horizontal, 1), vertical, 0) for plane in components]
    output_width = width if output_width is None else output_width
    output_height = height if output_height is None else output_height
    if (type(output_width) is not int or type(output_height) is not int
            or output_width < 2 or output_width % 2 or output_height < 1
            or destination_pitch < output_width * 2
            or type(numerator) is not int or type(denominator) is not int
            or not 1 <= numerator <= 512 or not 1 <= denominator <= 512):
        raise ValueError('Packed raster requires bounded positive dimensions and phase ratio')
    filtered = [_sample(plane, output_width if index == 0 else output_width//2,
                        output_height,numerator,denominator) for index,plane in enumerate(filtered)]
    output = np.empty((output_height, output_width // 2, 4), dtype=np.uint8)
    output[:, :, :2] = filtered[0].reshape(output_height, output_width // 2, 2)
    output[:, :, 2], output[:, :, 3] = filtered[1], filtered[2]
    return [(row * destination_pitch, output[row].tobytes()) for row in range(output_height)]


def filter_scale_scalar_rows(data, *, width, height, source_pitch, destination_pitch, horizontal,
                             vertical, output_width, output_height, numerator, denominator):
    if (type(width) is not int or type(height) is not int or min(width, height) < 1
            or source_pitch < width * 2 or source_pitch % 2
            or len(data) != height * source_pitch
            or type(output_width) is not int or type(output_height) is not int
            or min(output_width, output_height) < 1 or destination_pitch < output_width * 2
            or destination_pitch % 2 or type(numerator) is not int or type(denominator) is not int
            or not 1 <= numerator <= 512 or not 1 <= denominator <= 512):
        raise ValueError('Scalar filter requires complete Y16 rows and bounded positive dimensions and ratio')
    plane = np.frombuffer(data, dtype='<u2').reshape(height, source_pitch // 2)[:, :width]
    filtered = _pass(_pass(plane, horizontal, 1), vertical, 0)
    output = _sample(filtered, output_width, output_height, numerator, denominator).astype('<u2')
    return [(row * destination_pitch, output[row].tobytes()) for row in range(output_height)]
