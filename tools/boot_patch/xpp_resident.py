"""Pinned Cortex-A7 resident link through the shared Ninja graph."""
import re
import subprocess

from elftools.elf.elffile import ELFFile

from tools.boot_patch.build import BuildError
from tools.boot_patch import format as fmt


def check_alignment(attributes, disassembly):
    """Inspect object attributes and immediate accesses; registers need caller alignment."""
    if 'Tag_CPU_unaligned_access' in attributes:
        raise BuildError('object permits unaligned access')
    condition = r'(?:eq|ne|cs|cc|mi|pl|vs|vc|hi|ls|ge|lt|gt|le|al)?'
    operation = re.compile(r'^(?:ldr|str)(sb|sh|b|h|d)?' + condition + r'$')
    for line in disassembly.splitlines():
        instruction = re.match(r'^\s*[0-9a-f]+:\s+[0-9a-f]{8}\s+(\w+)\s+(.*)$', line)
        if not instruction:
            continue
        mnemonic, operands = instruction.groups()
        if mnemonic.startswith(('vldr', 'vstr')):
            raise BuildError('unexpected floating-point access')
        match = operation.fullmatch(mnemonic)
        if not match:
            continue
        width = {None: 4, 'b': 1, 'sb': 1, 'h': 2, 'sh': 2, 'd': 8}[match[1]]
        address = operands.split(';', 1)[0].split('[', 1)
        if len(address) != 2:
            raise BuildError('unrecognized load/store address: ' + line)
        for immediate in re.findall(r'(?:^\w+,|\],)\s*#(-?(?:0x[0-9a-f]+|[0-9]+))', address[1]):
            if int(immediate, 0) % width:
                raise BuildError('misaligned immediate: ' + line)


def link(address, firmware_id):
    from tools import firmware_registry as registry
    from tools.sd_boot import xpp_flash_loader as flash
    from toolchains import arm_gnu
    from decomp.tools.mod_ninja_compile import ObjectEdge, build_object
    from decomp.tools.mod_ninja_link import LinkEdge, build
    from decomp.tools.ninja_graph import write_if_changed

    root = registry.ROOT
    directory = flash.checked_toolchain(arm_gnu.bin_directory(root), flash.load(firmware_id))
    libs = root / 'decomp/mods/lib'
    component = libs / 'patching'
    output = root / 'out/boot-patch/xpp-resident'
    includes = (component / 'include', component.parent / 'boot-patch-format/include',
                component.parent / 'caches/include', libs / 'libc/include', libs / 'restart/include',
                libs / 'boot-handoff/include', libs / 'word-access/include')
    flags = (*flash.FLAGS, '-mno-unaligned-access',
             *(arg for path in includes for arg in ('-I', str(path))))
    sources = (component / 'camera/resident.c', component.parent / 'caches/xpp/boot/cache_armv7a.c',
               libs / 'word-access/word_access.c', libs / 'restart/xpp/park.c')
    objects = []
    for source in sources:
        obj = build_object(ObjectEdge(directory / 'arm-none-eabi-gcc', source, flags), root=output)
        def inspect(tool, *args):
            return subprocess.check_output([directory / ('arm-none-eabi-' + tool), *args, obj],
                                           text=True, timeout=30)
        check_alignment(inspect('readelf', '-A'), inspect('objdump', '-d'))
        objects.append(obj)
    output.mkdir(parents=True, exist_ok=True)
    script = output / f'resident-{address:08x}.ld'
    write_if_changed(script, 'ENTRY(fm_boot_patch_apply_group)\nSECTIONS {\n'
        f' fm_boot_patch_resident = {address:#x};\n . = {address + fmt.RESIDENT_DATA_OFFSET:#x};\n'
        ' .text : { *(.text*) *(.rodata*) }\n .data : { *(.data*) }\n'
        ' .bss : { *(.bss*) *(COMMON) }\n}\n')
    result = build(LinkEdge(directory / 'arm-none-eabi-ld', script, tuple(objects),
                             flags=('--gc-sections', '--no-undefined')), root=output)
    with result.elf.open('rb') as stream:
        elf = ELFFile(stream)
        symbols = {s.name: s['st_value'] for s in elf.get_section_by_name('.symtab').iter_symbols()}
        if symbols.get('fm_boot_patch_resident') != address:
            raise BuildError('resident header linked at the wrong address')
        code = bytearray()
        for section in elf.iter_sections():
            if not section['sh_flags'] & 2 or not section['sh_size']:
                continue
            start = section['sh_addr'] - address - fmt.RESIDENT_DATA_OFFSET
            if start < len(code) or section['sh_type'] == 'SHT_NOBITS' or section['sh_flags'] & 1:
                raise BuildError('resident has overlapping, writable or uninitialized storage')
            code.extend(bytes(start - len(code)))
            code.extend(section.data())
        return bytes(code), symbols['fm_boot_patch_apply_group'] - address, symbols['fm_camera_restart'] - address
