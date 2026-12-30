"""The EXR II stock facts header defines each name once."""
from collections import Counter
import importlib.util
from pathlib import Path

import pytest

GENERATOR = Path(__file__).resolve().parents[1] / 'exr2/generate.py'


@pytest.mark.parametrize(('firmware_id', 'guide'), [
    ('xe2s-111', 229), ('xe2-411', 229), ('x70-110', 230),
    ('x100t-111', 226), ('x30-103', 226), ('xt10-131', 229),
])
def test_each_fact_is_defined_once(tmp_path, firmware_id, guide):
    spec = importlib.util.spec_from_file_location('exr2_generate', GENERATOR)
    generator = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(generator)
    generator.generate(tmp_path, firmware_id)
    header = (tmp_path / 'fm_stock_action_facts.h').read_text()
    names = Counter(line.split()[1] for line in header.splitlines() if line.startswith('#define'))
    assert [name for name, count in names.items() if count > 1] == []
    assert f'#define FM_STOCK_GUIDE_SETTING {guide}u' in header.splitlines()
    assert '#define FM_STOCK_UI_TASK_NUMBER 1u' in header.splitlines()
