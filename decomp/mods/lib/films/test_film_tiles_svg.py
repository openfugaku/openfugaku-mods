"""Check the site prototype's generated FILM ICONS TILES artwork."""

from __future__ import annotations

from pathlib import Path

HERE = Path(__file__).resolve().parent

from decomp.mods.lib.films import film_tiles_svg  # noqa: E402
from tools import gvff  # noqa: E402
from tools.gvff_from_svg import compile_svg  # noqa: E402


def test_the_checked_file_is_current() -> None:
    assert film_tiles_svg.OUTPUT.is_file()
    assert film_tiles_svg.OUTPUT.read_text() == film_tiles_svg.render()


def test_every_film_id_draws_a_nonempty_80x48_tile() -> None:
    art = film_tiles_svg.artwork()
    assert set(art) == set(film_tiles_svg.FILM_IDS)
    assert set(art) == set(range(0x1DC, 0x1E7))
    for resource, source in art.items():
        vector = compile_svg(source)
        assert tuple(vector.size) == (80, 48), hex(resource)
        alpha = gvff.render(vector).getchannel("A")
        assert alpha.getbbox() is not None, hex(resource)
