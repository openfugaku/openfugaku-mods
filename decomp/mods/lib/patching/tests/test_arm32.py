"""Compile the boot patch library with the X70 ARM32 mod toolchain."""

import json
from pathlib import Path
import shlex
import subprocess
import unittest

from elftools.elf.elffile import ELFFile


COMPONENT = Path(__file__).resolve().parents[1]
ROOT = COMPONENT.parents[3]
WORD = COMPONENT.parent / "word-access"
BUILD = COMPONENT / "out" / "tests" / "arm32"
from decomp.mods.lib.tests import modtest  # noqa: E402
from decomp.tools import mod  # noqa: E402
from tools.boot_patch import format as boot_format  # noqa: E402


SOURCES = {
    "boot_patch.c": COMPONENT / "camera/boot_patch.c",
    "format.c": COMPONENT.parent / "boot-patch-format/format.c",
    "resident.c": COMPONENT / "camera/resident.c",
    "cache_arm32.c": COMPONENT.parent / "caches/exr2/boot/cache_arm32.c",
    "word_access.c": WORD / "word_access.c",
}
FORMAT_INCLUDES = ["-I", str(COMPONENT.parent / "boot-patch-format/include"),
                   "-I", str(COMPONENT.parent / "caches/include")]
RESIDENT_ADDRESS = 0x1D020000
# The resident link calls fm_camera_restart(); each firmware links a real
# implementation, so this test stubs it and never reaches the loop.
RESTART_STUB = (
    '#include "fm_camera_restart.h"\n'
    '__attribute__((noreturn)) void fm_camera_restart(void) { for (;;) {} }\n'
)


def sections(path):
    totals = {".text": 0, ".rodata": 0, ".data": 0, ".bss": 0}
    with path.open("rb") as stream:
        elf = ELFFile(stream)
        if elf["e_machine"] != "EM_ARM":
            raise AssertionError(f"{path} is not ARM32")
        for section in elf.iter_sections():
            for prefix in totals:
                if section.name == prefix or section.name.startswith(prefix + "."):
                    totals[prefix] += section.data_size
                    break
    return totals


class Arm32Build(unittest.TestCase):
    def test_sources_compile_and_report_size(self):
        modtest.require_toolchain()
        BUILD.mkdir(parents=True, exist_ok=True)
        flags = (
            shlex.split(mod.build.COMMON_FLAGS)
            + shlex.split(mod.build.DEFAULT_FLAGS)
            + [
                "-std=gnu99",
                "-O2",
                "-Wall",
                "-Wextra",
                "-Werror",
                "-I",
                str(COMPONENT / "include"),
                "-I",
                str(COMPONENT.parent / "restart/include"),
                "-I",
                str(COMPONENT.parent / "boot-handoff/include"),
                "-I",
                str(COMPONENT.parent / "libc/include"),
                "-I",
                str(WORD / "include"),
            ]
        )
        flags += FORMAT_INCLUDES
        report = {}
        total = {".text": 0, ".rodata": 0, ".data": 0, ".bss": 0}
        for source in SOURCES:
            output = BUILD / f"{Path(source).stem}.o"
            source_path = SOURCES[source]
            subprocess.run(
                [str(mod.build.CC), *flags, "-c", str(source_path), "-o", str(output)],
                check=True,
                timeout=120,
            )
            size = sections(output)
            report[source] = size
            for name, value in size.items():
                total[name] += value
        report["total"] = total
        (BUILD / "sizes.json").write_text(json.dumps(report, indent=2) + "\n")
        self.assertGreater(total[".text"], 0)

    def test_resident_link_places_the_header_and_entry(self):
        modtest.require_toolchain()
        BUILD.mkdir(parents=True, exist_ok=True)
        flags = shlex.split(mod.build.COMMON_FLAGS) + shlex.split(mod.build.DEFAULT_FLAGS)
        flags += ["-std=gnu99", "-O2", "-I", str(COMPONENT / "include")]
        flags += ["-I", str(COMPONENT.parent / "restart/include")]
        flags += ["-I", str(COMPONENT.parent / "boot-handoff/include")]
        flags += ["-I", str(COMPONENT.parent / "libc/include")]
        flags += ["-I", str(WORD / "include")]
        flags += FORMAT_INCLUDES
        objects = []
        for source in ("resident.c", "cache_arm32.c", "word_access.c"):
            output = BUILD / f"link-{Path(source).stem}.o"
            source_path = SOURCES[source]
            subprocess.run(
                [str(mod.build.CC), *flags, "-c", str(source_path), "-o", str(output)],
                check=True,
                timeout=120,
            )
            objects.append(str(output))
        stub = BUILD / "restart-stub.c"
        stub.write_text(RESTART_STUB)
        stub_object = BUILD / "restart-stub.o"
        subprocess.run(
            [str(mod.build.CC), *flags, "-c", str(stub), "-o", str(stub_object)],
            check=True,
            timeout=120,
        )
        objects.append(str(stub_object))
        entry = BUILD / "entry.c"
        entry.write_text(
            '#include "fm_boot_patch_resident.h"\n'
            "void _start(void) { fm_boot_patch_apply_group(0, 0, 0xffffffffu, 0); }\n"
        )
        entry_object = BUILD / "entry.o"
        subprocess.run(
            [str(mod.build.CC), *flags, "-c", str(entry), "-o", str(entry_object)],
            check=True,
            timeout=120,
        )
        script = BUILD / "resident.ld"
        script.write_text(
            "ENTRY(_start)\n"
            "SECTIONS {\n"
            f"  . = 0x{RESIDENT_ADDRESS:x};\n"
            "  fm_boot_patch_resident = .;\n"
            f"  . = . + {boot_format.RESIDENT_DATA_OFFSET};\n"
            "  .text : { *(.text*) *(.rodata*) }\n"
            "  .data : { *(.data*) }\n"
            "  .bss : { *(.bss*) *(COMMON) }\n"
            "}\n"
        )
        image = BUILD / "resident.elf"
        subprocess.run(
            [
                str(mod.build.CC),
                "-nostdlib",
                "-Wl,--gc-sections",
                "-T",
                str(script),
                str(entry_object),
                *objects,
                "-o",
                str(image),
            ],
            check=True,
            timeout=120,
        )
        with image.open("rb") as stream:
            symbols = {
                symbol.name: symbol["st_value"]
                for symbol in ELFFile(stream).get_section_by_name(".symtab").iter_symbols()
            }
        self.assertEqual(symbols["fm_boot_patch_resident"], RESIDENT_ADDRESS)
        apply_entry = symbols["fm_boot_patch_apply_group"] - RESIDENT_ADDRESS
        self.assertGreaterEqual(apply_entry, boot_format.RESIDENT_DATA_OFFSET)
        self.assertIn("fm_boot_patch_apply_group_at", symbols)
        self.assertIn("fm_boot_patch_cache_maintain", symbols)


if __name__ == "__main__":
    unittest.main()
