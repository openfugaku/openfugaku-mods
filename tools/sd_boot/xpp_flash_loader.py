"""Build a stage-2-free XPP SD loader using the registered flash contract.

The card carries our bootstrap and segment hooks. The bootstrap reads installed
stage 2 and verifies its complete digest before patching or executing it.
No camera I/O, compiler discovery, firmware installation or mod compilation.
"""
from __future__ import annotations

import argparse
import io
import json
import os
from pathlib import Path
import struct
import subprocess
import tempfile

from elftools.elf.elffile import ELFFile

from tools import firmware_registry as registry, stock_facts
from toolchains import arm_gnu
from . import xpp_segment_loader as segments

SOURCE = Path(__file__).with_suffix('.c')
FLAGS = ('-mcpu=cortex-a7', '-marm', '-mfloat-abi=soft', '-Os', '-std=c11',
         '-ffreestanding', '-fno-builtin', '-fno-pic', '-fno-pie',
         '-fno-stack-protector', '-fno-unwind-tables', '-fno-asynchronous-unwind-tables',
         '-fno-ident', '-ffunction-sections', '-fdata-sections', '-Wall', '-Wextra', '-Werror')
ENTRY = 'bank2_reader_entry'


def load(firmware_id):
    entry = registry.load(firmware_id)
    path = stock_facts.firmware_file(entry, 'flash-loader.json')
    facts = json.loads(path.read_text())
    if (facts['format_version'] != 1 or facts['firmware_id'] != firmware_id
            or facts['source_sha256'] != entry['source']['sha256']):
        raise ValueError('Flash-loader facts do not identify this registered update')
    return facts


def bindings(facts, segment_facts):
    """Generate bindings, never a firmware byte array or a carried stage-2 image."""
    stage2 = segment_facts['stage2']
    kernel = stage2['kernel_jump']
    values = dict(CTL=facts['controller'], CLOCK=facts['clock'], WINDOW=facts['window'],
                  RESULT=facts['layout']['result'], POLLS=facts['polls'],
                  TRAINING_OFFSET=facts['training_offset'], TRAINING_SIZE=facts['training_size'],
                  STAGE2_SIZE=stage2['size'], STAGE2_OFFSET=facts['stage2_offset'],
                  KERNEL_JUMP=kernel['address'], KERNEL_WORD=kernel['word'],
                  HOOKS=segment_facts['payload']['address'],
                  STAGE2_BRANCH=segments.branch(kernel['address'], segment_facts['payload']['address']))
    # The reader hashes whole SHA-256 blocks and then zeroes from the stage-2 end to the hooks.
    if not 0 < stage2['size'] <= segment_facts['payload']['address'] or stage2['size'] % 64:
        raise ValueError('Stage-2 digest must cover whole 64-byte blocks below the hooks')
    rows = facts['gpio_writes']
    if len(rows) != 7:
        raise ValueError('Flash bootstrap requires seven ordered GPIO writes')
    for i, row in enumerate(rows):
        values[f'GPIO{i}_ADDRESS'], values[f'GPIO{i}_VALUE'] = row['address'], row['value']
    volatile = facts.get('volatile_config')
    if volatile is not None:
        values['VCR_VALUE'] = volatile['value']
        for step in ('wren', 'write', 'status', 'read'):
            for field in ('cmd', 'ctl10', 'ctl20', 'ctl28'):
                values[f'VCR_{step.upper()}_{field.upper()}'] = volatile[step][field]
    lamp = facts.get('progress_lamp')
    if lamp is not None:
        values.update(LAMP_PORT=lamp['port'], LAMP_GREEN=lamp['green'], LAMP_RED=lamp['red'])
    if any(type(v) is not int or not 0 <= v <= 0xffffffff for v in values.values()):
        raise ValueError('Flash bindings must be unsigned 32-bit integers')
    digest = bytes.fromhex(stage2['sha256'])
    if len(digest) != 32:
        raise ValueError('Stage-2 digest must contain eight SHA-256 words')
    header = '/* Generated from the checked firmware facts; do not edit. */\n'
    header += ''.join(f'#define {name} {value:#x}u\n' for name, value in values.items())
    header += '#define EXPECTED_HASH_WORDS {' + ','.join(
        f'{value:#x}u' for value in struct.unpack('>8I', digest)) + '}\n'
    return header


def checked_toolchain(directory, facts):
    if directory is None:
        raise ValueError('Supply --toolchain BIN_DIRECTORY for pinned Arm GNU 13.2.Rel1')
    directory = Path(directory).resolve()
    arm_gnu.verified_files(directory, facts['compiler']['files'])
    return directory


