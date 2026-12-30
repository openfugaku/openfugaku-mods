"""camera_model.py writes the registry's model name of the build target, and records the
registry file it read."""
import json
from pathlib import Path
import subprocess
import sys

import pytest

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]


@pytest.mark.parametrize("firmware, model", [("xs10-311", "X-S10"), ("xt3-511", "X-T3"), ("x70-110", "X70")])
def test_the_name_is_the_registry_model(tmp_path, firmware, model):
    target = tmp_path / "target.json"
    target.write_text(json.dumps({"firmware": firmware}))
    inputs = tmp_path / "inputs.json"
    out = tmp_path / "out"
    subprocess.run([sys.executable, str(LIB / "camera_model.py"), "--out", str(out), "--target", str(target),
                    "--inputs", str(inputs)], cwd=ROOT, check=True)
    assert (out / "fm_camera_model.c").read_text().splitlines()[1] == f'const char FM_CameraModel_name[] = "{model}";'
    (recorded,) = json.loads(inputs.read_text())
    assert recorded.endswith("/firmware.json")


@pytest.mark.parametrize("firmware, version", [("xs10-311", "3.11"), ("xt3-511", "5.11")])
def test_the_firmware_version_is_the_registry_version(tmp_path, firmware, version):
    target = tmp_path / "target.json"
    target.write_text(json.dumps({"firmware": firmware}))
    subprocess.run([sys.executable, str(LIB / "camera_model.py"), "--out", str(tmp_path), "--target", str(target)],
                   cwd=ROOT, check=True)
    assert f'FM_CameraModel_firmwareVersion[] = "{version}";' in (tmp_path / "fm_camera_model.c").read_text()
