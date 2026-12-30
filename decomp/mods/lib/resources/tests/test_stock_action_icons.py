"""Every shared function the assignment lists add names a row icon."""
from pathlib import Path
import importlib.util
import re

import pytest

LIB = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('stock_qfn_catalog', LIB / 'qfn-stock/generate.py')
generator = importlib.util.module_from_spec(spec)
spec.loader.exec_module(generator)
BODIES = ('x70-110', 'xe2-411', 'xe2s-111', 'x100t-111', 'x30-103')


@pytest.mark.parametrize('firmware', BODIES)
def test_each_function_without_a_stock_caption_declares_an_icon(tmp_path, firmware):
    generator.generate_menu(tmp_path, firmware)
    source = (tmp_path / 'stock_menu_catalog.c').read_text()
    items = dict(re.findall(r'X70_MENU_ITEM\(qfn_stock_(\w+), VALUE\) = \{(.*?)\n\};', source, re.S))
    actions = generator.stock_choices.curated(firmware)
    assert set(items) == {action['id'] for action in actions}
    bare = {action['id'] for action in actions if not action['caption']}
    assert {name for name, item in items.items() if '.icon_resource=' in item} == bare
    for name in re.findall(r'\.icon_resource=X70_RESOURCE_ID\((\w+)\)', source):
        assert f'X70_BITMAP_RESOURCE({name})' in source


def test_a_function_without_a_caption_or_an_icon_stops_the_build():
    with pytest.raises(generator.stock_choices.StockInputError, match='ACTION_ICONS'):
        generator._action_icon(None, {'id': 'unlisted', 'caption': 0})
