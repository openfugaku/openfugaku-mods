import json
from pathlib import Path
from runpy import run_path

import pytest

from tools import firmware_registry as registry


TARGET = registry.ROOT / 'decomp/mods/targets/xt20-211.json'
PLAN = run_path(str(Path(__file__).parents[1] / 'asset_inputs.py'))['plan']


def test_plan_tracks_the_selected_firmware_and_color_unit():
    target = json.loads(TARGET.read_text())
    inputs = PLAN(target, ()).inputs
    assert registry.load(target['firmware'])['_dir'] / 'firmware.json' in inputs
    assert registry.ROOT / target['header'] in inputs


def test_plan_refuses_a_mismatched_firmware_identity():
    target = json.loads(TARGET.read_text())
    target['firmware_sha256'] = '0' * 64
    with pytest.raises(ValueError, match='identity differs'):
        PLAN(target, ())


@pytest.mark.parametrize('definition', ('', '#define XPP_LIVE_COLOR_BASE 0xfff48000u',
                                         '#define XPP_LIVE_COLOR_BASE 0xfff47000u + 0x1000'))
def test_plan_refuses_an_unqualified_color_unit(tmp_path, definition):
    target = json.loads(TARGET.read_text())
    header = tmp_path / 'target.h'
    header.write_text(definition + '\n')
    target['header'] = str(header)
    with pytest.raises(ValueError, match='checked XPP color unit'):
        PLAN(target, ())
