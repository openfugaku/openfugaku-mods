"""Field editor entry must not require the underlying stock cursor to descend."""
import importlib
from types import SimpleNamespace

import pytest

submenu_types = importlib.import_module('decomp.mods.focalized-ui.walkthroughs.submenu_types')


class FirstIllustration(Exception):
    pass


@pytest.mark.parametrize('name', ['interval', 'interval_start'])
def test_interval_entry_uses_native_input_and_the_shared_display_gate(name):
    events = []

    def select(reference):
        assert reference.menu == 'ui_shooting_menu_node' and reference.key == 0x8e
        events.append('select interval row')

    def press(key, *, navigation, capture=True):
        assert key == 'right' and navigation and capture
        events.append('native RIGHT with shared capture')

    def step(*args, **kwargs):
        raise FirstIllustration

    camera = SimpleNamespace(select_menu_item=select, press=press)
    with pytest.raises(FirstIllustration):
        getattr(submenu_types, name)(camera, SimpleNamespace(step=step))
    assert events == ['select interval row', 'native RIGHT with shared capture']
