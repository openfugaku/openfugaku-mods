"""Link the recorder into an X-H2 5.30 payload-mode image."""

from pathlib import Path

import pytest

from decomp.mods.lib.tests import modtest
from decomp.tools import mod
from tools import firmware_registry as registry

HERE = Path(__file__).resolve().parent


def test_aarch64_payload_links_and_keeps_its_ring():
    try:
        registry.mapped_manifest(registry.load("xh2-530"))
    except registry.RegistryError as error:
        pytest.skip(str(error))
    build = modtest.request_build([HERE / "aarch64_fixture"], "payload", target="xh2-530")
    elf = mod.read_elf((build / "mods.elf").read_bytes())
    symbols = elf["symbols"]
    assert all(name in symbols for name in (
        "log_aarch64_fixture_start", "FM_Log_write", "FM_Log_state",
        "FM_Tasks_current", "x70_timer_clock_read"))
    assert elf["sections"].get(".x70mod.shared", {"size": 0})["size"] < 0x200000