def compile_reader(facts, segment_facts, *, toolchain):
    if 'volatile_config' in facts:
        raise ValueError('This bootstrap has no volatile flash setup; use xpp_sd_boot_v2_loader')
    directory = checked_toolchain(toolchain, facts)
    reader, end = facts['layout']['reader'], segment_facts['payload']['end']
    if reader % 4 or reader >= end:
        raise ValueError('Invalid flash reader reservation')
    script = (f'ENTRY({ENTRY})\nSECTIONS {{\n . = {reader:#x};\n'
              f' .text : {{ *(.text.{ENTRY}) *(.text*) *(.rodata*) }}\n'
              ' .data : { *(.data*) }\n .bss : { *(.bss*) *(COMMON) }\n'
              ' .unexpected : { *(.glue_7*) *(.vfp11_veneer) *(.v4_bx) *(.iplt) *(.rel.iplt) *(.igot.plt) }\n'
              ' ASSERT(SIZEOF(.unexpected) == 0, "unexpected linker stubs")\n'
              ' /DISCARD/ : { *(.ARM.attributes) *(.comment) *(.note.GNU-stack) }\n}\n')
    environment = {k: v for k, v in os.environ.items() if k not in (
        'GCC_EXEC_PREFIX', 'COMPILER_PATH', 'LIBRARY_PATH', 'CPATH', 'C_INCLUDE_PATH',
        'CPLUS_INCLUDE_PATH', 'OBJC_INCLUDE_PATH')}
    environment.update(LC_ALL='C', SOURCE_DATE_EPOCH='0')

    def run(name, *args):
        result = subprocess.run([str(directory / ('arm-none-eabi-' + name)), *map(str, args)],
                                cwd=root, env=environment, capture_output=True, text=True)
        if result.returncode:
            raise ValueError(f'Flash bootstrap {name} failed: {result.stderr.strip()}')
        return result.stdout

    header = bindings(facts, segment_facts)
    with tempfile.TemporaryDirectory(prefix='xpp-flash-loader-') as temporary:
        root = Path(temporary)
        (root / 'flash-bindings.generated.h').write_text(header)
        (root / 'payload.ld').write_text(script)
        run('gcc', *FLAGS, '-nostdinc', '-B' + str(directory.parent / 'arm-none-eabi/bin') + '/',
            '-I', root, '-c', SOURCE.resolve(), '-o', 'payload.o')
        if run('nm', '-u', 'payload.o').strip():
            raise ValueError('Bootstrap may not call external firmware or runtime symbols')
        obj = ELFFile(io.BytesIO((root / 'payload.o').read_bytes()))
        for section in obj.iter_sections():
            if section['sh_flags'] & 2 and section['sh_size'] and not section.name.startswith(('.text', '.rodata')):
                raise ValueError('Unexpected allocated bootstrap object section')
        run('ld', '--no-undefined', '--orphan-handling=error', '-T', 'payload.ld',
            '-Map=payload.map', '-o', 'payload.elf', 'payload.o')
        elf = ELFFile(io.BytesIO((root / 'payload.elf').read_bytes()))
        allocated = [s for s in elf.iter_sections() if s['sh_flags'] & 2 and s['sh_size']]
        if (elf['e_machine'] != 'EM_ARM' or elf['e_entry'] != reader or len(allocated) != 1
                or allocated[0].name != '.text' or allocated[0]['sh_addr'] != reader
                or allocated[0]['sh_size'] > end - reader - 64
                or any(s['sh_type'] in ('SHT_REL', 'SHT_RELA') and s.num_relocations()
                       for s in elf.iter_sections())):
            raise ValueError('Invalid bootstrap ELF architecture, sections, entry or extent')
        run('objcopy', '-O', 'binary', 'payload.elf', 'payload.bin')
        code = (root / 'payload.bin').read_bytes()
        provenance = dict(compiler=run('gcc', '--version').splitlines()[0], flags=list(FLAGS),
                          tool_hashes=arm_gnu.verified_files(directory, facts['compiler']['files']),
                          source_sha256=segments.image.sha(SOURCE.read_bytes()),
                          bindings_sha256=segments.image.sha(header.encode()), linker_script=script,
                          code_sha256=segments.image.sha(code))
    return code, provenance


def const(register, value):
    return f'movw {register}, #{value & 0xffff}\nmovt {register}, #{value >> 16}'


