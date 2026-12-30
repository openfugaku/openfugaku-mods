"""Host tests for setup boot selection and backup publication."""

from pathlib import Path
import subprocess
import sys

import pytest


LIBRARY = Path(__file__).resolve().parents[1]
ROOT = LIBRARY.parents[3]
OUTPUT = LIBRARY / "out/tests/boot"


# WITHOUT_WORKER: a body whose boot read never starts lib/net-worker (the X-T10).
@pytest.mark.parametrize("defines", [(), ("-DWITHOUT_WORKER",)], ids=["worker", "without-worker"])
def test_boot_state_and_progress(defines):
    OUTPUT.mkdir(parents=True, exist_ok=True)
    executable = OUTPUT / ("boot" + "".join(define.lower().replace("-d", "-") for define in defines))
    # The firmware's ELF section placement is immaterial to this host test.
    section = ("-Dsection(x)=unused", "-Wl,-undefined,dynamic_lookup") \
        if sys.platform == "darwin" else ()
    subprocess.run(
        [
            "cc",
            "-std=c99",
            "-D_POSIX_C_SOURCE=200809L",
            *defines,
            *section,
            "-Wall",
            "-Wextra",
            "-Werror",
            f"-I{LIBRARY / 'tests/include'}",
            f"-I{LIBRARY / 'include'}",
            f"-I{LIBRARY}",
            f"-I{LIBRARY.parents[1] / 'include'}",
            f"-I{LIBRARY.parent / 'net-worker/include'}",
            f"-I{LIBRARY.parent / 'stack-budget/include'}",
            f"-I{LIBRARY.parent / 'nuttx-net/include'}",
            f"-I{LIBRARY.parent / 'nand-backup/include'}",
            f"-I{LIBRARY.parent / 'power-hold/include'}",
            str(LIBRARY / "state.c"),
            str(LIBRARY / "backup/backup.c"),
            str(LIBRARY / "boot/boot.c"),
            str(LIBRARY / "boot/worker.c"),
            str(LIBRARY / "text.c"),
            str(LIBRARY / "tests/host.c"),
            "-o",
            str(executable),
        ],
        cwd=ROOT,
        check=True,
    )
    subprocess.run([str(executable)], cwd=ROOT, check=True)


def test_stock_menu_question_about_an_unwritten_boot_block():
    OUTPUT.mkdir(parents=True, exist_ok=True)
    executable = OUTPUT / "boot-dialog"
    subprocess.run(
        [
            "cc",
            "-std=c99",
            "-Wall",
            "-Wextra",
            "-Werror",
            f"-I{LIBRARY / 'tests/include'}",
            f"-I{LIBRARY / 'include'}",
            f"-I{LIBRARY.parents[1] / 'include'}",
            f"-I{LIBRARY.parent / 'menu-dialog/include'}",
            f"-I{LIBRARY.parent / 'nand-backup/include'}",
            f"-I{LIBRARY.parent / 'nuttx-net/include'}",
            str(LIBRARY / "tests/boot_dialog_host.c"),
            "-o",
            str(executable),
        ],
        cwd=ROOT,
        check=True,
    )
    subprocess.run([str(executable)], cwd=ROOT, check=True)
