"""lib/restart on X-Processor 5: the target fields and wiring, against the restart catalog.

The library's code runs on the AArch64 harness and on the emulated board through
`python -m tools.runtime_install.rehearse_camera_restart_xp5`; its flush order and refusals also run
as host C in `c-tests.json`.
"""
import json

import pytest

from decomp.tools import mod

CATALOG = mod.ROOT / "fujimod" / "catalog" / "firmware"
TARGETS = mod.MODS / "targets"
POWER_OFF_WITH_WAKE = 0x87


def restart_records():
    """{target id: (catalog document, target manifest)} for every AArch64 body with a restart record."""
    rows = {}
    for path in sorted(CATALOG.glob("*/*/restart.generated.json")):
        document = json.loads(path.read_text())
        target = TARGETS / f"{document['firmware_id']}.json"
        if target.is_file() and json.loads(target.read_text()).get("arch") == "aarch64":
            rows[document["firmware_id"]] = (document, json.loads(target.read_text()))
    return rows


RECORDS = restart_records()


def test_the_bodies_with_a_restart_record_are_the_xp5_bodies_the_library_wires():
    assert sorted(RECORDS) == ["gfx100rf-114", "x100vi-131", "xe5-112", "xh2-530", "xh2s-730", "xm5-130", "xs20-330", "xt5-431"]


@pytest.mark.parametrize("target", sorted(RECORDS))
def test_the_target_field_is_the_catalog_sender_and_the_parameter_layout_is_shared(target):
    document, manifest = RECORDS[target]
    mechanism = document["mechanism"]
    assert mechanism["transport"]["kind"] == "console_callback"
    assert int(manifest["restart_sender"], 16) == mechanism["sender"]
    # The library's parameter block: request code, wake deadline, one more word.
    assert (mechanism["request"], mechanism["request_offset"], mechanism["deadline_offset"],
            mechanism["parameter_bytes"]) == (POWER_OFF_WITH_WAKE, 0, 4, 12)
    power_off = mechanism["power_off"]
    assert int(manifest["restart_power_off"], 16) == power_off["entry"]
    assert power_off["request_deadline_offset"] == 8 and "restart_power_off_parameters" in manifest
    wiring = json.loads((TARGETS / "wiring" / f"{manifest['library_wiring']}.json").read_text())
    saves = "settings/xp5/located" in wiring["libs"].get("settings", ())
    assert wiring["libs"]["restart"] == ["restart/xp5", *(["restart/xp5/settings-flush"] if saves else [])]
    assert any(row["name"] == "power_off_sender" for row in document["code_checks"])


def test_a_body_without_a_restart_record_has_no_sender_field():
    for path in sorted(TARGETS.glob("*.json")):
        manifest = json.loads(path.read_text())
        if manifest.get("arch") == "aarch64" and path.stem not in RECORDS:
            assert "restart_sender" not in manifest, path.stem
