"""Check the descriptor supplement against the X-E5's actual property tables."""

import json
from pathlib import Path
import subprocess

from decomp.tools import mod
from tools.bringup.locators.firmware_image import FirmwareImage
from tools.ctest.ninja import HostBuilder, HostHeader, HostLink, HostObject
from tools.ctest.run import repository_root


def test_advertised_properties_have_descriptors(tmp_path):
    repo = repository_root()
    here = Path(__file__).resolve().parent
    library = here.parent
    firmware = FirmwareImage("xe5-112")
    fixture = tmp_path / "property-tables.bin"
    fixture.write_bytes(
        firmware.read(0x036CF098, 294 * 0x4C) + firmware.read(0x036C9238, 292 * 2)
    )
    target = json.loads((repo / "decomp/mods/targets/xe5-112.json").read_text())
    header = HostHeader(*mod.library_target_header(
        mod.load_lib("stock-settings/xp5/ptp-image-size"), target
    ))
    check = HostBuilder(repo).build_check(HostLink(
        "xe5-ptp-descriptor-table",
        tuple(HostObject(source, ("-std=c11", "-Wall", "-Wextra", "-Werror"), (library, header))
              for source in (library / "descriptor.c", here / "lookup.c")),
    ))
    subprocess.run([check, fixture], check=True)
