"""The baked font is the open-licensed one, whole, at the declared sizes."""
import json
import re
from pathlib import Path

from decomp.mods.lib.glyphs_baked import bake

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[4]


def test_spec_names_only_the_open_font():
    spec = json.loads((LIB / "font.json").read_text())
    assert [face["font"] for face in spec["faces"]] == ["usermanual/assets/fonts/SourceSans3-Regular.ttf"]
    assert (ROOT / spec["faces"][0]["font"]).is_file()


def test_bake_holds_every_printable_ascii_code_at_each_size(tmp_path):
    spec = json.loads((LIB / "font.json").read_text())
    bake.main(["--spec", str(LIB / "font.json"), "--pages", "--out", str(tmp_path), "--symbol", "focal_latin_font"])
    source = (tmp_path / "focal_latin_font.c").read_text()
    count = int(re.search(r"focal_latin_font_glyph_count = (\d+);", source).group(1))
    assert count == len(spec["sizes"]) * (0x7E - 0x20 + 1)
    for symbol in ("focal_latin_font_glyphs", "focal_latin_font_pages", "focal_latin_font_pages_bytes"):
        assert symbol in source
