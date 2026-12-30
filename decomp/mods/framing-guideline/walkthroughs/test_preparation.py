"""Framing preparation enables the checkbox without toggling an existing check."""
from contextlib import nullcontext
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import Mock, patch

import pytest
from fujimod.walkthroughs import discover
from tools.walkthroughs.target import selected


def scenario(firmware, name):
    with selected(firmware):
        return next(item.function for item in discover(Path(__file__).parent) if item.name == name)


@pytest.mark.parametrize('firmware,address,shift', [('x70-110', 0xc9bffd, 0),
    ('xe2-411', 0xcb6840, 4)])
@pytest.mark.parametrize('initial', [0, 1])
def test_preparation_preserves_or_enables_the_native_checkbox(initial, firmware, address, shift):
    scope = scenario(firmware, 'framing_guidelines').__globals__
    prepare = scope['prepare_live_framing']
    value = initial
    def press_and_wait(key, predicate, description):
        nonlocal value
        assert key == 'menu'
        value = 1 - value
        assert predicate(), description
    def read(location, size, cpu):
        assert (location, size, cpu) == (address, 1, 0)
        return bytes([value if shift == 0 else 0x6f | (value << shift)])
    camera = SimpleNamespace(symbols={}, catalog=SimpleNamespace(firmware_id=firmware), board=SimpleNamespace(read_memory=read), press_and_wait=Mock(side_effect=press_and_wait),
        select_menu_item=Mock(), return_to_shooting=Mock(), set_display_level=Mock(),
        wait_until=lambda predicate, description: predicate(),
        menu=lambda: dict(menu_id=scope['DISPLAY_CUSTOM'], selected_item=dict(value=2)))
    with patch.dict(prepare.__globals__, apply_menu_choice=Mock()):
        prepare(camera, SimpleNamespace(step=lambda text: nullcontext()))
    assert value == 0
    assert camera.press_and_wait.call_count == initial
    assert camera.select_menu_item.call_count == initial
    camera.set_display_level.assert_called_once_with('standard')


@pytest.mark.parametrize('firmware,address,shift', [('x70-110', 0xc9bffa, 0),
    ('xe2-411', 0xcb6809, 5)])
@pytest.mark.parametrize('value', [0, 1, 2])
def test_none_observes_the_stock_type_without_unrelated_profile_bits(firmware, address, shift, value):
    none = scenario(firmware, 'none_ready')
    selected_type = none.__globals__['selected_type']
    def read(location, size, cpu):
        assert (location, size, cpu) == (address, 1, 0)
        return bytes([value if shift == 0 else 0x9f | (value << shift)])
    camera = SimpleNamespace(catalog=SimpleNamespace(firmware_id=firmware),
        board=SimpleNamespace(read_memory=read), word=lambda name: 8)
    assert selected_type(camera) == (8, value)
