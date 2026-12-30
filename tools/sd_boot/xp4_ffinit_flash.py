"""Build an X-Processor 4 ffinit.bin that carries no stage one (SD boot v2 install card).

The v1 FFINIT carries a copy of the update's stage-one DDR setup. This one has the boot ROM
load the camera's own stage one from internal flash, as a normal power-on does, and takes over
where stage one continues (firmware/x-processor-4/sd-boot-v2-ffinit). It then loads ffboot.bin
with the SD autostart stub's loader. The file keeps the v1 layout's ffinit_config words, so the
installed SD autostart reads the same ffboot.bin length and CRC32 from it.

    python -m tools.sd_boot.xp4_ffinit_flash FIRMWARE_ID FFBOOT_BIN OUTPUT_FFINIT_BIN

Every camera fact comes from the firmware's sd-autostart.json (section `ffinit_flash`).
"""
from __future__ import annotations

import argparse
import struct
import sys
import zlib
from dataclasses import dataclass
from pathlib import Path

from tools import firmware_registry as registry
from tools.sd_boot import xp4_sd_autostart as autostart

SOURCE = registry.ROOT / 'firmware/x-processor-4/sd-boot-v2-ffinit'
OBJECTS = ((SOURCE, 'ffinit_flash'), (SOURCE, 'ffinit_flash_entry'), (autostart.SOURCE, 'sd_autostart'))
BUILD_ROOT = registry.ROOT / 'out' / 'xp4-ffinit-flash'
FLASH_CONFIG_WORDS = 6
LDR_LR_PC_60, BX_LR = 0xe59fe060, 0xe12fff1e
# The SD autostart stub's loader reads ffinit.bin's config words 0..2: load address, ffboot.bin
# length and CRC32. The v1 layout has nine.
FFINIT_CONFIG_WORDS = autostart.FFINIT_CONFIG_WORDS
num = autostart.num


@dataclass(frozen=True)
class Image:
    code: bytes        # the file without the ffinit_config words filled
    symbols: dict[str, int]
    facts: dict


def layout(facts: dict) -> dict[str, int]:
    """SRAM addresses of the image, checked against the stage-one copy and the ffinit.bin prefix."""
    flash, block, card = facts['ffinit_flash'], facts['block'], facts['card']
    load, run = num(flash['sram_load']), num(flash['sram_load']) + num(flash['image_offset'])
    stage_one = num(flash['stage_one_offset'])
    redirect = num(block['redirect_offset'])
    config = autostart.ffinit_config_offset()
    if config + 4 * FFINIT_CONFIG_WORDS > num(card['ffinit_prefix_bytes']):
        raise ValueError('The ffinit_config words lie beyond the prefix the SD autostart reads')
    if not stage_one <= redirect - 0x68 < redirect < stage_one + num(flash['stage_one_reserved']):
        raise ValueError('The continuation literal lies outside the stage-one copy')
    if num(flash['stage_one_reserved']) > num(flash['image_offset']):
        raise ValueError('The image overlaps the stage-one copy or its stack')
    return dict(load=load, run=run, config=config,
                return_code=load + redirect - 0x68 - stage_one, literal=load + redirect - stage_one)


def check_stage_one(facts: dict, block: bytes) -> None:
    """The stock block's program length and hand-off code fit this FFINIT."""
    flash, b = facts['ffinit_flash'], facts['block']
    stage_one, redirect = num(flash['stage_one_offset']), num(b['redirect_offset'])
    length = struct.unpack_from('<I', block, 0x10)[0]
    if stage_one + length > num(b['active_size']) or length > num(flash['stage_one_reserved']) - 0x400:
        raise ValueError(f'Stage one copies {length:#x} bytes: more than this FFINIT leaves it')
    if struct.unpack_from('<2I', block, redirect - 0x68) != (LDR_LR_PC_60, BX_LR):
        raise ValueError('Stage one does not continue through ldr lr, [pc, #0x60]; bx lr')
    if struct.unpack_from('<I', block, redirect)[0] != num(b['stock_continuation']):
        raise ValueError('The continuation literal is not the stock one')


