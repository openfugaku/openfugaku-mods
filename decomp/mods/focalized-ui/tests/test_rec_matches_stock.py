"""The shooting display comparison fails when an item drifts, and only then."""
import numpy as np
import pytest

from decomp.mods.focalized_ui.walkthroughs.rec_matches_stock import differences, held_still

BOX = dict(identifier='0xff000076', x=609, y=444, width=30, height=14)


def frame(left=609, top=444, width=30, height=14, ink=255):
    """A battery outline with two bars over a dark picture."""
    pixels = np.full((480, 720, 3), 40, np.uint8)
    pixels[top:top + height, left:left + width] = ink
    pixels[top + 2:top + height - 2, left + 2:left + width - 2] = 40
    for bar in (8, 16):
        pixels[top + 4:top + height - 4, left + bar:left + bar + 4] = ink
    return pixels


def test_the_same_frame_passes():
    assert differences(frame(), frame(), [BOX]) == []


def test_soft_edges_pass():
    focal = frame()
    focal[444, 609:639] -= 40
    assert differences(frame(), focal, [BOX]) == []


@pytest.mark.parametrize('drift', (dict(left=610), dict(top=445), dict(width=29), dict(width=21, height=9),
                                   dict(left=685, top=18), dict(ink=150)))
def test_a_drifted_item_fails(drift):
    assert differences(frame(), frame(**drift), [BOX])


def test_an_item_stock_does_not_have_fails():
    focal = frame()
    focal[100:104, 100:104] = 255
    assert differences(frame(), focal, [BOX]) == [('elsewhere', 16, 0)]


def test_a_state_that_changed_is_not_compared():
    """A warning that left before stock's second frame hid Focal's wrong colors from the comparison."""
    assert held_still(frame(), frame())
    assert not held_still(frame(), frame(ink=40))
    assert not held_still(frame(), frame(left=612))
