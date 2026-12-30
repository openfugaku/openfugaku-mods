"""Build-free check that every target linking makernote or raw-conversion resolves makernote/short-value."""

import json
from pathlib import Path

from decomp.tools import mod, mod_xp4, mod_xpp

ROOT = Path(__file__).resolve().parents[4]
TARGETS = ROOT / "decomp" / "mods" / "targets"
EXR2_TARGETS = ("x70-110", "xe2-411", "xe2s-111", "x100t-111", "xt10-131", "x30-103", "x20-103")
XPP_MAKERNOTE_TARGETS = ("xt20-211", "xt2-441")


def _load_target(name):
    return json.loads((TARGETS / f"{name}.json").read_text())


def test_exr2_makernote_resolves_short_value():
    short_lib = mod.LIB_PREFIX + "makernote/short-value"
    makernote_lib = mod.LIB_PREFIX + "makernote"
    for name in EXR2_TARGETS:
        target = _load_target(name)
        probe = {"name": "probe", "libs": ["makernote"], "meta": {}, "sources": [], "directory": ROOT / "decomp" / "mods"}
        resolved = {item["name"]: item for item in mod.resolve_libs([probe], target=target)}
        assert makernote_lib in resolved, name
        assert short_lib in resolved, name
        assert [src.name for src in resolved[short_lib]["sources"]] == ["short_value.c"], name
        assert short_lib in resolved[makernote_lib]["lib_includes"], name
        assert short_lib in probe["lib_includes"], name


def test_x70_smooth_skin_includes_short_value():
    target = _load_target("x70-110")
    smooth = mod.load_mod("smooth-skin")
    resolved = {item["name"]: item for item in mod.resolve_libs([smooth], target=target)}
    short_lib = mod.LIB_PREFIX + "makernote/short-value"
    makernote_lib = mod.LIB_PREFIX + "makernote"
    assert short_lib in resolved
    assert [src.name for src in resolved[short_lib]["sources"]] == ["short_value.c"]
    assert short_lib in resolved[makernote_lib]["lib_includes"]
    assert short_lib in smooth["lib_includes"]


def test_xpp_makernote_resolves_short_value():
    for name in XPP_MAKERNOTE_TARGETS:
        libs = mod_xpp.resolve_libraries([{"libs": ["makernote"]}], target_name=name)
        assert "makernote/short-value" in libs, name
        assert libs["makernote/short-value"]["sources"] == ["short_value.c"], name
        assert "makernote/short-value" in libs["makernote"]["libs"], name


def test_xt3_raw_conversion_resolves_short_value():
    libs = mod_xp4.resolve_libraries([{"libs": ["films/xt20-raw-conversion"]}], target_name="xt3-511")
    assert "makernote/short-value" in libs
    assert libs["makernote/short-value"]["sources"] == ["short_value.c"]
    assert "makernote/short-value" in libs["films/xt20-raw-conversion"]["libs"]
