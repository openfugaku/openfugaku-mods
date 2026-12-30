"""Processor-wide matching-build settings, independent of model and firmware.

Firmware targets own sources, symbols, stock mappings and function extents.
These profiles own compiler selection, instruction set and ABI defaults.
"""
from dataclasses import dataclass


@dataclass(frozen=True)
class CPU:
    identifier: str
    architecture: str
    toolchain: str
    flags: str
    defaults: str = '-O1 -fno-omit-frame-pointer'
    compiler_arguments: tuple = ()
    linker_arguments: tuple = ()
    abi: str | None = None
    # Optimization level of new mod code (not matching builds); the SD card mod builds read it.
    mod_optimization: str = '-O2'
    # arm32 mod C outside hot-code.json compiles as Thumb-2 (decomp/tools/mod_thumb.py).
    mod_thumb: bool = False


PROFILES = {
    'exr2': CPU('exr2', 'arm32', 'gnu-4.6.4-arm',
                '-marm -march=armv7-a -mfloat-abi=soft', mod_thumb=True),
    'xprocessor-pro': CPU('xprocessor-pro', 'arm32', 'arm-embedded-7.3.1-armv7a',
                         '-marm -mcpu=cortex-a7 -mfloat-abi=soft -fno-stack-protector'),
    # Soft float: the X-T3 task switch saves only d8-d15, so a task that runs VFP/NEON code
    # from a mod can corrupt another task's registers or hang the camera.
    'xprocessor4': CPU('xprocessor4', 'arm32', 'arm-embedded-7.3.1-armv7a',
                       '-marm -mcpu=cortex-a7 -mfloat-abi=soft '
                       '-fno-stack-protector -fno-optimize-sibling-calls',
                       mod_optimization='-Os'),
    # X-Processor Pro mod builds (tools/sd_boot/xpp_mods.py): new code, not a
    # matching build, so a modern compiler rather than the original one.
    'xprocessor-pro-mods': CPU('xprocessor-pro-mods', 'arm32', 'arm-gnu-13.2-armv7a',
                         '-marm -mcpu=cortex-a7 -mfpu=neon-vfpv4 -mfloat-abi=softfp '
                         '-fno-stack-protector -fno-optimize-sibling-calls'),
    # X-Processor Pro targets that declare "float_abi": "soft" (x100f-212): no -mfpu, so the
    # compiler cannot emit VFP or NEON. Timer callbacks and IRQ paths there run on a stack that is
    # 4 mod 8 (aligned NEON accesses fault) and without saved VFP state. Soft and softfp share the
    # AAPCS calling convention, so calls into stock are unchanged.
    'xprocessor-pro-mods-soft': CPU('xprocessor-pro-mods-soft', 'arm32', 'arm-gnu-13.2-armv7a',
                                    '-marm -mcpu=cortex-a7 -mfloat-abi=soft '
                                    '-fno-stack-protector -fno-optimize-sibling-calls'),
    # X-Pro1 / EXR Processor Pro mod builds: new code, not a matching build. The
    # original 2012 toolchain is unidentified, so there is no matching 'exrpro'
    # profile or PROCESSORS entry. Cortex-R4F compiled soft float, as the sibling
    # exr2 stock profile is, so a mod running in any task context cannot disturb
    # VFP state the OS task switch may not preserve.
    'exrpro-mods': CPU('exrpro-mods', 'arm32', 'arm-embedded-7.3.1-armv7a',
                       '-marm -mcpu=cortex-r4 -mfloat-abi=soft '
                       '-fno-stack-protector -fno-optimize-sibling-calls'),
    'xprocessor5': CPU('xprocessor5', 'aarch64', 'arm-gnu-9.2.1-aarch64',
                       '-ffreestanding -fno-pic -fno-pie -fno-stack-protector -fno-lto',
                       '-O1 -mcpu=cortex-a53 -fno-omit-frame-pointer'),
    'c5931': CPU('c5931', 'arm32', 'arm-embedded-7.3.1-armv7a',
                 '-marm -mfloat-abi=soft',
                 '-O1 -mcpu=arm926ej-s -march=armv5tej'),
}
PROCESSORS = {'EXR Processor II': 'exr2', 'X-Processor Pro': 'xprocessor-pro', 'X-Processor 4': 'xprocessor4',
              'X-Processor 5': 'xprocessor5', 'Milbeaut EV9XES': 'c5931', 'unassessed': 'c5931'}
ARM32_EMULATOR_ATTRIBUTES = (
    ('TAG_CPU_NAME', 'cortex-a7'), ('TAG_CPU_ARCH', 10),
    ('TAG_CPU_ARCH_PROFILE', 65), ('TAG_ARM_ISA_USE', 1), ('TAG_ABI_VFP_ARGS', 0),
)


def resolve(identifier):
    try:
        return PROFILES[identifier]
    except KeyError as error:
        raise ValueError(f'no matching-build CPU profile: {identifier}') from error


def for_firmware(entry):
    if 'ARM926EJ-S' in entry.get('cpu', {}).get('isa', '') or 'Milbeaut' in entry.get('cpu', {}).get('uncached_alias_basis', ''):
        return resolve('c5931')
    processor = entry.get('generation', {}).get('processor')
    try:
        profile = resolve(PROCESSORS[processor])
    except KeyError as error:
        raise ValueError(f'no matching-build CPU profile for processor {processor!r}; '
                         'qualify it in decomp/tools/build_cpu.py') from error
    if profile.architecture != entry['cpu']['arch']:
        raise ValueError('CPU profile architecture differs from the registered firmware')
    return profile


def for_emulator_mod(entry):
    """Explicit new-C recipe; matching and diagnostic recipes stay unchanged."""
    stock = for_firmware(entry)
    if stock.identifier != 'xprocessor4':
        raise ValueError('no ARM32 emulator-mod recipe for this processor')
    return CPU('xprocessor4-emulator-mod', stock.architecture,
               'clang-armv7a-elf', stock.flags, stock.defaults,
               ('--target=arm-none-eabi',), ('-flavor', 'gnu', '-m', 'armelf'), 'aapcs32-le')
