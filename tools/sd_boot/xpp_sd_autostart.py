"""Build offline X-Processor Pro SD autostart blocks and SD card manifests."""

import argparse
from dataclasses import dataclass
import hashlib
import json
import os
from pathlib import Path
import struct
import zlib

from decomp.tools.mod_ninja_compile import ObjectEdge, build_object
from decomp.tools.mod_ninja_link import LinkEdge, build as link
from decomp.tools.ninja_graph import write_if_changed
from tools import firmware_registry as registry, stock_facts
from tools.firmware_bytes import read_inverted
from tools.sd_boot import xpp_flash_loader as flash, xpp_sd_boot_v2_loader as loader
from toolchains import arm_gnu

KIND = 'xpp-sd-autostart'
COMPONENT = registry.ROOT / 'firmware/x-processor-pro/sd-autostart'
BUILD = registry.ROOT / 'out/xpp-sd-autostart'
SUBSECTOR = 0x1000
MANIFEST_NAME = 'FFAUTO.BIN'


def load_facts(firmware_id):
    entry = registry.load(firmware_id)
    facts = json.loads(stock_facts.firmware_file(entry, 'sd-autostart.json').read_text())
    flash_facts = flash.load(firmware_id)
    if (facts['kind'], facts['format_version'], facts['firmware_id'], facts['source_sha256']) != (
            KIND, 1, firmware_id, entry['source']['sha256']):
        raise ValueError('Autostart facts identify another firmware')
    stage1 = facts['stage1']
    loader.check_boot_rom(entry, facts['rom_sha256'], (
        facts['rom']['handoff'], stage1['pmu_start'], stage1['pmu_stop'], stage1['pmu_read']))
    block = facts['block']
    if (block['size'] != flash_facts['stage2_offset'] or block['mapped_address'] != flash_facts['window']
            or block['stub_offset'] % SUBSECTOR
            or block['stub_max_size'] not in (SUBSECTOR, 2 * SUBSECTOR)
            or not 0 <= block['redirect_offset'] <= block['active_size'] - 4
            or not block['active_size'] <= block['stub_offset'] <= block['size'] - block['stub_max_size']):
        raise ValueError('Invalid autostart block layout')
    return facts


def copy_loop(facts):
    """Whether the redirect is the stage-2 copy loop's `bne`, reachable by clearing bits only."""
    return facts['block'].get('redirect_kind') == 'copy-loop'


def sd_card_manifest(boot, facts):
    length = len(boot)
    if not 0x120 <= length <= facts['sd_card']['max_ffboot_bytes'] or length % 4:
        raise ValueError('Unsupported ffboot.bin length for SD autostart')
    return struct.pack('<4sIII', b'FMAS', 1, length, zlib.crc32(boot))


def _header(facts):
    rom, sram, sd_card = (facts[name] for name in ('rom', 'sram', 'sd_card'))
    stage1 = facts['stage1']
    detect = sd_card['detect']
    return f'''/* Generated from checked autostart facts. */
#define FM_SD_STATE {rom['sd_state']:#x}u
#define FM_SD_HOST {rom['sd_host']:#x}u
#define FM_SD_GPIO {rom['sd_gpio']:#x}u
#define FM_SD_GPIO_MASK {rom['sd_gpio_mask']:#x}u
#define FM_SD_DETECT {detect['input']:#x}u
#define FM_SD_DETECT_MASK {detect['mask']:#x}u
#define FM_SD_DETECT_ABSENT {detect['absent']:#x}u
#define FM_BOUNCE {sram['bounce']:#x}u
#define FM_RAM_DEST {sd_card['ram_dest']:#x}u
#define FM_MAX_LENGTH {sd_card['max_ffboot_bytes']:#x}u
#define FM_SD_MUX {rom['sd_mux']['address']:#x}u
#define FM_SD_MUX_MASK {rom['sd_mux']['mask']:#x}u
#define FM_SD_GATE {rom['sd_gate']['address']:#x}u
#define FM_SD_GATE_MASK {rom['sd_gate']['mask']:#x}u
#define FM_PMU_START {stage1['pmu_start']:#x}u
#define FM_PMU_STOP {stage1['pmu_stop']:#x}u
#define FM_PMU_READ {stage1['pmu_read']:#x}u
#define FM_CPU_HZ {stage1['cpu_hz']}u
#define FM_MARKER_ADDRESS {stage1['marker_address']:#x}u
'''