def transport(reader, hooks, facts, segment_facts, *, toolchain):
    """Relocate code, return and hooks before the low-file stage-2 copy overwrites them."""
    layout = facts['layout']
    base, hook_base, end = layout['reader'], segment_facts['payload']['address'], segment_facts['payload']['end']
    body_at, result, stack_low = layout['file_body'], layout['result'], layout['stack_low']
    if (not reader or not hooks or len(reader) % 4 or len(hooks) % 4
            or any(value % 4 for value in (base, hook_base, end, result, stack_low))
            or not segment_facts['stage2']['size'] <= hook_base < hook_base + len(hooks) <= result
            or not result + layout['result_size'] <= stack_low < base < end
            or body_at < 4 or body_at % 4 or layout['sector_size'] != 512):
        raise ValueError('Invalid or overlapping flash-loader layout')
    high_return = base + len(reader)
    reset_entry = facts['reset_entry']
    if not 0 <= reset_entry < segment_facts['stage2']['size'] or reset_entry % 4:
        raise ValueError('Invalid stage-2 reset entry')
    continuation = segments.assemble(f'''
        cmp r0, #1
        bne hang
        dsb sy
        mov r0, #0
        mcr p15, 0, r0, c7, c1, 0
        mcr p15, 0, r0, c7, c1, 6
        dsb sy
        isb sy
        mov r12, #{reset_entry}
        bx r12
    hang: b hang
    ''', high_return, toolchain)
    body = reader + continuation
    if base + len(body) > end:
        raise ValueError('Flash reader exceeds its reservation')
    stub = segments.assemble(f'''
        cpsid if
        mrc p15, 0, r0, c0, c0, 5
        and r0, r0, #3
        cmp r0, #0
        bne hang
        mrc p15, 0, r0, c1, c0, 0
        tst r0, #5
        bne hang
        {const('r0', body_at)}
        {const('r1', base)}
        {const('r2', len(body))}
        bl copy
        {const('r0', body_at + len(body))}
        {const('r1', hook_base)}
        {const('r2', len(hooks))}
        bl copy
        dsb sy
        mov r0, #0
        mcr p15, 0, r0, c7, c1, 0
        mcr p15, 0, r0, c7, c1, 6
        dsb sy
        isb sy
        {const('sp', base)}
        {const('lr', high_return)}
        {const('r12', base)}
        bx r12
    copy:
        ldr r3, [r0], #4
        str r3, [r1], #4
        subs r2, r2, #4
        bne copy
        bx lr
    hang: b hang
    ''', 0, toolchain)
    if len(stub) > body_at:
        raise ValueError('Flash relocation stub exceeds its file reservation')
    data = stub + bytes(body_at - len(stub)) + body + hooks
    data += bytes(-len(data) % layout['sector_size'])
    return data, dict(reader=[base, base + len(body)], stack=[stack_low, base],
                      result=[result, result + layout['result_size']],
                      hooks=[hook_base, hook_base + len(hooks)], high_return=high_return,
                      stub_size=len(stub), reader_file_offset=body_at,
                      hooks_file_offset=body_at + len(body))


def from_card(firmware_id, card, *, toolchain):
    facts = load(firmware_id)
    segment_facts, _, _, _ = segments.load(firmware_id)
    # Validate the compiler before any assembly; never use a compiler from PATH.
    directory = checked_toolchain(toolchain, facts)
    files, manifest = segments.from_card(firmware_id, card, toolchain=directory)
    canonical = files['ffboot.bin']
    code, provenance = compile_reader(facts, segment_facts, toolchain=directory)
    data, layout = transport(code, canonical[segment_facts['payload']['address']:],
                             facts, segment_facts, toolchain=directory)
    files['ffboot.bin'] = data
    reference = facts['accepted_reference']
    exact = (len(data) == reference['ffboot_size']
             and segments.image.sha(data) == reference['ffboot_sha256']
             and segments.image.sha(canonical) == reference['handoff_sha256']
             and manifest['resident_stock_sha256'] == reference['resident_stock_sha256']
             and manifest['resident_modded_sha256'] == reference['resident_modded_sha256']
             and segments.image.sha(files.get('FFSERV.BIN', b'')) == reference['module_sha256'])
    manifest.update(kind='stage2-free', includes_stock_stage2=False,
                    builder_sha256=segments.image.sha(Path(__file__).read_bytes()),
                    segment_builder_sha256=segments.image.sha(Path(segments.__file__).read_bytes()),
                    flash_facts_sha256=segments.image.sha(json.dumps(facts, sort_keys=True).encode()),
                    stage2_sha256=segment_facts['stage2']['sha256'],
                    handoff_sha256=segments.image.sha(canonical), compiler=provenance, layout=layout,
                    exact_camera_reference=exact,
                    qualification='Exact accepted artifact reproduced; no new camera trial' if exact else
                    'New artifact: physical acceptance and full boot audit not established')
    return files, manifest


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('firmware_id')
    parser.add_argument('--from-card', type=Path, required=True, help='Audited full resident input')
    parser.add_argument('--toolchain', type=Path, required=True, help='Pinned Arm GNU 13.2.Rel1 bin directory')
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    if args.output.exists():
        parser.error('Output directory must be fresh')
    files, manifest = from_card(args.firmware_id, args.from_card, toolchain=args.toolchain)
    manifest['files'] = {n: dict(bytes=len(b), sha256=segments.image.sha(b)) for n, b in files.items()}
    args.output.mkdir(parents=True, exist_ok=False)
    for name, data in files.items():
        (args.output / name).write_bytes(data)
    (args.output / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    print(json.dumps(manifest['files'], indent=2))


if __name__ == '__main__':
    main()
