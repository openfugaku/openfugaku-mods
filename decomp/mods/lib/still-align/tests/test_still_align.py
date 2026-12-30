"""Alignment and resampling on synthetic full-frame pictures, built for the host."""
import ctypes as C
from pathlib import Path
import subprocess

import numpy as np
from PIL import Image
import pytest

LIB = Path(__file__).resolve().parents[1]
REGISTRATION = LIB.parent / 'image-registration'
WIDTH, HEIGHT, STRIDE, Q = 3008, 2000, 6144, 65536
ALIGNED, MOVED, UNRELATED = range(3)


class Picture(C.Structure):
    _fields_ = [('data', C.c_void_p)] + [(n, C.c_uint) for n in ('width', 'height', 'stride')]


class Fit(C.Structure):
    _fields_ = [('matrix', C.c_int32 * 6)] + [
        (n, C.c_uint) for n in ('matches', 'inliers', 'textured', 'displacement')]


@pytest.fixture(scope='module')
def lib(tmp_path_factory):
    out = tmp_path_factory.mktemp('still-align') / 'align.so'
    sources = [LIB / 'align.c', LIB / 'resample.c', REGISTRATION / 'match.c', REGISTRATION / 'fit.c']
    subprocess.run(['cc', '-O2', '-std=gnu99', '-Wall', '-Wextra', '-Werror', '-shared', '-fPIC',
                    f'-I{LIB}/include', f'-I{REGISTRATION}/include', '-o', out, *sources, '-lm'], check=True)
    return C.CDLL(str(out))


def natural(width, height, seed, softness):
    """A picture with a photograph's falling spectrum, 0 mean and unit deviation."""
    noise = np.fft.rfft2(np.random.default_rng(seed).normal(size=(height, width)))
    distance = np.hypot(np.fft.fftfreq(height)[:, None], np.fft.rfftfreq(width)[None])
    distance[0, 0] = 1
    noise *= distance**-1.2 * np.exp(-(distance*softness)**2)
    noise[0, 0] = 0
    image = np.fft.irfft2(noise, (height, width))
    return (image/image.std()).astype(np.float32)


MARGIN = 100
SCENE = [128 + deviation*natural(WIDTH + 2*MARGIN, HEIGHT + 2*MARGIN, seed, softness)
         for seed, deviation, softness in ((1, 38, 2.5), (2, 14, 12), (3, 14, 12))]


def packed(matrix=(1, 0, 0, 1, 0, 0), texture=True, noise=0.):
    """The scene as a picture whose point matrix(p) shows the reference's p."""
    a, b, c, d, tx, ty = matrix
    det = a*d - b*c
    # PIL samples pixel centres at + 0.5, the matrix speaks of centres at whole numbers.
    inverse = np.array([[d, -b, b*ty - d*tx], [-c, a, c*tx - a*ty], [0, 0, det]])/det
    shift = np.array([[1, 0, .5], [0, 1, .5], [0, 0, 1]])
    whole = (np.array([[1, 0, MARGIN], [0, 1, MARGIN], [0, 0, 1]]) @ shift @ inverse @ np.linalg.inv(shift))
    out = np.full((HEIGHT, STRIDE), 128, np.uint8)
    if texture:
        luma, cb, cr = (np.asarray(Image.fromarray(plane).transform(
            (WIDTH, HEIGHT), Image.Transform.AFFINE, tuple(whole[:2].ravel()), Image.Resampling.BICUBIC))
            for plane in SCENE)
        if noise:
            luma = luma + np.random.default_rng(3).normal(0, noise, luma.shape)
        planes = [luma[:, ::2], luma[:, 1::2]] + [(v[:, ::2] + v[:, 1::2])/2 for v in (cb, cr)]
        for index, plane in enumerate(planes):
            out[:, index:WIDTH*2:4] = np.clip(plane + .5, 0, 255).astype(np.uint8)
    return out


def picture(array):
    return Picture(array.ctypes.data, WIDTH, HEIGHT, STRIDE)


