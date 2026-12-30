"""lib/bindings on the X-T30 2.01 and X-T4 2.12 share one xp4 backend and select their own key map.

The X-T30 2.01 input logger's key-name switch (0x00f3f3a8) gives Fn1 0x20
(KEY_FUNCTION) and the front command dial 0x3d/0x3e (KEY_CMD2_LEFT/RIGHT), not
the X-T4 2.12's 0x21 and 0x43/0x44. Every body compiles the same
xp4/bindings_xp4.c; only the target key-map header differs."""
import json
import re
from pathlib import Path

from decomp.tools import mod_xp4

LIB = Path(__file__).resolve().parents[1]
INCLUDE = LIB / "include"


def resolve(firmware):
    resolved = mod_xp4.resolve_libraries([dict(libs=["bindings"])], firmware)
    return resolved["bindings"]


def header_codes(path, prefix):
    pattern = rf"\b{prefix}_([A-Z0-9_]+)\s*=\s*(0x[0-9a-fA-F]+)"
    return {name: int(value, 16) for name, value in re.findall(pattern, path.read_text())}


def test_xt30_selects_the_shared_backend_with_its_key_map():
    bindings = resolve("xt30-201")
    assert bindings["sources"] == ["xp4/bindings_xp4.c", "core/control_api.c"]
    assert bindings["compile_flags"] == ["-DBINDINGS_XP4_TARGET_XT30=1"]
    assert bindings["libs"] == ["input", "actions", "settings", "xpp-settings", "menu", "lifetime"]
    assert bindings["providers"] == []


def test_xt4_selects_the_shared_backend_with_its_key_map():
    bindings = resolve("xt4-212")
    assert bindings["sources"] == ["xp4/bindings_xp4.c", "core/control_api.c"]
    assert bindings["compile_flags"] == ["-DBINDINGS_XP4_TARGET_XT4=1"]
    assert bindings["libs"] == ["input", "actions", "settings", "xpp-settings", "menu", "lifetime"]


def test_xs10_selects_the_shared_backend_with_the_xt4_key_map():
    # The X-S10 3.11 debug-key vocabulary names KEY_FUNCTION 0x21 and KEY_CMD2_LEFT/RIGHT 0x43/0x44, the X-T4's codes.
    bindings = resolve("xs10-311")
    assert bindings["sources"] == ["xp4/bindings_xp4.c", "core/control_api.c"]
    assert bindings["compile_flags"] == ["-DBINDINGS_XP4_TARGET_XT4=1"]


def test_xt3_selects_the_xpp_engine():
    bindings = resolve("xt3-511")
    assert "xp4/bindings_xp4.c" not in bindings["sources"]
    assert "xpp/bindings.c" in bindings["sources"]
    assert "xpp/xt3-511/stock.c" in bindings["sources"]
    assert "xpp/declared.c" in bindings["sources"]
    assert "core/control_rows.c" in bindings["sources"]
    assert bindings["compile_flags"] == []


def test_lib_json_overrides_only_the_xp4_backend_bodies():
    metadata = json.loads((LIB / "lib.json").read_text())
    assert "xp4" not in metadata
    assert metadata["xpp"]["target_libs"]["xt4-212"] == []
    assert metadata["xpp"]["target_libs"]["xt30-201"] == []
    assert metadata["xpp"]["target_libs"]["xs10-311"] == []
    shared = {"sources": ["xp4/bindings_xp4.c", "core/control_api.c"], "include": "xp4/include",
              "libs": ["input", "actions", "settings", "xpp-settings", "menu", "lifetime"]}
    assert metadata["xp4_targets"] == {
        "xt4-212": {**shared, "compile_flags": ["-DBINDINGS_XP4_TARGET_XT4=1"]},
        "xt30-201": {**shared, "compile_flags": ["-DBINDINGS_XP4_TARGET_XT30=1"]},
        "xs10-311": {**shared, "compile_flags": ["-DBINDINGS_XP4_TARGET_XT4=1"]},
    }


def test_xt30_control_codes_are_the_located_ones():
    codes = header_codes(INCLUDE / "xt30_controls.h", "XT30_KEY")
    assert codes == {
        "FN1": 0x20,                # KEY_FUNCTION
        "COMMAND_LEFT": 0x3d,       # KEY_CMD2_LEFT
        "COMMAND_RIGHT": 0x3e,      # KEY_CMD2_RIGHT
    }
    xt4 = header_codes(INCLUDE / "xt4_controls.h", "XT4_KEY")
    assert xt4 == {"FN1": 0x21, "COMMAND_LEFT": 0x43, "COMMAND_RIGHT": 0x44}


def test_one_backend_selects_only_the_target_key_map():
    source = (LIB / "xp4/bindings_xp4.c").read_text()
    for body in ("xt4", "xt30"):
        assert f'#include "{body}_controls.h"' in source
    assert not (INCLUDE / "xt3_controls.h").exists()
    assert "#define BINDINGS_KEY_FN1 XT4_KEY_FN1" in source
    assert "#define BINDINGS_KEY_FN1 XT30_KEY_FN1" in source
    assert not (LIB / "xp4/bindings_xt4.c").exists()
    assert not (LIB / "xp4/bindings_xt30.c").exists()
