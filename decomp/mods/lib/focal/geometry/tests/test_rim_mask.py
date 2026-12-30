from pathlib import Path

from decomp.mods.lib.focal.geometry.generate_rim_mask import render


def test_rim_mask_is_current():
    assert (Path(__file__).resolve().parents[1] / "rim_mask.generated.c").read_text() == render()