def align(lib, reference, moved):
    lumas = []
    for array in (reference, moved):
        luma = np.zeros((HEIGHT//4)*(WIDTH//4), np.uint8)
        for first in range(0, HEIGHT//4, 25):
            lib.FM_StillAlign_luma(C.byref(picture(array)), luma.ctypes.data_as(C.c_void_p), first, 25)
        lumas.append(luma)
    scratch, fit = np.zeros(1 << 20, np.uint64), Fit()
    status = lib.FM_StillAlign_fit(*(luma.ctypes.data_as(C.c_void_p) for luma in lumas), WIDTH, HEIGHT,
                                   scratch.ctypes.data_as(C.c_void_p), C.byref(fit))
    return status, fit


def similarity(degrees, scale, tx, ty):
    angle = np.radians(degrees)
    c, s = scale*np.cos(angle), scale*np.sin(angle)
    cx, cy = (WIDTH - 1)/2, (HEIGHT - 1)/2
    return c, -s, s, c, tx + cx - c*cx + s*cy, ty + cy - s*cx - c*cy


@pytest.mark.parametrize('motion', [(0, 1, 5.3, -3.7), (0, 1, -22, 17.5), (.4, 1, 3, 2), (-.3, 1.004, -6.2, 9.1)])
def test_a_moved_picture_is_rendered_in_the_reference_place(lib, motion):
    matrix = similarity(*motion)
    reference, moved = packed(), packed(matrix, noise=1.5)
    status, fit = align(lib, reference, moved)
    assert status == MOVED, (fit.matches, fit.inliers, fit.textured, fit.displacement)
    corners = np.array([[x, y, 1] for x in (0, WIDTH - 1) for y in (0, HEIGHT - 1)], float).T
    m = np.array(fit.matrix)/Q
    true = np.array([[matrix[0], matrix[1], matrix[4]], [matrix[2], matrix[3], matrix[5]]])
    found = np.array([[m[0], m[1], m[4]], [m[2], m[3], m[5]]])
    assert np.abs((found - true) @ corners).max() < .5
    output = np.zeros_like(reference)
    for first in range(0, HEIGHT, 50):
        lib.FM_StillAlign_rows(C.byref(picture(reference)), C.byref(picture(moved)), C.byref(picture(output)),
                               fit.matrix, first, 50)
    used = np.s_[:, :WIDTH*2]
    before = np.abs(moved[used].astype(int) - reference[used])
    after = np.abs(output[used].astype(int) - reference[used])
    assert after.mean() < before.mean()/3, (after.mean(), before.mean())
    assert np.array_equal(output[:64, :WIDTH*2], reference[:64, :WIDTH*2])
    assert np.array_equal(output[:, :128], reference[:, :128])
    assert np.array_equal(output[:, WIDTH*2 - 128:WIDTH*2], reference[:, WIDTH*2 - 128:WIDTH*2])
    assert not output[:, WIDTH*2:].any()                    # the padding is not written


def test_whole_pixel_movement_is_exact(lib):
    reference, output = packed(), np.zeros((HEIGHT, STRIDE), np.uint8)
    moved = np.roll(reference, (7, 2*2*3), (0, 1))
    matrix = (C.c_int32*6)(Q, 0, 0, Q, 6*Q, 7*Q)
    lib.FM_StillAlign_rows(C.byref(picture(reference)), C.byref(picture(moved)), C.byref(picture(output)),
                           matrix, 0, HEIGHT)
    assert np.array_equal(output[:, :WIDTH*2], reference[:, :WIDTH*2])


def test_a_still_or_empty_scene_keeps_its_pixels(lib):
    assert align(lib, packed(), packed(noise=1.5))[0] == ALIGNED
    assert align(lib, packed(texture=False), packed(texture=False))[0] == ALIGNED


def test_an_unrelated_or_far_picture_is_refused(lib):
    other = packed()[::-1].copy()
    assert align(lib, packed(), other)[0] == UNRELATED
    assert align(lib, packed(), packed(similarity(0, 1, 75, 0)))[0] == UNRELATED


def test_a_repeating_pattern_is_aligned_only_in_place(lib):
    """Every patch repeats, so nothing can be matched; an unmoved picture must still count."""
    y, x = np.mgrid[:HEIGHT, :WIDTH]
    def pattern(dx, noise=0):
        luma = 128 + 90*np.sign(np.sin((x - dx)*2*np.pi/64)*np.sin(y*2*np.pi/64))
        if noise: luma = luma + np.random.default_rng(4).normal(0, noise, luma.shape)
        out = np.full((HEIGHT, STRIDE), 128, np.uint8)
        luma = np.clip(luma, 0, 255).astype(np.uint8)
        out[:, 0:WIDTH*2:4], out[:, 1:WIDTH*2:4] = luma[:, ::2], luma[:, 1::2]
        return out
    assert align(lib, pattern(0), pattern(0))[0] == ALIGNED
    assert align(lib, pattern(0), pattern(0, noise=12))[0] == ALIGNED
    assert align(lib, pattern(0), pattern(24))[0] == UNRELATED