def flash_config_words(facts: dict) -> list[int]:
    flash, block = facts['ffinit_flash'], facts['block']
    places = layout(facts)
    return [num(flash['rom_load_serial_flash']), num(flash['flash_mode']), places['return_code'],
            places['literal'], num(block['stock_continuation']),
            num(block['mapped_address']) + num(block['stub_offset'])]


def build_image(facts: dict, root=BUILD_ROOT) -> Image:
    from decomp.tools import mod_ninja_compile, mod_ninja_link
    from tools.sd_boot import xp4_flash_loader_build as loader_build

    root = Path(root).resolve()
    places = layout(facts)
    toolchain = loader_build.tools()
    objects = []
    for directory, name in OBJECTS:
        flags = (*loader_build.FLAGS, '-I', str(directory))
        path = mod_ninja_compile.build_object(
            mod_ninja_compile.ObjectEdge(Path(toolchain.cc), (directory / f'{name}.c').resolve(), flags, ()),
            root=root)
        loader_build.check_object(path)
        objects.append(path)
    script = SOURCE / 'ffinit_flash.ld'
    try:
        linked = mod_ninja_link.build(mod_ninja_link.LinkEdge(
            Path(toolchain.ld), script.resolve(), tuple(objects),
            symbols={'ffinit_flash_load': places['load'], 'ffinit_flash_run': places['run'],
                     'ffinit_flash_config_offset': places['config'],
                     'ffinit_flash_stage_one': places['load']},
            flags=('--gc-sections', '--no-undefined'), inputs=(script.resolve(),)), root=root)
    except Exception as error:
        raise ValueError(f'FFINIT link failed: {getattr(error, "stdout", "")}{getattr(error, "stderr", "")}') from error
    loader_build.check_linked(linked.elf)
    elf = autostart._elf(linked.elf.read_bytes())
    vector, image = elf.get_section_by_name('.vector'), elf.get_section_by_name('.image')
    if vector['sh_addr'] != places['load'] or vector['sh_size'] != 4 or image['sh_addr'] != places['run']:
        raise ValueError('Unexpected FFINIT section layout')
    table = elf.get_section_by_name('.symtab')
    symbols = {s.name: s['st_value'] for s in table.iter_symbols() if s.name}
    sizes = {s.name: s['st_size'] for s in table.iter_symbols() if s.name}
    code = bytearray(places['config'])
    code[0:4] = vector.data()
    offset = places['run'] - places['load']
    code[offset:offset + image['sh_size']] = image.data()
    for name, words in (('fm_config', autostart.config_words(facts)),
                        ('ffinit_flash_config', flash_config_words(facts))):
        if sizes[name] != 4 * len(words):
            raise ValueError(f'{name} does not match the builder layout')
        at = symbols[name] - places['load']
        code[at:at + sizes[name]] = struct.pack(f'<{len(words)}I', *words)
    return Image(bytes(code), symbols, facts)


def ffinit(image: Image, ffboot: bytes) -> bytes:
    """ffinit.bin for this ffboot.bin: the image, then the ffinit_config words, padded to the prefix."""
    card = image.facts['card']
    if len(ffboot) & 3 or not 0x120 <= len(ffboot) <= num(card['max_ffboot_bytes']):
        raise ValueError(f'ffboot.bin is {len(ffboot)} bytes')
    words = [num(card['ram_dest']), len(ffboot), zlib.crc32(ffboot)] + [0] * (FFINIT_CONFIG_WORDS - 3)
    out = bytearray(image.code)
    out += struct.pack(f'<{FFINIT_CONFIG_WORDS}I', *words)
    out += bytes(num(card['ffinit_prefix_bytes']) - len(out))
    return bytes(out)


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('firmware_id')
    parser.add_argument('ffboot', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args(argv)
    facts = autostart.load_facts(args.firmware_id)
    check_stage_one(facts, stock_block(args.firmware_id))
    data = ffinit(build_image(facts), args.ffboot.read_bytes())
    args.output.write_bytes(data)
    print(f'{args.output}: {len(data)} bytes, CRC32 {zlib.crc32(data):08x}')
    return 0


def stock_block(firmware_id: str) -> bytes:
    from tools.sd_boot import xp4_flash_loader
    return bytes(xp4_flash_loader.load_stock(firmware_id, mod_target=False).flash(0, 0x20000))


if __name__ == '__main__':
    sys.exit(main())
