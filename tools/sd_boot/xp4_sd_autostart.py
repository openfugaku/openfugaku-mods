"""Build the X-Processor 4 SD autostart patch of internal flash block 0.

At power-on the stock stage one (block 0) sets up DDR and then continues at a
literal address. The patch changes that one literal to a stub placed in the
block's erased tail. The stub loads and verifies a flash-loader card's
ffboot.bin and enters it at RAM 0, or continues at the stock address, so a
camera without a valid card boots as before. Every camera fact comes from the
firmware's sd-autostart.json, resolved through the firmware registry; the
card's ffinit.bin layout comes from the generated recovery loader asset.

    python -m tools.sd_boot.xp4_sd_autostart FIRMWARE_ID --output NEW_DIR

The output directory receives the stock and patched 128 KiB blocks, the stub
and a manifest. No camera I/O.
"""
from __future__ import annotations

import argparse
import hashlib
import io
import json
import struct
import sys
import zlib
from dataclasses import dataclass
from pathlib import Path

from tools import firmware_registry as registry, stock_facts

KIND = 'xp4-sd-autostart'
SOURCE = registry.ROOT / 'firmware/x-processor-4/sd-autostart'
FACTS_NAME = 'sd-autostart.json'
LOADER_LAYOUT = registry.ROOT / 'fujimod/crates/recovery/assets/sd-boot-v1-xp4-loader.generated.json'
OBJECTS = ('sd_autostart', 'sd_autostart_entry')
ERASED = 0xff
CONFIG_WORDS = 16 + 9 + 9
MAX_PADS = 8
ENTRY_MAX = 0xc0
BUILD_ROOT = registry.ROOT / 'out' / 'xp4-sd-autostart'
# What the ROM's SD boot loads first: the config block's word 0 is the load address.
FFINIT_CONFIG_WORDS = 9


def sha(data) -> str:
    return hashlib.sha256(data).hexdigest()


def num(value) -> int:
    return value if isinstance(value, int) else int(value, 0)


def load_facts(firmware_id: str) -> dict:
    """The firmware's SD autostart facts, checked against its registry entry and flash-loader facts."""
    entry = registry.load(firmware_id)
    facts = json.loads(stock_facts.firmware_file(entry, FACTS_NAME).read_text())
    loader = json.loads(stock_facts.firmware_file(entry, 'flash-loader.json').read_text())
    if facts.get('kind') != KIND or facts.get('format_version') != 1 or facts['firmware_id'] != firmware_id:
        raise ValueError(f'{FACTS_NAME} does not describe {firmware_id}')
    if facts['source_sha256'] != entry['source']['sha256'] or facts['source_sha256'] != loader['source_sha256']:
        raise ValueError(f'{FACTS_NAME} identifies other firmware')
    if facts['rom_sha256'] != loader['rom']['sha256']:
        raise ValueError(f'{FACTS_NAME} identifies another boot ROM')
    block = facts['block']
    if num(block['redirect_offset']) & 3 or num(block['stub_offset']) & 3:
        raise ValueError('The redirect word and the stub must be word aligned')
    return facts


def ffinit_config_offset() -> int:
    """Offset of the ffinit_config words inside ffinit.bin, from the generated loader layout."""
    layout = json.loads(LOADER_LAYOUT.read_text())
    return 0x4000 + layout['ffinit']['symbols']['ffinit_config']


def bind_ffboot(ffinit: bytes, ffboot: bytes) -> bytes:
    """Return FFINIT with the supplied FFBOOT length and CRC32 in its configuration."""
    init = bytearray(ffinit)
    struct.pack_into('<2I', init, ffinit_config_offset() + 4, len(ffboot), zlib.crc32(ffboot))
    return bytes(init)


def config_words(facts: dict) -> list[int]:
    """The stub's fm_config words in the order of struct fm_config in sd_autostart.c."""
    rom, sram, card, block = facts['rom'], facts['sram'], facts['card'], facts['block']
    pads_a, pads_b = [num(p) for p in rom['pads_a']], [num(p) for p in rom['pads_b']]
    if len(pads_a) > MAX_PADS or len(pads_b) > MAX_PADS:
        raise ValueError('Too many ROM pads for the stub configuration')
    prefix = num(card['ffinit_prefix_bytes'])
    config_end = ffinit_config_offset() + 4 * FFINIT_CONFIG_WORDS
    if prefix & 3 or prefix < config_end:
        raise ValueError('The ffinit.bin prefix does not cover the ffinit_config words')
    if num(card['ram_dest']) != 0:
        raise ValueError('ffboot.bin is entered at RAM 0: its header sits at 0x100')
    words = [num(sram['stack_top']), num(block['stock_continuation']), num(card['ram_dest']),
             *(num(rom[name]) for name in ('mount', 'open', 'read', 'close', 'clear_workspace',
                                           'pad_a_enable', 'pad_b_enable')),
             num(sram['workspace']), num(sram['crc_table']), num(sram['scratch']), prefix,
             ffinit_config_offset(), num(card['max_ffboot_bytes']),
             len(pads_a), *pads_a, *[0] * (MAX_PADS - len(pads_a)),
             len(pads_b), *pads_b, *[0] * (MAX_PADS - len(pads_b))]
    if len(words) != CONFIG_WORDS:
        raise ValueError('Stub configuration has an unexpected length')
    return words


