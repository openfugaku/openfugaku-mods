"""What build_identity.py writes, for the build graph: the commit the tree is at and whether it
has changes, so that a new commit or a change of the tree writes the identity again."""
from pathlib import Path
import subprocess

from decomp.tools import modassets
from decomp.tools.mod_ninja_assets import GeneratorPlan
from decomp.tools.mod_source_identity import source_is_dirty

LIB = Path(__file__).resolve().parent
ROOT = LIB.parents[3]


def identity() -> str:
    """The short commit, with a "+" when the sources have changes."""
    try:
        commit = subprocess.check_output(["git", "rev-parse", "--short=7", "HEAD"], cwd=ROOT, text=True).strip()
        dirty = source_is_dirty(ROOT)
    except (OSError, subprocess.CalledProcessError) as error:
        raise modassets.AssetError(f"build-identity: {error}") from error
    return commit + ("+" if dirty else "")


def plan(_target, _selection) -> GeneratorPlan:
    return GeneratorPlan(
        ("fm_build_identity.c",),
        (LIB / "build_identity.py", ROOT / "decomp/tools/mod_source_identity.py"),
        environment=(("FM_BUILD_IDENTITY", identity()),),
    )
