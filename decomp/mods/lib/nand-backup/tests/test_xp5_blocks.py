"""Host tests for XP5 flash_read blocks and aarch64 power-hold."""
from pathlib import Path
import subprocess
import sys
from tools.ctest.ninja import HostBuilder, HostLink, HostObject

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]


def test_xp5_blocks_and_power_hold(tmp_path):
    target_hdr = tmp_path / "nand_backup_target.generated.h"
    target_hdr.write_text(
        "#define NAND_BACKUP_NOR_FLASH_WINDOW 0xf0000000u\n"
        "#define NAND_BACKUP_NOR_FLASH_SIZE 0x8000000u\n"
    )
    includes = (
        tmp_path,
        LIB / "tests/host",
        LIB / "include",
        LIB.parents[1] / "include",
        LIB.parent / "power-hold/include",
    )
    flags = ("-std=c11", "-Wall", "-Wextra", "-Werror")
    if sys.platform == "darwin":
        flags += ("-Dsection(x)=unused",)
    obj = HostObject(LIB / "tests/host/xp5_blocks.c", flags, includes, optional_warnings=False)
    executable = HostBuilder(ROOT, cc="cc").build_check(HostLink("nand-backup-xp5-blocks", (obj,)))
    subprocess.run([str(executable)], check=True, timeout=5)
