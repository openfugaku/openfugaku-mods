"""Patch the EXR II NAND bootloader into a registered firmware's stage-1 blocks.

The bootloader image is compiled by tools/sd-card-loaders. This builder applies the
generated catalog facts for a firmware (`sd-boot-v2-autostart.generated.json`, produced by
`tools.bringup.sd_boot_v2_autostart_catalog` from the update and boot ROM): the reset
literal, the stage-1 code space, the ROM file routines and the frozen stage-2
load range. It never enters a firmware, block or routine address by hand.

    python -m tools.sd_boot_v2_stage1_internal_flash --firmware ID --output DIR [--probe-card]
    python -m tools.sd_boot_v2_stage1_internal_flash check-probe DIR --output NEW_DIR

`--probe-card` also writes `DIR/sd-card/`: the body's SD boot header and the
patched stage-1 image as `ffboot.bin`. With the boot buttons held, the boot ROM
loads it at 0 and enters the bootloader through the patched reset literal, as a
NAND boot would. `check-probe` reads, over the stock firmware's existing debug
USB access, whether that patched stage 1 is the one in RAM and whether stage 2
left its record. It writes nothing to the camera.
"""
import argparse
from hashlib import sha256
import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]

from tools import firmware_registry as registry
from tools.firmware_bytes import read_inverted

BOOTLOADER = 'fujimod/crates/recovery/assets/sd-boot-v2-stage1-internal-flash.generated'
GENERATED = 'sd-boot-v2-autostart.generated.json'
SCHEMA = 'https://fujimod.com/schemas/sd-boot-v2-autostart.generated.schema.json'
ROM_SCHEMA = 'https://fujimod.com/schemas/boot-rom.generated.schema.json'
# The firmware id is a NUL-terminated string handed to stage 2 in r0. It must
# fit the stage-2 boot record's 16-byte firmware field.
FIRMWARE_ID_BYTES = 16


def digest(data):
    return sha256(data).hexdigest()


def document_path(entry, facts_path=None):
    """A generated NAND-boot document path, by default this firmware's catalog copy."""
    from tools.bringup.catalog_files import catalog_path
    return Path(facts_path) if facts_path is not None else catalog_path(entry) / GENERATED


def load_facts(firmware_id, facts_path=None):
    """The firmware entry, its NAND-boot document and the referenced boot ROM."""
    entry = registry.load(firmware_id)
    path = document_path(entry, facts_path)
    document = json.loads(path.read_text())
    if (document.get('$schema') != SCHEMA or document.get('schema') != 1
            or document.get('firmware_id') != firmware_id
            or document.get('update_sha256') != entry['source']['sha256']):
        raise ValueError('NAND-boot facts do not identify this registered update')
    sha = document.get('boot_rom')
    rom_path = document_path(entry).parents[3] / 'boot-roms' / f'{sha}.generated.json'
    rom = json.loads(rom_path.read_text())
    if (rom.get('$schema') != ROM_SCHEMA or rom.get('schema') != 1
            or rom.get('sha256') != sha):
        raise ValueError('NAND-boot facts reference a different boot ROM document')
    return entry, document, rom


def _read_asset(path):
    return Path(path).read_bytes()


def _block_bytes(inverted, block):
    offset, size = block['native_offset'], block['bytes']
    data = inverted[offset:offset + size]
    if len(data) != size:
        raise ValueError('Stage-1 block lies outside the supplied firmware')
    if digest(data) != block['sha256']:
        raise ValueError(f"Stage-1 block {block['ordinal']} differs from stock bytes")
    return data


