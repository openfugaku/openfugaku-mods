"""X-Processor Pro headroom curve/field ownership before native publication."""
import importlib.util
from pathlib import Path

import pytest

spec = importlib.util.spec_from_file_location('headroom_xpp_generate', Path(__file__).parents[1]/'generate.py')
generator = importlib.util.module_from_spec(spec)
spec.loader.exec_module(generator)


def test_three_native_channels_have_the_same_monotone_curve():
    words = generator.words()
    curves = []
    for base in (0x400, 0x43c, 0x478):
        points = []
        for offset in range(base, base+56, 4):
            value, mask = words[offset]
            assert mask == 0x3fff3fff
            points.extend([value & 0x3fff, value >> 16 & 0x3fff])
        assert points[0] == 0 and points[-1] == 16383
        assert points == sorted(points)
        curves.append(points)
        assert base+56 not in words, 'native tone scalars are not owned by this curve'
    assert curves[0] == curves[1] == curves[2]
    codes = [(words[0xa58][0] >> (4*i)) & 7 for i in range(8)] + [words[0xa5c][0] & 7]
    assert sum(16 << code for code in codes) == 4096
    assert codes == generator.WIDTH_CODES


def test_color_policy_owns_fields_but_preserves_reserved_bits():
    words = generator.words()
    assert words[0x300] == (1024, 0x1fff1fff)
    assert words[0x304] == (0, 0x1fff)
    assert words[0x504][0] == words[0x508][0] == 1024
    assert words[0x100] == (256 | 256 << 16, 0x7fff7fff)
    assert words[0x104] == (256, 0x7fff)
    assert words[0xa58][1] == 0x77777777
    assert words[0xa5c][1] == 7
    for value, mask in words.values():
        assert value & ~mask == 0
        assert 0 < mask <= 0xffffffff


@pytest.mark.parametrize('encoded', [{0x800: 0}, {0x401: 0}, {0x400: -1}, {0x400: 1 << 32}])
def test_unknown_or_invalid_color_words_refuse(encoded):
    with pytest.raises(ValueError):
        generator.codec.color_words(encoded)
