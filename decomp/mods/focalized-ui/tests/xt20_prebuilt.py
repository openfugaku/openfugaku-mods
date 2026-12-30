"""Resolve a caller-provided image-mode XT20 test build."""
import json
import os
from pathlib import Path

import pytest

ENV = "FUJIMOD_XT20_TEST_IMAGE"


def prebuilt_xt20_image(env_name: str = ENV) -> Path:
    """Return an XT20 image build directory or skip when none was provided.

    The directory must contain the build manifest and linked ELF required by
    ``tools.sd_boot.xpp_mods.compose_card``. This helper never builds an image.
    """
    value = os.environ.get(env_name)
    if not value:
        pytest.skip(f"set {env_name} to a prebuilt XT20 image directory")

    directory = Path(value).expanduser().resolve()
    if not directory.is_dir():
        pytest.fail(f"{env_name} is not a directory: {directory}", pytrace=False)
    manifest_path = directory / "manifest.json"
    elf_path = directory / "mods.elf"
    if not manifest_path.is_file():
        pytest.fail(f"{env_name} has no manifest.json: {directory}", pytrace=False)
    if not elf_path.is_file():
        pytest.fail(f"{env_name} has no mods.elf: {directory}", pytrace=False)

    manifest = json.loads(manifest_path.read_text())
    if manifest.get("target") != "xt20-211" or manifest.get("mode") != "image":
        pytest.fail(f"{env_name} must identify an xt20-211 image build", pytrace=False)
    return directory