def build(firmware_id, output, *, image=None, layout=None, facts_path=None):
    entry, document, rom = load_facts(firmware_id, facts_path)
    stage = document['stage1']
    blocks = stage['blocks']
    if not blocks:
        raise ValueError('EXR II stage 1 must name its loaded blocks')
    if stage['image_bytes'] != sum(block['bytes'] for block in blocks):
        raise ValueError('Stage-1 block sizes do not add up to the loaded image')

    image_path = Path(image or ROOT / (BOOTLOADER + '.bin'))
    layout_path = Path(layout or ROOT / (BOOTLOADER + '.json'))
    bootloader = _read_asset(image_path)
    boot_layout = json.loads(layout_path.read_text())
    code = document['code_space']
    load = document['load_range']
    routines = rom['routines']
    command_table = rom['command_table']
    power_hold = rom['power_hold']
    filesystem = rom['filesystem_pointer']
    vector = stage['entry']
    if (boot_layout.get('base') != code['address']
            or boot_layout.get('capacity') != code['capacity']):
        raise ValueError('Compiled bootloader layout disagrees with the catalog code space')
    if not 0 < len(bootloader) <= code['capacity']:
        raise ValueError('Compiled bootloader does not fit the stage-1 code space')
    if boot_layout.get('image_bytes') != len(bootloader):
        raise ValueError('Compiled bootloader size differs from its layout')
    # A bootloader that calls the ROM's FAT routines saves the command table
    # they overwrite; one with its own SD card driver declares no buffer.
    if ('command_table_save_bytes' in boot_layout
            and not 0 < command_table['bytes'] <= boot_layout['command_table_save_bytes']):
        raise ValueError('ROM command table does not fit the bootloader save buffer')

    identity = registry.release_identity(firmware_id)
    if len(identity) >= FIRMWARE_ID_BYTES:
        raise ValueError(
            f'{firmware_id}: release identity {identity!r} does not fit the '
            f'{FIRMWARE_ID_BYTES}-byte stage-2 firmware id field')
    firmware_offset = boot_layout.get('firmware_id')
    firmware_area = bootloader[firmware_offset:firmware_offset + FIRMWARE_ID_BYTES] \
        if isinstance(firmware_offset, int) else b''
    if len(firmware_area) != FIRMWARE_ID_BYTES or firmware_area != bytes(FIRMWARE_ID_BYTES):
        raise ValueError('Bootloader firmware-id area is not a zero-filled reservation')
    bootloader = (bootloader[:firmware_offset] + identity.encode('ascii') + b'\0'
                  + bootloader[firmware_offset + len(identity) + 1:])
    if len(bootloader) != boot_layout['image_bytes']:
        raise ValueError('Filling the firmware id changed the bootloader size')

    config_offset = boot_layout['config']
    config_words = [routines['mount'], routines['open'], routines['read'],
                    load['address'], load['capacity'], vector['literal'],
                    power_hold['address'], command_table['source'],
                    command_table['destination'], command_table['bytes'],
                    filesystem['address'], 1 << power_hold['bit']]
    if config_offset + 4 * len(config_words) > len(bootloader):
        raise ValueError('Bootloader config lies outside the compiled image')
    if bootloader[config_offset:config_offset + 4 * len(config_words)] != bytes(4 * len(config_words)):
        raise ValueError('Bootloader config area is not a zero-filled placeholder')
    bootloader = bytearray(bootloader)
    struct.pack_into(f'<{len(config_words)}I', bootloader, config_offset, *config_words)
    if 'card_bridge_catalog' in boot_layout:
        # A bootloader that drives a card bridge reads its body's devices
        # from words the catalog fills.
        from tools import sd_boot_v2_card_bridge_catalog
        words = sd_boot_v2_card_bridge_catalog.words(firmware_id)
        offset = boot_layout['card_bridge_catalog']
        if bootloader[offset:offset + 4 * len(words)] != bytes(4 * len(words)):
            raise ValueError('Bootloader card bridge area is not a zero-filled placeholder')
        struct.pack_into(f'<{len(words)}I', bootloader, offset, *words)

    length = blocks[-1]['native_offset'] + blocks[-1]['bytes']
    if entry['source'].get('container') == 'LEN':
        # LEN containers (Milbeaut X-A3) store plain bytes; type-4 containers are XOR 0xff.
        source = Path(registry.source_path(entry)).read_bytes()
        if (len(source) != entry['source']['size']
                or sha256(source).hexdigest() != entry['source']['sha256']):
            raise ValueError('Firmware container identity differs from its registration')
        inverted = source[stage['dat_bias']:stage['dat_bias'] + length]
    else:
        inverted = read_inverted(registry.source_path(entry), sha256=entry['source']['sha256'],
                                 size=entry['source']['size'], offset=stage['dat_bias'],
                                 length=length)
    stock_blocks = [_block_bytes(inverted, block) for block in blocks]
    image_size = stage['image_bytes']
    if digest(b''.join(stock_blocks)) != stage['image_sha256']:
        raise ValueError('Stage-1 image differs from stock bytes')

    patched_blocks = [bytearray(block) for block in stock_blocks]
    first = blocks[0]
    load_address = stage['load_address']
    if load_address > 0:
        raise ValueError('Stage-1 entry is not addressable from the first loaded block')
    literal_offset = vector['literal_address'] - load_address
    if not 0 <= literal_offset + 4 <= first['bytes']:
        raise ValueError('Reset literal lies outside the first stage-1 block')
    if struct.unpack_from('<I', patched_blocks[0], literal_offset)[0] != vector['literal']:
        raise ValueError('Reset literal does not hold the recorded original target')
    first_word_offset = 0 - load_address
    if struct.unpack_from('<I', patched_blocks[0], first_word_offset)[0] != vector['first_word']:
        raise ValueError('Stage-1 first word differs from the recorded instruction')
    code_offset = code['address'] - load_address
    if code_offset < 0 or code_offset + code['capacity'] > first['bytes']:
        raise ValueError('Stage-1 code space lies outside its block')
    occupied = patched_blocks[0][code_offset:code_offset + code['capacity']]
    if occupied != b'\xff' * code['capacity']:
        raise ValueError('Stage-1 code space is not erased')
    struct.pack_into('<I', patched_blocks[0], literal_offset, code['address'])
    patched_blocks[0][code_offset:code_offset + len(bootloader)] = bootloader

    changed = []
    for index, (block, stock, patched) in enumerate(zip(blocks, stock_blocks, patched_blocks)):
        if len(stock) != len(patched):
            raise ValueError('Patched block changed size')
        offsets = [index for index, (a, b) in enumerate(zip(stock, patched)) if a != b]
        changed.append(bool(offsets))
        allowed = set()
        if index == 0:
            allowed.update(range(literal_offset, literal_offset + 4))
            allowed.update(range(code_offset, code_offset + len(bootloader)))
        stray = [offset for offset in offsets if offset not in allowed]
        if stray:
            raise ValueError(f"Patched block {block['ordinal']} changed an unexpected byte at {stray[0]:#x}")

    output = Path(output)
    output.mkdir(parents=True, exist_ok=True)
    files = {}
    for block, stock, patched, is_changed in zip(blocks, stock_blocks, patched_blocks, changed):
        for kind, data in (('stock', stock), ('patched', patched)):
            name = f"stage1-block-{block['ordinal']}.{kind}.bin"
            (output / name).write_bytes(data)
            files[name] = dict(bytes=len(data), sha256=digest(data), changed=is_changed)
    receipt = dict(
        schema=1, firmware=firmware_id, source_sha256=entry['source']['sha256'],
        facts_sha256=digest(document_path(entry, facts_path).read_bytes()),
        bootloader=dict(path=str(image_path), bytes=len(bootloader), sha256=digest(bytes(bootloader)),
                        firmware_id=identity, firmware_id_offset=firmware_offset,
                        config_offset=config_offset, config_words=config_words),
        entry=dict(literal_address=vector['literal_address'], original=vector['literal'],
                   patched=code['address']),
        code_space=dict(address=code['address'], capacity=code['capacity'],
                        used=len(bootloader)),
        load=dict(value=load),
        blocks=[dict(ordinal=block['ordinal'], native_offset=block['native_offset'],
                     bytes=block['bytes'], changed=is_changed,
                     stock_sha256=digest(stock), patched_sha256=digest(patched))
                for block, stock, patched, is_changed in zip(blocks, stock_blocks, patched_blocks, changed)],
        files=files,
        qualification='emulator-qualified on the X70 board; no camera write',
    )
    (output / 'manifest.json').write_text(json.dumps(receipt, indent=2) + '\n')
    return receipt


