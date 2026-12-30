import importlib.util
from pathlib import Path

import pytest

MOD = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location("d_range_priority_asset_inputs", MOD / "asset_inputs.py")
ASSETS = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(ASSETS)


@pytest.mark.parametrize("firmware_id, source", [
    ("x70-110", "x70-110"), ("xe2-411", "xe2s-111"), ("xt10-131", "xt10-131"), ("xe5-112", "x70-110")])
def test_plan_declares_the_update_file_with_the_targets_factory_cfgdata(monkeypatch, firmware_id, source):
    monkeypatch.setattr(ASSETS.registry, "load", lambda body: body)
    monkeypatch.setattr(ASSETS.registry, "source_path", lambda entry: Path(entry))

    result = ASSETS.plan({"firmware": firmware_id}, ())

    assert result.outputs == ("d_range_priority_strong.h",)
    assert result.inputs[0] == Path(source)
    assert MOD.parents[2] / "films/generate.py" in result.inputs[1:]
