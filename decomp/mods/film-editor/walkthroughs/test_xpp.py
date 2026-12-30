"""Host-side checks for the X-T20's FILM EDITOR guide."""
from types import SimpleNamespace

import pytest

from . import _xpp


# Read from the color unit with each film in the live view.
@pytest.mark.parametrize('first, second, chroma', [
    (0x1fd60434, 0x006f0577, [1076, 1399, -42, 111]),    # PROVIA
    (0x00000140, 0x01400000, [320, 0, 0, 320]),          # Desert 01
])
def test_the_previewed_chroma_has_the_order_of_the_film_document(first, second, chroma):
    unit = dict(zip(_xpp.CHROMA, (first, second)))
    assert _xpp.previewed_chroma(SimpleNamespace(register_unit=lambda base: unit)) == chroma