@dataclass(frozen=True)
class Stub:
    elf: Path
    code: bytes           # entry code followed by the image, ready for flash
    entry_size: int
    config_offset: int    # of fm_config inside `code`
    symbols: dict[str, int]


def _elf(data):
    from elftools.elf.elffile import ELFFile
    return ELFFile(io.BytesIO(data))


def build_stub(facts: dict, root=BUILD_ROOT) -> Stub:
    """Compile and link the stub for `facts`, with its configuration filled in."""
    from decomp.tools import mod_ninja_compile, mod_ninja_link
    from tools.sd_boot import xp4_flash_loader_build as loader_build

    root = Path(root).resolve()
    toolchain = loader_build.tools()
    flags = (*loader_build.FLAGS, '-I', str(SOURCE))
    objects = []
    for name in OBJECTS:
        path = mod_ninja_compile.build_object(
            mod_ninja_compile.ObjectEdge(Path(toolchain.cc), (SOURCE / f'{name}.c').resolve(), flags, ()),
            root=root)
        loader_build.check_object(path)
        objects.append(path)
    block = facts['block']
    flash = num(block['mapped_address']) + num(block['stub_offset'])
    run = num(facts['sram']['run_address'])
    script = SOURCE / 'sd_autostart.ld'
    try:
        linked = mod_ninja_link.build(mod_ninja_link.LinkEdge(
            Path(toolchain.ld), script.resolve(), tuple(objects),
            symbols={'fm_flash_address': flash, 'fm_run_address': run,
                     'fm_max_size': num(block['stub_max_size'])},
            flags=('--gc-sections', '--no-undefined'), inputs=(script.resolve(),)), root=root)
    except Exception as error:
        raise ValueError(f'SD autostart link failed: {getattr(error, "stdout", "")}{getattr(error, "stderr", "")}') from error
    loader_build.check_linked(linked.elf)
    elf = _elf(linked.elf.read_bytes())
    entry, image = elf.get_section_by_name('.entry'), elf.get_section_by_name('.image')
    if entry['sh_addr'] != flash or image['sh_addr'] != run or entry['sh_size'] > ENTRY_MAX:
        raise ValueError('Unexpected SD autostart section layout')
    load = next((s['p_paddr'] for s in elf.iter_segments() if s['p_vaddr'] == run and s['p_filesz']), None)
    if load != flash + entry['sh_size']:
        raise ValueError('The stub image does not follow its entry code in flash')
    symbols = {s.name: s['st_value'] for s in elf.get_section_by_name('.symtab').iter_symbols() if s.name}
    size = next(s['st_size'] for s in elf.get_section_by_name('.symtab').iter_symbols() if s.name == 'fm_config')
    if size != 4 * CONFIG_WORDS or symbols['fm_config'] != run:
        raise ValueError('fm_config does not match the builder layout')
    code = bytearray(entry.data() + image.data())
    config_at = entry['sh_size']
    code[config_at:config_at + size] = struct.pack(f'<{CONFIG_WORDS}I', *config_words(facts))
    if len(code) > num(block['stub_max_size']) or len(code) % 4:
        raise ValueError(f'Stub is {len(code)} bytes')
    return Stub(linked.elf, bytes(code), entry['sh_size'], config_at, symbols)


@dataclass(frozen=True)
class Blocks:
    stock: bytes
    patched: bytes
    uninstalled: bytes    # patched with the stock redirect literal: the stub stays, never entered
    stub: Stub

    def summary(self) -> dict:
        return {name: dict(bytes=len(data), sha256=sha(data), crc32=f'{zlib.crc32(data):08x}')
                for name, data in (('stock', self.stock), ('patched', self.patched),
                                   ('uninstalled', self.uninstalled))}


def check_stock(block: bytes, facts: dict) -> None:
    """Refuse any block 0 that is not the verified stock image with an erased tail."""
    spec = facts['block']
    active, stub_at = num(spec['active_size']), num(spec['stub_offset'])
    if len(block) != num(spec['size']):
        raise ValueError('Block 0 has an unexpected size')
    if sha(block[:active]) != spec['active_sha256']:
        raise ValueError('Block 0 is not the stock stage one of this firmware')
    if stub_at < active or block[active:] != bytes([ERASED]) * (len(block) - active):
        raise ValueError('The stub area of block 0 is not erased')


