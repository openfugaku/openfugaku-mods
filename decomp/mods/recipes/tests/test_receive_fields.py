"""RECEIVE BY SOUND's field table against the acoustic SPEC's own vectors.

The check is decomp/mods/recipes/tests/receive_fields_check.c; the vectors are
the SPEC section 6 payloads (kodachrome.json with and without "author").
"""
import json
from pathlib import Path
import re
import subprocess

import pytest

from decomp.mods.recipes.tests.recipe_ids import property_ids
from tools.ctest.ninja import HostBuilder
from tools.ctest.run import load_checks

ROOT = Path(__file__).resolve().parents[4]
MOD = Path(__file__).resolve().parents[1]


# Its manifest generates the settings codecs, which waits for a CPU slot on a busy machine.
@pytest.mark.timeout(300)
@pytest.mark.focalized_ui_cpu_seconds(30)
def test_receive_fields_spec_vectors():
    checks = load_checks(ROOT, [MOD / "tests/c-tests.json"])
    check = next(check for check in checks if check.name == "receive_fields")
    program = HostBuilder(ROOT).build_check(check)
    result = subprocess.run([str(program)], capture_output=True, text=True, timeout=20)
    assert result.returncode == 0, result.stdout + result.stderr
    assert result.stdout == "receive fields passed\n"


# Every number field of a received recipe (SPEC 4.2 id) and the camera setting it is for, by its UI_SETP name.
# None: no X-Processor Pro camera has such a setting of its own; only a mod of ours adds it.
# Exposure compensation is a dial on every camera and has no such name.
EVERY_CAMERA = object()
CAMERA_SETTING = {
    1: "FILM_SIM", 2: "DRANGE", 3: "WB", 4: "WB_KELVIN", 5: "WB_TUNING_R", 6: "WB_TUNING_B", 7: "HIGHLIGHT",
    8: "SHADOW", 9: "STILLCOLOR", 10: "SHARPNESS", 11: "NR", 12: "CLARITY", 13: "GRAIN", 14: "GRAIN",
    15: "SHADOWING", 16: "BLUE_EFFECT", 17: "WIDEDRANGE", 18: "ISO", 19: EVERY_CAMERA,
    20: "ISO", 21: "ISO", 22: "ISO", 23: "ISO", 24: "ISO", 25: "ISO", 26: "ISO", 27: "ISO", 28: "ISO",
    29: "PHOTOMETRYMODE",
    **dict.fromkeys(range(30, 43)),     # halation, light leaks, film borders, negative, date stamp
}


def receiving_bodies():
    """The X-Processor Pro targets whose recipes build has the receive code (receive.c's own condition)."""
    found = []
    for path in sorted((ROOT / "decomp/mods/targets").glob("*.json")):
        target = json.loads(path.read_text())
        header = ROOT / target.get("header", "missing")
        if not header.is_file() or "firmware" not in target:
            continue
        text = header.read_text()
        files = "XPP_RECIPES_FILES" in target.get("card_compile_defines", ()) or re.search(
            r"^#define XPP_RECIPES_FILES\b", text, re.MULTILINE)
        switch = re.search(r"^#define XPP_RECIPES_RECEIVE_BY_SOUND (\d+)$", text, re.MULTILINE)
        if files and not (switch and switch[1] == "0"):
            found.append(target["firmware"])
    return found


@pytest.mark.focalized_ui_cpu_seconds(30)
def test_a_received_recipe_keeps_every_setting_the_camera_has():
    """With no mod of ours behind a field, the camera's own setting must still get its value."""
    checks = load_checks(ROOT, [MOD / "tests/c-tests.json"])
    program = HostBuilder(ROOT).build_check(next(check for check in checks if check.name == "receive_by_sound"))
    result = subprocess.run([str(program), "--kept-fields"], capture_output=True, text=True, timeout=20)
    assert result.returncode == 0, result.stdout + result.stderr
    kept = {int(field): int(count) for field, count in map(str.split, result.stdout.splitlines())}
    source = (MOD / "receive_fields.c").read_text()
    declared = {int(key, 16) & 63 for key in re.findall(r"^    (?:RF_\w+\(|\{)(0x[0-9a-f]+),", source, re.MULTILINE)
                if int(key, 16) >> 6 < 2} - {0}
    assert declared == set(CAMERA_SETTING), "name the camera setting of each received field"
    bodies = receiving_bodies()
    assert "xt20-211" in bodies
    for body in bodies:
        settings = property_ids.fact_names(body)
        assert settings, f"{body}: receive needs the camera's setting names (menu_setting_names)"
        own = {field for field, name in CAMERA_SETTING.items()
               if name is EVERY_CAMERA or name and f"UI_SETP_{name}" in settings}
        assert {13, 29} <= own, (body, sorted(own))
        assert not [(field, CAMERA_SETTING[field]) for field in sorted(own) if not kept[field]], body
