"""Cortex-A7 objects: pinned compiler, alignment refusal, cache ops and sizes."""

import json
import re
import subprocess
from pathlib import Path

import pytest
from elftools.elf.elffile import ELFFile

from decomp.tools.mod_ninja_compile import ObjectEdge, build_object
from tools.sd_boot import xpp_flash_loader as flash
from toolchains import arm_gnu


COMPONENT = Path(__file__).resolve().parents[1]
LIBS = COMPONENT.parent
ROOT = COMPONENT.parents[3]
BUILD = COMPONENT / "out/tests/armv7a"
FLAGS = (
    "-mcpu=cortex-a7", "-marm", "-mfloat-abi=soft", "-Os",
    "-std=c11", "-ffreestanding", "-fno-builtin", "-mno-unaligned-access",
    "-fno-pic", "-fno-pie", "-fno-stack-protector", "-fno-common",
    "-fno-unwind-tables", "-fno-asynchronous-unwind-tables",
    "-Wall", "-Wextra", "-Werror",
)
SOURCES = (
    COMPONENT / "camera/boot_patch.c", COMPONENT / "camera/resident.c",
    LIBS / "boot-patch-format/format.c",
    LIBS / "caches/xpp/boot/cache_armv7a.c", LIBS / "word-access/word_access.c",
    LIBS / "restart/xpp/park.c",
)


def check_alignment(attributes, disassembly):
    """Refuse permissive attributes and misaligned immediate addressing.

    Like the XP4 fast reader audit, this is an object inspection, not a proof
    about register values. Callers must still supply aligned typed objects.
    Byte accesses may address arbitrary offsets; halfwords/words may not.
    """
    if "Tag_CPU_unaligned_access" in attributes:
        raise ValueError("object permits unaligned access")
    condition = r"(?:eq|ne|cs|cc|mi|pl|vs|vc|hi|ls|ge|lt|gt|le|al)?"
    operation = re.compile(r"^(?:ldr|str)(sb|sh|b|h|d)?" + condition + r"$")
    for line in disassembly.splitlines():
        instruction = re.match(r"^\s*[0-9a-f]+:\s+[0-9a-f]{8}\s+(\w+)\s+(.*)$", line)
        if not instruction:
            continue
        mnemonic, operands = instruction.groups()
        if mnemonic.startswith(("vldr", "vstr")):
            raise ValueError("unexpected floating-point access")
        match = operation.fullmatch(mnemonic)
        if not match:
            continue
        width = {None: 4, "b": 1, "sb": 1, "h": 2, "sh": 2, "d": 8}[match[1]]
        # Only the address operand, including post-index writeback, matters.
        address = operands.split(";", 1)[0].split("[", 1)
        if len(address) != 2:
            raise ValueError("unrecognized load/store address: " + line)
        for immediate in re.findall(r"(?:^\w+,|\],)\s*#(-?(?:0x[0-9a-f]+|[0-9]+))", address[1]):
            if int(immediate, 0) % width:
                raise ValueError("misaligned immediate: " + line)


@pytest.mark.parametrize("instruction", [
    "ldr r0, [r1, #1]", "strne r0, [r1, #-2]", "ldrh r0, [r1, #3]",
    "ldrsh r0, [r1], #1", "strd r0, [r2, #4]",
])
def test_alignment_guard_refuses_bad_offsets(instruction):
    with pytest.raises(ValueError, match="misaligned immediate"):
        check_alignment("", "  0: e5910000  " + instruction)


def test_alignment_guard_refuses_attribute():
    with pytest.raises(ValueError, match="permits unaligned"):
        check_alignment("Tag_CPU_unaligned_access: v6", "")


def test_alignment_guard_accepts_aligned_and_byte_offsets():
    check_alignment("", "\n".join("  0: e5910000  " + instruction for instruction in (
        "ldr r0, [r1, #4]", "str r0, [r1], #-4", "ldrh r0, [r1, #2]",
        "ldrsb r0, [r1, #3]", "strb r0, [r1, #1]", "ldrd r0, [r2, #8]",
        "ldr r0, [r1, r2, lsl #2]")))


def test_cortex_a7_objects_and_cache_sequence():
    directory = arm_gnu.bin_directory(ROOT)
    if directory is None:
        pytest.skip("Pinned Arm GNU 13.2.Rel1 is not installed")
    arm_gnu.verified_files(directory, flash.load("xt20-211")["compiler"]["files"])
    includes = (COMPONENT / "include", LIBS / "boot-patch-format/include", LIBS / "caches/include",
                LIBS / "restart/include", LIBS / "boot-handoff/include",
                LIBS / "libc/include", LIBS / "word-access/include")
    flags = FLAGS + tuple(arg for path in includes for arg in ("-I", str(path)))
    report = {}
    disassemblies = {}
    for source in SOURCES:
        obj = build_object(ObjectEdge(directory / "arm-none-eabi-gcc", source, flags), root=BUILD)
        def inspect(tool, *args):
            return subprocess.check_output([directory / ("arm-none-eabi-" + tool),
                                            *args, obj], text=True, timeout=30)
        attributes = inspect("readelf", "-A")
        disassembly = inspect("objdump", "-d")
        assert "Tag_CPU_arch: v7" in attributes
        assert "Tag_CPU_arch_profile: Application" in attributes
        check_alignment(attributes, disassembly)
        disassemblies[source.name] = disassembly
        totals = dict.fromkeys((".text", ".rodata", ".data", ".bss"), 0)
        with obj.open("rb") as stream:
            elf = ELFFile(stream)
            assert elf["e_machine"] == "EM_ARM"
            for section in elf.iter_sections():
                for prefix in totals:
                    if section.name == prefix or section.name.startswith(prefix + "."):
                        totals[prefix] += section.data_size
        report[source.name] = totals
    BUILD.mkdir(parents=True, exist_ok=True)
    (BUILD / "sizes.json").write_text(json.dumps(report, indent=2) + "\n")
    cache = disassemblies["cache_armv7a.c"]
    # GNU objdump prints CP15 operands as cr7/cr14/{1}.
    sequence = re.findall(r"mcr[^\n]+|\bdsb\s+sy|\bisb\s+sy", cache)
    assert len(sequence) == 6, sequence
    assert "cr7, cr14, {1}" in sequence[0]  # DCCIMVAC
    assert sequence[1] == "dsb\tsy" or sequence[1] == "dsb sy"
    assert "cr7, cr5, {1}" in sequence[2]  # ICIMVAU
    assert "cr7, cr5, {6}" in sequence[3]  # BPIALL
    assert sequence[4].split() == ["dsb", "sy"]
    assert sequence[5].split() == ["isb", "sy"]
    park = disassemblies["park.c"]
    instructions = re.findall(r"^\s*[0-9a-f]+:\s+[0-9a-f]{8}\s+(.*)$", park, re.MULTILINE)
    assert len(instructions) == 2, instructions
    assert instructions[0] == "wfi"
    assert re.fullmatch(r"b\s+0 <fm_camera_restart>", instructions[1])


def test_resident_uses_processor_cache_and_restart():
    from tools.boot_patch import build

    assert build.resident_restart("xt20-211") == ("restart/xpp", ("park.c",))
    assert build.resident_restart("x70-110") == ("restart/exr2", ("restart.c",))
    assert LIBS / "caches/xpp/boot/cache_armv7a.c" in SOURCES
    assert LIBS / "restart/xpp/park.c" in SOURCES
    assert "-mno-unaligned-access" in FLAGS
