"""What camera_model.py writes, for the build graph: the model name of the build target's
firmware, so that another body writes its own."""
from pathlib import Path

from decomp.tools.mod_ninja_assets import GeneratorPlan
from tools import firmware_registry

LIB = Path(__file__).resolve().parent


def plan(target, _selection) -> GeneratorPlan:
    if not isinstance(target, dict) or not (target.get("firmware") or target.get("name")):
        raise ValueError("camera-model needs the build target")
    entry = firmware_registry.load(target.get("firmware") or target["name"])
    return GeneratorPlan(
        ("fm_camera_model.c",),
        inputs=(LIB / "camera_model.py", entry["_dir"] / "firmware.json"),
        environment=(("FM_CAMERA_MODEL", entry["model"]),),
    )
