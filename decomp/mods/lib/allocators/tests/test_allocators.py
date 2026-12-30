"""Both allocator wrappers against caller-owned host ranges."""
from pathlib import Path
import subprocess

import pytest

from decomp.tools import mod_ninja_probe
from tools.ctest.ninja import HostBuilder, HostLink, HostObject
from toolchains.arm_runtime import archive


ROOT = Path(__file__).resolve().parents[5]
LIB = Path(__file__).resolve().parents[1]
FLAGS = ("-std=c11", "-Wall", "-Wextra", "-Werror")
LIB_INCLUDES = (
    (LIB / "include").relative_to(ROOT),
    (LIB / "private").relative_to(ROOT),
    (LIB / "upstream/tlsf/include").relative_to(ROOT),
)
HOST_INCLUDES = (
    (LIB / "include").relative_to(ROOT),
    (LIB / "upstream/tlsf/include").relative_to(ROOT),
)
ARM_BUILD = mod_ninja_probe.Request(
    libraries=("allocators",),
    library_sources=("allocators", "libc", "compiler-runtime"),
    keep=(".text.FM_TLSF*", ".text.FM_OffsetAllocator_*",
          ".text.tlsf_memalign", ".text.tlsf_free"),
    extern=("__aeabi_uidiv", "__aeabi_idiv", "OffsetAllocator_GetStorageReport",
            "tlsf_walk_pool", "tlsf_find_containing_block"),
    archive=str(archive()))


@pytest.mark.ninja_build(ARM_BUILD)
def test_arm_hot_paths():
    from capstone import Cs, CS_ARCH_ARM, CS_MODE_ARM
    from decomp.tools import mod_elf

    built = mod_ninja_probe.build(ARM_BUILD)
    elf = mod_elf.ElfImage((built / 'mods.elf').read_bytes())
    symbols = {s.name: (s['st_value'], s['st_size']) for s in elf.iter_symbols()}
    disassemble = Cs(CS_ARCH_ARM, CS_MODE_ARM)
    disassemble.detail = True
    forbidden = {symbols[n][0] for n in (
        "__aeabi_uidiv", "__aeabi_idiv", "OffsetAllocator_GetStorageReport",
        "tlsf_walk_pool", "tlsf_find_containing_block")}
    for name in ("FM_TLSF_allocate", "FM_TLSF_free", "tlsf_memalign", "tlsf_free",
                 "FM_OffsetAllocator_allocate", "FM_OffsetAllocator_free"):
        address, size = symbols[name]
        calls = {i.operands[0].imm for i in disassemble.disasm(
            elf.read(address, size), address) if i.mnemonic == 'bl'}
        assert calls & forbidden == set(), (name, calls & forbidden)


def test_allocator_contracts():
    objects = (
        HostObject((LIB / "offset_allocator.c").relative_to(ROOT), FLAGS, LIB_INCLUDES),
        HostObject((LIB / "fm_allocators.c").relative_to(ROOT), FLAGS, LIB_INCLUDES),
        HostObject((LIB / "tlsf_hooks.c").relative_to(ROOT), FLAGS, LIB_INCLUDES),
        HostObject((LIB / "upstream/tlsf/tlsf.c").relative_to(ROOT),
                   (*FLAGS, "-Wno-unused-parameter"), LIB_INCLUDES),
        HostObject((LIB / "tests/host.c").relative_to(ROOT), FLAGS, HOST_INCLUDES),
    )
    executable = HostBuilder(ROOT).build_check(
        HostLink("allocator-contracts", objects))
    subprocess.run([str(executable)], check=True, timeout=30)
