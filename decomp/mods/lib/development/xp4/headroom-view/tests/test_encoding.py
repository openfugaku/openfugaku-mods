"""X-Processor 4 headroom view: the words and the curve they hold."""
import importlib.util
from pathlib import Path

import pytest

spec = importlib.util.spec_from_file_location('headroom_xp4_generate', Path(__file__).parents[1]/'generate.py')
generator = importlib.util.module_from_spec(spec)
spec.loader.exec_module(generator)


def curve(words, base):
    points = []
    for offset in range(base, base + 64, 4):
        value, mask = words[offset]
        points += [value >> shift & 0x3fff for shift in (0, 16) if mask >> shift & 0x3fff]
    return points


def test_three_channels_have_the_same_monotone_curve():
    words = generator.words()
    curves = [curve(words, base) for base in (0x408, 0x448, 0x488)]
    assert curves[0] == curves[1] == curves[2]
    points = curves[0]
    assert len(points) == 31 and points[0] == 0 and points[-1] == 16383 and points == sorted(points)
    codes = [words[0x400 + 4 * (i // 8)][0] >> 4 * (i % 8) & 15 for i in range(10)]
    assert codes == generator.WIDTH_CODES and sum(16 << code for code in codes) == 8192


def test_the_gain_stages_are_at_unity_and_the_stages_without_words_are_off():
    words = generator.words()
    assert words[0x108] == (256 | 256 << 16, 0x7fff7fff) and words[0x10c] == (256, 0x7fff)
    assert {words[offset] for offset in range(0x200, 0x250, 4)} == {(512 | 512 << 16, 0x3fff3fff)}
    rows = [words[0x300 + 4 * i][0] for i in range(6)]
    assert rows == [1024, 0, 1024 << 16, 0, 0, 1024]
    assert words[0x534] == words[0x538] == (1024, 0x1fff1fff)
    assert {words[0x558 + 4 * i] for i in range(5)} == {(256 << 16, 0x03ff07ff)}
    assert words[0x004] == (0x01010101, 0x01010101)
    assert words[0x008] == (0x00101000, 0x00101101)
    assert words[0x010] == (0, 0x11)
    assert all(0 < mask <= 0xffffffff and not value & ~mask for value, mask in words.values())


@pytest.mark.parametrize('change', [{'white_balance': (0, 256, 256)}, {'tone_gain': (512,) * 39},
                                    {'matrix': ((4096, 0, 0),) * 3}, {'width_codes': (3,) * 10}, {'points': (0,) * 30},
                                    {'points': (0x4000,) * 31}, {'bypass': ('curve',)}, {'bypass': ('unknown',)}])
def test_a_rendition_the_registers_cannot_hold_is_refused(change):
    good = dict(white_balance=(256,) * 3, tone_gain=(512,) * 40, matrix=((1024, 0, 0),) * 3,
                width_codes=generator.WIDTH_CODES, points=(0,) * 31, chroma=(1024, 0, 1024, 0),
                band_bounds=(64, 128, 192, 240), bands=((0, 256),) * 5)
    assert generator.codec.color_words(**good)
    with pytest.raises(ValueError):
        generator.codec.color_words(**{**good, **change})
