"""The count picker has original, legible infinity artwork with no firmware input."""
import importlib.util
from pathlib import Path

from tools.gvff import render

HERE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location('interval_infinity_art', HERE / 'infinity.py')
art = importlib.util.module_from_spec(spec)
spec.loader.exec_module(art)


def test_generation_needs_only_its_svg(monkeypatch):
    original = Path.open

    def guarded(path, *args, **kwargs):
        if path.resolve().is_relative_to(art.ROOT / 'firmware'):
            raise AssertionError('artwork reads firmware')
        return original(path, *args, **kwargs)

    monkeypatch.setattr(Path, 'open', guarded)
    assert art.source() == art.OUTPUT.read_text()


def test_two_open_loops_and_connected_middle():
    vector = art.infinity()
    assert vector.size == (64, 60)
    image = render(vector, scale=4, background=(1, 1, 1, 1))
    blank = image.getpixel((0, 0))
    for x, y in ((14, 30), (50, 30), (32, 12), (32, 48)):
        assert image.getpixel((x*4, y*4)) == blank
    for x, y in ((5, 30), (59, 30), (32, 29)):
        assert image.getpixel((x*4, y*4)) != blank
    ys = vector.paths[0].coordinates[1::2]
    assert (max(ys) - min(ys)) / vector.size[1] == .45
