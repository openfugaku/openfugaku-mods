"""Pin each aperture provider hook to its verified X-E3 target and prologue."""
import json
from pathlib import Path


def test_metering_hook_target_facts():
    mods = Path(__file__).resolve().parents[3]
    target = json.loads((mods / "targets/xe3-132/device-2/xe3-132.json").read_text())
    assembly = (mods / "lib/exposure/xpp/arch/arm32/aperture_hooks.S").read_text()
    checked = {
        "lens_compat_legacy_update_site": (0x00D84040, "FM_ExposureXpp_legacyEntry", "0xe92d4818, 0xe28db00c"),
        "exposure_metering_aperture_minimum_site": (0x0183299C, "FM_ExposureXpp_minimumEntry", "0xe92d4878, 0xe28db014"),
        "exposure_metering_aperture_maximum_site": (0x01832ABC, "FM_ExposureXpp_maximumEntry", "0xe92d4878, 0xe28db014"),
    }
    for site, (address, entry, words) in checked.items():
        assert int(str(target["symbols"][site]), 0) == address
        assert f"fm_hook_long_branch {site}, {entry}, {words}" in assembly.splitlines()