def build_stub(facts, root):
    root = Path(root).resolve()
    root.mkdir(parents=True, exist_ok=True)
    firmware_id = facts['firmware_id']
    compiler = os.environ.get('XPP_SEGMENT_LOADER_TOOLCHAIN') or arm_gnu.bin_directory(registry.ROOT)
    directory = flash.checked_toolchain(compiler, flash.load(firmware_id))
    header = root / 'autostart_bindings.generated.h'
    write_if_changed(header, _header(facts))
    gcc = directory / 'arm-none-eabi-gcc'
    entry = build_object(ObjectEdge(gcc, COMPONENT / 'sd_autostart_entry.c',
                                    flash.FLAGS, ()), root=root)
    code = build_object(ObjectEdge(gcc, COMPONENT / 'sd_autostart.c',
                                   (*flash.FLAGS, '-mthumb', '-mno-unaligned-access', '-I', str(root)),
                                   (header,)), root=root)
    block = facts['block']
    address = block['mapped_address'] + block['stub_offset']
    if copy_loop(facts):
        # The stock copy loop now leads here, so the stub carries its own stage-2 copy.
        copy = block['stage2_copy']
        objects = (build_object(ObjectEdge(gcc, COMPONENT / 'copy_loop_entry.S', (
            *flash.FLAGS, *(f'-DFM_COPY_{name.upper()}={value:#x}' for name, value in copy.items())), ()),
            root=root), entry, code)
        stock_copy = {}
    else:
        objects, stock_copy = (entry, code), dict(fm_stock_copy=block['stock_copy'])
    linked = link(LinkEdge(directory / 'arm-none-eabi-ld', COMPONENT / 'sd_autostart.ld', objects,
                           symbols=dict(fm_flash_address=address, fm_max_size=block['stub_max_size'],
                                        fm_stack_top=facts['sram']['stack_top'], **stock_copy,
                                        fm_rom_handoff=facts['rom']['handoff']),
                           flags=('--gc-sections', '--no-undefined')), root=root)
    base, stub, elf = loader.elf_bytes(linked.elf)
    if (base != address or (not copy_loop(facts) and elf['e_entry'] != address) or not 0 < len(stub) <= block['stub_max_size']
            or len(stub) % 4):
        raise ValueError('Unexpected autostart stub image')
    return stub


def stock_block(facts):
    entry = registry.load(facts['firmware_id'])
    mapping = json.loads(stock_facts.firmware_file(entry, 'update-load-map.json').read_text())
    if mapping['firmware_sha256'] != facts['source_sha256']:
        raise ValueError('Load map identifies another firmware')
    load_map = mapping['facts']['load_map']['value']
    if 'payloads' in load_map:
        offsets = [p['facts']['load_map']['value']['flash_dat_bias'] for p in load_map['payloads']]
        blocks = [read_inverted(registry.source_path(entry), sha256=facts['source_sha256'],
                                size=entry['source']['size'], offset=off, length=facts['block']['size'])
                  for off in offsets]
        if len(set(blocks)) != 1:
            raise ValueError('Multi-payload firmware has differing autostart blocks')
        return blocks[0]
    offset = load_map['flash_dat_bias']
    return read_inverted(registry.source_path(entry), sha256=facts['source_sha256'],
                         size=entry['source']['size'], offset=offset, length=facts['block']['size'])


def patch(stock, facts, stub):
    block = facts['block']
    active, start = block['active_size'], block['stub_offset']
    if len(stock) != block['size'] or hashlib.sha256(stock[:active]).hexdigest() != block['active_sha256']:
        raise ValueError('Block 0 does not match the stock active prefix')
    if stock[active:] != b'\xff' * (len(stock) - active):
        raise ValueError('Block 0 erased area is occupied')
    if not 0 < len(stub) <= block['stub_max_size'] or len(stub) % 4:
        raise ValueError('Invalid autostart stub length')
    redirect = block['redirect_offset']
    base = block['mapped_address']
    old = struct.unpack_from('<I', stock, redirect)[0]
    if copy_loop(facts):
        # bne, back to the ldm three instructions earlier.
        if old != 0x1afffffb:
            raise ValueError('Block 0 does not end the stock copy loop here')
        new = flash.segments.branch(base + redirect, base + start) & 0x0fffffff | 0x10000000
        if old & new != new:
            raise ValueError('The redirect would need an erase')
    else:
        if old != flash.segments.branch(base + redirect, block['stock_copy'], link=True):
            raise ValueError('Block 0 does not call the stock copy')
        new = flash.segments.branch(base + redirect, base + start, link=True)
    result = bytearray(stock)
    struct.pack_into('<I', result, redirect, new)
    result[start:start + len(stub)] = stub
    return bytes(result)