def write_card_header(firmware_id, card):
    """Write the body's SD boot header (`ffsys.bin`) into the card root `card`."""
    entry = registry.load(firmware_id)
    subprocess.run(['cargo', 'build', '--quiet', '--manifest-path', str(ROOT / 'fujimod/Cargo.toml'),
                    '-p', 'fujimod-recovery', '--bin', 'fujimod-sd-card'], check=True, capture_output=True)
    startup = Path(card).parent / 'startup'
    subprocess.run([str(ROOT / 'fujimod/target/debug/fujimod-sd-card'), 'sd-boot-v2-stage1', firmware_id,
                    str(registry.source_path(entry)), str(startup)], check=True, capture_output=True)
    for path in startup.iterdir():
        if path.name not in ('ffboot.bin', 'manifest.json'):
            shutil.copyfile(path, Path(card) / path.name)
    shutil.rmtree(startup)


def write_probe_card(receipt, output):
    """`output/sd-card/`: the SD boot header and the patched stage-1 image as ffboot.bin."""
    card = Path(output) / 'sd-card'
    card.mkdir()
    write_card_header(receipt['firmware'], card)
    (card / 'ffboot.bin').write_bytes(b''.join(
        (Path(output) / f"stage1-block-{row['ordinal']}.patched.bin").read_bytes() for row in receipt['blocks']))
    return {path.name: dict(bytes=path.stat().st_size, sha256=digest(path.read_bytes()))
            for path in sorted(card.iterdir())}


# Low stage-1 RAM a probe check saves: the vectors, the reset literal and the code space.
LOW_RAM_BYTES = 0x1200


