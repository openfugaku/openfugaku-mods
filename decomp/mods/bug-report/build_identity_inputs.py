"""Resolve bug-report build identity and check the pinned codec sources."""

import os
from pathlib import Path
import re
import subprocess

from decomp.mods.lib.settings.generate import GenerationError, checked_revision
from decomp.tools import modassets
from decomp.tools.mod_ninja_assets import GeneratorPlan
from decomp.tools.mod_source_identity import source_is_dirty
from tools.release import version as release_version

ROOT = Path(__file__).resolve().parents[3]
# A tree without Git records Git's null object id; the report then says that it has no commit.
NO_COMMIT = "0" * 40


def _environment() -> tuple[tuple[str, str], ...]:
    # Supply the same values the legacy generator would read from ambient
    # Git. Explicit captured-source metadata takes precedence over Git.
    if "FUJIMOD_COMMIT" in os.environ:
        commit = os.environ["FUJIMOD_COMMIT"]
        dirty = os.environ.get("FUJIMOD_DIRTY")
        if not re.fullmatch("[0-9a-f]{40}", commit) or dirty not in ("0", "1"):
            raise modassets.AssetError("Invalid captured FujiMod source identity")
    else:
        try:
            commit = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip()
            dirty = str(int(source_is_dirty(ROOT)))
        except (OSError, subprocess.CalledProcessError):
            commit, dirty = NO_COMMIT, "0"
    return (
        ("FUJIMOD_COMMIT", commit),
        ("FUJIMOD_DIRTY", dirty),
        ("FUJIMOD_SHA", os.environ.get("FUJIMOD_SHA") or ("nocommit" if commit == NO_COMMIT else commit[:7])),
        ("FUJIMOD_VERSION", release_version.current()),
    )


def plan(_target, _selection) -> GeneratorPlan:
    # The legacy generator checks these even when provenance is supplied.
    # Check them here too so an unchanged Ninja graph cannot skip a refusal.
    try:
        checked_revision(ROOT / "repos/microtar", "27076e1b9290e9c7842bb7890a54fcf172406c84")
        checked_revision(ROOT / "repos/qr-code-generator", "3c6d0b3cefb4e049dc337e82237c9644399716a8")
        environment = _environment()
    except (GenerationError, OSError, subprocess.CalledProcessError) as error:
        raise modassets.AssetError(str(error)) from error
    return GeneratorPlan(
        ("identity.c",),
        (
            ROOT / ".gitmodules",
            ROOT / "repos/microtar",
            ROOT / "repos/qr-code-generator",
            ROOT / "decomp/mods/lib/settings/generate.py",
            ROOT / "decomp/tools/mod_source_identity.py",
        ),
        environment=environment,
        revision_inputs=("FUJIMOD_COMMIT", "FUJIMOD_DIRTY", "FUJIMOD_SHA"),
    )
