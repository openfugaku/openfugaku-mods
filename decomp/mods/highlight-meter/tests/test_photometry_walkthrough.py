from contextlib import nullcontext
from importlib import import_module
from types import SimpleNamespace
from unittest.mock import Mock, call

from tools.walkthroughs.target import selected


def test_shooting_waits_for_the_lcd_main_plane_after_the_display_switch(monkeypatch):
    # Importing the guide registers its STOCK style variants, which depend on the build's mods.
    with selected('x70-110', components=('highlight-meter',)):
        photometry = import_module('decomp.mods.highlight-meter.walkthroughs.photometry')
    frame = SimpleNamespace(rgb=SimpleNamespace(std=Mock(return_value=10)))
    scanout = Mock(side_effect=[None, frame])
    engine = Mock(side_effect=[None, 0, 0])

    def wait_until(predicate, description, *, track_frames):
        assert description == 'native shooting main plane'
        assert not track_frames
        assert predicate() is None
        scanout.assert_not_called()
        assert predicate() is None
        return predicate()

    camera = SimpleNamespace(
        return_to_shooting=Mock(),
        set_display_level=Mock(),
        osd_memory=SimpleNamespace(lcd_instance=engine),
        board=SimpleNamespace(scanout_main=scanout),
        session=SimpleNamespace(sample=Mock(return_value={'ui': {'mode': 3}})),
        wait_until=wait_until,
    )
    monkeypatch.setattr(photometry, 'photometry_value', Mock(return_value=2))

    photometry.shooting(camera, SimpleNamespace(step=lambda _title: nullcontext()), 2)

    assert scanout.call_args_list == [call(0, pixels=True, diagnostics=False)] * 2
    frame.rgb.std.assert_called_once_with()