def expected_probe_ram(receipt, output):
    """What a camera running the patched stage 1 holds: `code`, the bootloader's
    code (stock stage 1 has erased bytes there), which ends where its run-time
    config and saved registers begin, and `literal`, the patched reset literal.
    A release's boot patch writes the stock literal back (an unchecked run at
    0x20), so only a boot that continued without a release keeps `literal`."""
    first = (Path(output) / f"stage1-block-{receipt['blocks'][0]['ordinal']}.patched.bin").read_bytes()
    entry, code = receipt['entry'], receipt['code_space']
    end = code['address'] + receipt['bootloader']['config_offset']
    return dict(code=(code['address'], first[code['address']:end]),
                literal=(entry['literal_address'], struct.pack('<I', entry['patched'])))


async def check_probe(directory, output):
    from tools.bringup.sd_boot_v2_camera_check import RECORD, RECORD_ADDRESS, decode_record
    from tools.fujicam.asynchronous import open_runtime
    from tools.fujicam.profile import number
    from tools.sd_boot.camera_boot import check_camera, observation_profile
    receipt = json.loads((Path(directory) / 'manifest.json').read_text())
    profile = observation_profile(receipt['firmware'])
    output = Path(output).resolve()
    if not output.is_relative_to(ROOT / 'research/hardware'):
        raise ValueError('Use a fresh research/hardware evidence directory')
    output.mkdir(parents=True, exist_ok=False)
    record = dict(schema=1, firmware_id=receipt['firmware'], probe=receipt['probe_card'], complete=False,
                  memory_writes=[], configuration_writes=[], keys=[])
    path = output / 'nand-bootloader-probe-check.json'

    def save():
        path.write_text(json.dumps(record, indent=2) + '\n')
    try:
        async with open_runtime(profile, record, save, timeout_ms=5000) as camera:
            await check_camera(camera, profile, record, save)
            alias = number(profile.facts['ram_alias'])
            step = profile.facts['configuration']['max_read']
            low = b''.join([await camera.read_ram(alias + at, min(step, LOW_RAM_BYTES - at))
                            for at in range(0, LOW_RAM_BYTES, step)])
            raw = await camera.read_ram(alias + RECORD_ADDRESS, RECORD.size)
        (output / 'low-ram.bin').write_bytes(low)
        expected = expected_probe_ram(receipt, directory)
        found = {name: low[address:address + len(data)] == data for name, (address, data) in expected.items()}
        literal = expected['literal'][0]
        record.update(low_ram_sha256=sha256(low).hexdigest(),
                      reset_literal=f"{struct.unpack_from('<I', low, literal)[0]:#x}",
                      bootloader_code_in_ram=found['code'], patched_literal_in_ram=found['literal'])
        ran = found['code']
        record['patched_stage1_in_ram'] = ran
        try:
            record['stage2'] = decode_record(raw, receipt['firmware'])
        except ValueError as error:
            record['stage2'] = None
            record['stage2_refusal'] = str(error)
        record['complete'] = ran
        if not ran:
            raise ValueError('RAM does not hold the bootloader code of the patched stage 1')
    except BaseException as error:
        record['error'] = repr(error)
        raise
    finally:
        save()
    return record


def main(argv=None):
    if argv is None:
        argv = sys.argv[1:]
    if argv[:1] == ['check-probe']:
        parser = argparse.ArgumentParser(description=__doc__)
        parser.add_argument('directory', type=Path, help='a --probe-card output directory')
        parser.add_argument('--output', required=True, type=Path)
        args = parser.parse_args(argv[1:])
        import asyncio
        print(json.dumps(asyncio.run(check_probe(args.directory, args.output)), indent=2))
        return
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--firmware', required=True)
    parser.add_argument('--output', required=True, type=Path)
    parser.add_argument('--image', type=Path)
    parser.add_argument('--layout', type=Path)
    parser.add_argument('--facts', type=Path)
    parser.add_argument('--probe-card', action='store_true',
                        help='also write sd-card/ with the patched stage-1 image as ffboot.bin')
    args = parser.parse_args(argv)
    receipt = build(args.firmware, args.output, image=args.image, layout=args.layout,
                    facts_path=args.facts)
    receipt['probe_card'] = write_probe_card(receipt, args.output) if args.probe_card else None
    (args.output / 'manifest.json').write_text(json.dumps(receipt, indent=2) + '\n')
    print(json.dumps(dict(firmware=receipt['firmware'], blocks=receipt['blocks'],
                          bootloader=receipt['bootloader']['bytes']), indent=2))


if __name__ == '__main__':
    main()