@dataclass(frozen=True)
class Blocks:
    stock: bytes
    patched: bytes
    stub: bytes
    uninstalled: bytes


def identify(block, blocks):
    if block == blocks.stock:
        return 'stock'
    if block == blocks.patched:
        return 'patched'
    if block == blocks.uninstalled:
        return 'uninstalled'
    raise ValueError('Block 0 does not match an exact autostart image')


def build_blocks(firmware_id, *, root=BUILD):
    facts = load_facts(firmware_id)
    stock = stock_block(facts)
    stub = build_stub(facts, Path(root) / firmware_id)
    patched = patch(stock, facts, stub)
    if copy_loop(facts):
        # Clear the entry branch's offset: it then reaches the stub's own stage-2 copy.
        start = facts['block']['stub_offset']
        uninstalled = patched[:start] + struct.pack('<I', 0xea000000) + patched[start + 4:]
        if any(new & ~old for old, new in zip(patched, uninstalled)):
            raise ValueError('The removal would need an erase')
        return Blocks(stock, patched, stub, uninstalled)
    redirect = facts['block']['redirect_offset']
    # Restore the stock branch without erasing the subsector containing the stub.
    uninstalled = patched[:redirect] + stock[redirect:redirect + 4] + patched[redirect + 4:]
    return Blocks(stock, patched, stub, uninstalled)


def _digest(data):
    return dict(bytes=len(data), sha256=hashlib.sha256(data).hexdigest(), crc32=f'{zlib.crc32(data):08x}')


def write(blocks, output, firmware_id):
    output.mkdir(parents=True, exist_ok=False)
    records = {}
    for kind, data, filename in (
        ('stock', blocks.stock, 'block0-stock.bin'),
        ('patched', blocks.patched, 'block0-sd-autostart.bin'),
        ('uninstalled', blocks.uninstalled, 'block0-uninstalled.bin'),
    ):
        (output / filename).write_bytes(data)
        records[kind] = {**_digest(data), 'subsectors': [
            dict(offset=offset, **_digest(data[offset:offset + SUBSECTOR]))
            for offset in range(0, len(data), SUBSECTOR)]}
    (output / 'stub.bin').write_bytes(blocks.stub)
    manifest = dict(kind=KIND, format_version=1, firmware_id=firmware_id,
                    stub=_digest(blocks.stub), blocks=records)
    (output / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')


def build_recovery_card(firmware_id, output):
    """Build the chord-bootable resident image with only the restore command."""
    from decomp.tools.mod_ninja_xpp import Request, build
    from tools.sd_boot import xpp_mods

    if firmware_id != 'xt20-211':
        raise ValueError('The resident autostart recovery card is only available for X-T20 2.11')
    if output.exists():
        raise ValueError('Recovery card output must be fresh')
    generation = build(Request(('sd-autostart',), target=firmware_id, require_all=True,
                               options=(
                                   ('sd-autostart', (('FM_SD_AUTOSTART_RECOVERY_ONLY', 1),)),
                               )))
    manifest = json.loads((generation / 'manifest.json').read_text())
    if 'xpp_autostart_restore' not in manifest['symbols'] or 'xpp_autostart_automatic' in manifest['symbols']:
        raise ValueError('Autostart recovery build does not contain the expected restore-only menu')
    return xpp_mods.compose_card(firmware_id, generation, output)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('firmware_id')
    parser.add_argument('--output', required=True, type=Path)
    parser.add_argument('--recovery-card', action='store_true',
                        help='build the resident SD card for stock boot restoration')
    args = parser.parse_args(argv)
    if args.recovery_card:
        build_recovery_card(args.firmware_id, args.output)
    else:
        write(build_blocks(args.firmware_id), args.output, args.firmware_id)
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
