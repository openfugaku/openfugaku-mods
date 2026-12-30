"""Host test for lib/build-info asset generator."""
import json
from pathlib import Path
import subprocess
import sys

from decomp.mods.fujimod import mod_labels

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]


def test_generates_strong_build_info_symbols(tmp_path):
    target = tmp_path / "target.json"
    target.write_text(json.dumps({"firmware": "xs20-330"}))
    selection = tmp_path / "selection.json"
    selection.write_text(json.dumps(["internal-data-backup", "lib-nand-backup"]))
    inputs = tmp_path / "inputs.json"
    out = tmp_path / "out"
    subprocess.run(
        [
            sys.executable,
            str(LIB / "build_info.py"),
            "--out", str(out),
            "--target", str(target),
            "--selection", str(selection),
            "--inputs", str(inputs),
        ],
        cwd=ROOT,
        check=True,
    )
    generated = (out / "fm_build_info.c").read_text()
    assert 'const char fujimod_body[] = "X-S20";' in generated
    assert 'const char fujimod_firmware_version[] = "3.30";' in generated
    assert "const uint16_t fujimod_mod_count = 1;" in generated
    assert "const uint16_t fujimod_mods_available = 1;" in generated
    assert '{"BACK UP INTERNAL DATA", 1},' in generated
    assert "weak" not in generated


def test_labels_use_the_menu_names():
    names = ["snap-focus", "date-folders-xt20", "halation-xpp", "film-sims-x100f", "ae-bkt-setting"]
    assert [mod_labels.label(name) for name in names] == [
        "MF SNAP FOCUS", "DATE FOLDERS", "HALATION", "FILM SIMULATION", "AE BKT SETTING"]


def test_labels_name_mods_that_exist():
    mods = {json.loads(path.read_text()).get("name", path.parent.name)
            for path in (ROOT / "decomp/mods").glob("*/**/mod.json")}
    assert set(mod_labels.LABELS) <= mods


def test_an_available_mod_hides_the_same_name():
    rows = mod_labels.rows([
        dict(name="sd-boot-v2-stage1-internal-flash-install", available=0),
        dict(name="sd-autostart", available=1),
        dict(name="af", available=0),
    ])
    assert rows == [dict(name="AUTOFOCUS", available=0), dict(name="BOOT SETUP", available=1)]