def patch(stock: bytes, facts: dict, stub: Stub) -> bytes:
    """`stock` with the redirect literal and the stub; nothing else changes."""
    check_stock(stock, facts)
    spec = facts['block']
    redirect, stub_at = num(spec['redirect_offset']), num(spec['stub_offset'])
    if struct.unpack_from('<I', stock, redirect)[0] != num(spec['stock_continuation']):
        raise ValueError('The stage-one redirect literal is not the stock continuation')
    patched = bytearray(stock)
    struct.pack_into('<I', patched, redirect, num(spec['mapped_address']) + stub_at)
    patched[stub_at:stub_at + len(stub.code)] = stub.code
    changed = [i for i, (a, b) in enumerate(zip(stock, patched)) if a != b]
    allowed = set(range(redirect, redirect + 4)) | set(range(stub_at, stub_at + len(stub.code)))
    if not set(changed) <= allowed or len(patched) != len(stock):
        raise ValueError('The patch changed bytes outside the redirect literal and the stub')
    return bytes(patched)


def identify(block: bytes, blocks: Blocks) -> str:
    """'stock', 'patched' or 'uninstalled' for exactly the bytes this builder produces; anything else is refused."""
    for name in ('stock', 'patched', 'uninstalled'):
        if block == getattr(blocks, name):
            return name
    raise ValueError('Block 0 is neither the stock nor an SD autostart image')


def uninstall(patched: bytes, facts: dict) -> bytes:
    """`patched` with the stock redirect literal back and the stub bytes left in place."""
    spec = facts['block']
    redirect = num(spec['redirect_offset'])
    out = bytearray(patched)
    struct.pack_into('<I', out, redirect, num(spec['stock_continuation']))
    return bytes(out)


def release_refusal(firmware_id: str) -> str | None:
    """Why `firmware_id` cannot ship as an X-Processor 4 SD boot v2 release, or None.

    It needs flash-loader facts, which build `ffboot.bin`, and SD autostart facts with an
    `ffinit_flash` section, which build the FFINIT without stage one. A record whose `default_loader` is full is
    not ready for one: its flash loader serves only builds that ask for it."""
    from tools.sd_boot import xp4_flash_loader
    entry = registry.load(firmware_id)
    if entry.get('generation', {}).get('processor') != xp4_flash_loader.PROCESSOR:
        return f'{firmware_id}: not an X-Processor 4 body'
    if not xp4_flash_loader.has_facts(firmware_id):
        return f'{firmware_id}: no XP4 flash-loader record'
    if not xp4_flash_loader.is_default_loader(firmware_id):
        return f'{firmware_id}: its production SD card is the full SD card, not the flash loader'
    if not stock_facts.firmware_file(entry, FACTS_NAME).is_file():
        return f'{firmware_id}: no SD autostart facts'
    try:
        facts = load_facts(firmware_id)
    except (KeyError, ValueError) as error:
        return f'{firmware_id}: {error}'
    if 'ffinit_flash' not in facts:
        return f'{firmware_id}: its SD autostart facts have no ffinit_flash section'
    return None


def stock_block(firmware_id: str) -> bytes:
    """The firmware's stock block 0, checked against its facts: what a rescue SD card writes back."""
    from tools.sd_boot import xp4_flash_loader
    facts = load_facts(firmware_id)
    spec = facts['block']
    block = bytes(xp4_flash_loader.load_stock(firmware_id, mod_target=False).flash(
        num(spec['flash_offset']), num(spec['size'])))
    check_stock(block, facts)
    return block


def build_blocks(firmware_id: str, *, root=BUILD_ROOT) -> Blocks:
    from tools.sd_boot import xp4_flash_loader
    facts = load_facts(firmware_id)
    spec = facts['block']
    stock = xp4_flash_loader.load_stock(firmware_id, mod_target=False).flash(num(spec['flash_offset']), num(spec['size']))
    stub = build_stub(facts, root)
    patched = patch(stock, facts, stub)
    return Blocks(stock, patched, uninstall(patched, facts), stub)


def write(blocks: Blocks, output: Path, firmware_id: str) -> None:
    output.mkdir(parents=True, exist_ok=False)
    (output / 'block0-stock.bin').write_bytes(blocks.stock)
    (output / 'block0-sd-autostart.bin').write_bytes(blocks.patched)
    (output / 'block0-uninstalled.bin').write_bytes(blocks.uninstalled)
    (output / 'stub.bin').write_bytes(blocks.stub.code)
    manifest = dict(kind=KIND, firmware_id=firmware_id, stub_bytes=len(blocks.stub.code),
                    stub_sha256=sha(blocks.stub.code), blocks=blocks.summary())
    (output / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('firmware_id')
    parser.add_argument('--output', type=Path, required=True, help='new directory for the blocks and manifest')
    arguments = parser.parse_args(argv)
    blocks = build_blocks(arguments.firmware_id)
    write(blocks, arguments.output, arguments.firmware_id)
    print(json.dumps(dict(stub_bytes=len(blocks.stub.code), **blocks.summary()), indent=2))
    return 0


if __name__ == '__main__':
    sys.exit(main())
