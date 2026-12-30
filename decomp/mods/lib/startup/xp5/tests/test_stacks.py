"""XP5 image boot events: which stack each delivery runs its subscribers on."""
import io
import struct

from pathlib import Path

from elftools.elf.elffile import ELFFile

from decomp.tools import build_toolchain, mod, mod_ninja_compile, mod_ninja_link
from fujimod.emulator.aarch64_harness import Aarch64DriverHarness, Aarch64Image, Aarch64Inputs

EVENTS = ('FM_BootSettings', 'FM_BootScreenOn', 'FM_BootBackground')
STACK = (0x380000, 0x390000)
LIB = Path(__file__).resolve().parents[1]
MODS = mod.MODS

# Stand-ins for what the startup sources call, and any four stock addresses.
STUB_HEADER = """#define STARTUP_XP5_STARTUP_SETTINGS_CALL_SITE 0x1000
#define STARTUP_XP5_STARTUP_SETTINGS_CALLEE 0x1100
#define STARTUP_XP5_STARTUP_FLASHLOADER_CALL_SITE 0x1200
#define STARTUP_XP5_STARTUP_FLASHLOADER_CALLEE 0x1300
"""
STUBS = """#include "fm_event.h"
#include "fm_late_hooks.h"

void FM_LateHook_apply(const FM_LateHook *hook, FM_LateHookResult *result)
{
    (void)hook;
    result->result = FM_LateHookStatus_WRITTEN;
}
void FM_Caches_syncCode(unsigned long address, unsigned long bytes)
{
    (void)address;
    (void)bytes;
}
unsigned long FM_LateHook_translate(unsigned long address)
{
    return address;
}
"""
SCRIPT = """SECTIONS {
  . = 0x200000;
  .text : { *(.text .text.*) }
  .rodata : { *(.rodata .rodata.*) __fm_late_hooks_start = .; __fm_late_hooks_end = .; }
  fm_ev_FM_BootSettings : { *(fm_ev_FM_BootSettings) }
  fm_ev_FM_BootScreenOn : { *(fm_ev_FM_BootScreenOn) }
  fm_ev_FM_BootBackground : { *(fm_ev_FM_BootBackground) }
  . = ALIGN(0x1000);
  .data : { *(.data .data.*) *(.x70mod.shared .x70mod.shared.*) }
  .bss : { *(.bss .bss.*) *(COMMON) . = ALIGN(16); x70mod_init_stack = .;
           . += 0x4000; x70mod_init_stack_end = .; }
  /DISCARD/ : { *(.x70mod.*) *(.comment) *(.note.*) *(.eh_frame) }
}
"""


def link(directory):
    (directory / 'startup_xp5_target.generated.h').write_text(STUB_HEADER)
    (directory / 'stubs.c').write_text(STUBS)
    (directory / 'boot.ld').write_text(SCRIPT)
    toolchain = build_toolchain.resolve('arm-gnu-9.2.1-aarch64', mod.ROOT, None)
    flags = ('-ffreestanding', '-fno-builtin', '-fno-pic', '-fno-stack-protector', '-fno-unwind-tables',
             '-fno-asynchronous-unwind-tables', '-mstrict-align', '-mgeneral-regs-only', '-Os', '-I', str(directory),
             '-I', str(MODS / 'include'), '-I', str(MODS / 'lib/event/include'),
             '-I', str(MODS / 'lib/patching/include'), '-I', str(MODS / 'lib/caches/include'))
    sources = (LIB / 'arch/aarch64/boot.c', LIB / 'arch/aarch64/boot.S',
               LIB / 'tests/boot-stacks/boot.c', directory / 'stubs.c', MODS / 'lib/event/dispatch.c')
    objects = tuple(mod_ninja_compile.build_object(
        mod_ninja_compile.ObjectEdge(Path(toolchain.cc), source, flags), root=directory / 'ninja')
        for source in sources)
    edge = mod_ninja_link.LinkEdge(Path(toolchain.ld), directory / 'boot.ld', objects,
                                   flags=('--entry=FM_StartupXp5_onSettings',))
    return mod_ninja_link.build(edge, root=directory / 'ninja').elf


def test_only_settings_runs_on_the_init_stack(tmp_path):
    elf = ELFFile(io.BytesIO(link(tmp_path).read_bytes()))
    names = {s.name: s['st_value'] for s in elf.get_section_by_name('.symtab').iter_symbols()}
    # One load segment holds code and data: declare the code as the image and
    # the writable sections as RAM, where the hooks' exclusive stores are allowed.
    sections = [s for s in elf.iter_sections() if s['sh_flags'] & 2 and s['sh_addr'] < 0x7F000000]
    base = min(s['sh_addr'] for s in sections)
    split = min(s['sh_addr'] for s in sections if s['sh_flags'] & 1)
    end = (max(s['sh_addr'] + s['sh_size'] for s in sections) + 15) & ~15
    region = bytearray(end - base)
    for section in sections:
        if section['sh_type'] != 'SHT_NOBITS':
            start = section['sh_addr'] - base
            region[start:start + section['sh_size']] = section.data()
    inputs = Aarch64Inputs((Aarch64Image('code', base, bytes(region[:split - base])),), stack=STACK,
                           stack_pointer=0x38F000, return_address=0x3A0000, scratch=(0x3B0000, 0x3C0000))
    data = (split, bytes(region[split - base:]))
    with Aarch64DriverHarness(inputs, ram_fixture=[data]) as harness:
        for entry in ('onSettings', 'onScreenOn', 'onAfterFlashloader'):
            result = harness.call(names[f'FM_StartupXp5_{entry}'], args=(), max_instructions=10000,
                                  allowed_stores=[STACK, (split, end)],
                                  system_values=[('DAIF', 0)])
            assert not result.get('failure') and result['returned'], result
        sp = struct.unpack('<3Q', harness.read(names['observed_sp'], 24))
    private = range(names['x70mod_init_stack'], names['x70mod_init_stack_end'])
    assert [value in private for value in sp] == [True, False, False], dict(zip(EVENTS, sp))
    assert all(STACK[0] <= value < STACK[1] for value in sp[1:])
