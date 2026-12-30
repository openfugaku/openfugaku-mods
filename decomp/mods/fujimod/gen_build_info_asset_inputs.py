"""Declare FujiMod build identity inputs and resolve its legacy environment."""

import datetime
import os
from pathlib import Path
import subprocess

from decomp.tools.mod_ninja_assets import GeneratorPlan
from tools import firmware_registry
from tools.release import community, version as release_version

DIRECTORY = Path(__file__).resolve().parent
RELEASE = DIRECTORY.parents[2] / "tools/release"


def _git_revision():
    try:
        return subprocess.run(
            ["git", "rev-parse", "--short=7", "HEAD"],
            cwd=DIRECTORY,
            capture_output=True,
            text=True,
            check=True,
        ).stdout.strip()
    except (OSError, subprocess.CalledProcessError):
        return None


def _build_environment():
    revision = os.environ.get("FUJIMOD_SHA") or _git_revision() or "unknown"
    date = os.environ.get("FUJIMOD_DATE")
    if not date and os.environ.get("SOURCE_DATE_EPOCH"):
        date = datetime.datetime.fromtimestamp(
            int(os.environ["SOURCE_DATE_EPOCH"]), datetime.timezone.utc
        ).date().isoformat()
    date = date or datetime.date.today().isoformat()
    release_version_for_date = release_version.current(dict(os.environ, FUJIMOD_DATE=date))
    return (
        ("FUJIMOD_DATE", date),
        ("FUJIMOD_VERSION", release_version_for_date),
        ("FUJIMOD_SHA", revision),
        *community.environment(),
    )


def plan(target, selection):
    if not isinstance(target, dict) or not (target.get("firmware") or target.get("name")):
        raise ValueError("FujiMod build identity needs the build target")
    firmware = target.get("firmware") or target["name"]
    try:
        entry = firmware_registry.load(firmware)
    except firmware_registry.RegistryError as error:
        raise ValueError(f"FujiMod build identity needs a firmware registry id, got {firmware!r}") from error
    return GeneratorPlan(
        ("build_info.c",),
        inputs=(
            DIRECTORY / "footer_layout.py",
            DIRECTORY / "mod_labels.py",
            RELEASE / "community.py",
            DIRECTORY / "assets/glyphs.json",
            DIRECTORY / "assets/baselines.json",
            DIRECTORY / "assets/brand.png",
            entry["_dir"] / "firmware.json",
        ),
        environment=(
            *_build_environment(),
            ("FUJIMOD_MODEL", entry["model"]),
            ("FUJIMOD_FIRMWARE_VERSION", entry["version"]),
        ),
        revision_inputs=("FUJIMOD_SHA",),
    )
