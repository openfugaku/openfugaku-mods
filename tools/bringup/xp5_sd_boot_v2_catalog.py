"""Publish `sd-boot-v2.generated.json`, the per-firmware facts of XP5 SD boot v2.

SD boot v2 copies the installed firmware's header and setup from
serial NOR, lets the stock reset stage load from flash and patches section 4 in RAM. The document
holds what that needs beyond the XP5 recovery recipe: addresses, sizes, stock words and CRC32
values read from the registered update, never firmware bytes. Flash controller, lamp, SD board,
stack and continuation stay in the recipe.

The document lives in the FujiMod catalog, where FujiMod's packager reads it. The resident
region is the body's mod target `region`.

The loader, packager and checks take nothing else body-specific, so a body joins by publishing:
name it once with `--write`. Without names, `--write` and `--check` cover the published documents.

    python -m tools.bringup.xp5_sd_boot_v2_catalog --write xs20-330
    python -m tools.bringup.xp5_sd_boot_v2_catalog --check
"""
import argparse
import json
import struct
import sys
import zlib

from tools import firmware_registry as registry
from tools.firmware_bytes import read_inverted
from tools.sd_boot.image import extent, sha

from .catalog_files import catalog_path, render
from .locators import xp5_sd_boot_patch

GENERATED = 'sd-boot-v2.generated.json'
SCHEMA_URI = 'https://fujimod.com/schemas/sd-boot-v2.generated.schema.json'
HEADER_SIZE = 0x800
# The four words the boot ROM's flash path scans its sampling settings against.
HEADER_PREFIX = struct.pack('<4I', 0xffffffff, 0, 0xaaaaaaaa, 0x55555555)
SETUP_LENGTH_FIELD = 0x10
# The located load fields the document keeps; its schema has no field for the section id, so
# `section4_load` and `section4` hold the located OS section (section 6 on the second shape).
LOAD_FIELDS = ('decode', 'call_site', 'call_word', 'padding')
INITIALIZER_CALL = 36           # from the bootstrap; the recovery crate checks the same word
SECTIONS = ('firmware_id', 'update_sha256', 'update_offset', 'header', 'setup', 'initializer_call',
            'reset_stage', 'section4_load', 'section4', 'sections', 'resident_region')


def flash_extent(data, bias, offset, size, **more):
    """One flash range with its CRC32; the update holds flash offset + `bias`."""
    return dict(flash_offset=offset, size=size, **more,
                crc32=zlib.crc32(extent(data, bias + offset, size)))


def facts(data, recipe):
    """The document's firmware facts from the inverted update `data` and its XP5 recipe, and the
    id of the OS section (`os_section`), which the document's `section4` fields describe."""
    xp5 = recipe['xp5']
    bias, base = xp5['prefix']['dat_offset'], xp5['base']
    header = extent(data, bias, HEADER_SIZE)
    if header[:len(HEADER_PREFIX)] != HEADER_PREFIX:
        raise ValueError('the flash header does not open with the boot ROM sampling prefix')
    length = xp5['low_length']
    if struct.unpack_from('<I', header, SETUP_LENGTH_FIELD)[0] != xp5['length_flags'] | length:
        raise ValueError('the setup length word differs from the recipe')

    proof = xp5['initializer']
    at = proof['address'] - base
    if at < 0 or at + proof['size'] > length or \
            sha(extent(data, bias + HEADER_SIZE + at, proof['size'])) != proof['sha256']:
        raise ValueError('the setup initializer differs from the recipe')
    call = xp5['bootstrap_offset'] + INITIALIZER_CALL       # a flash offset
    word = struct.unpack('<I', extent(data, bias + call, 4))[0]
    address = base + call - HEADER_SIZE
    if word >> 26 != 0x25 or xp5_sd_boot_patch.branch_target(address, word) != proof['address']:
        raise ValueError('the bootstrap does not call the setup initializer')

    reset_at, reset_size = xp5['reset_dat'], xp5['reset_copy_size']
    reset = extent(data, reset_at, reset_size)
    table = xp5_sd_boot_patch.section_table(data, recipe)
    load = xp5_sd_boot_patch.scan(bytes(reset), [row[0] for row in table['rows']])
    os_section = load['section']

    return dict(
        update_offset=bias,
        header=flash_extent(data, bias, 0, HEADER_SIZE),
        setup=flash_extent(data, bias, HEADER_SIZE, length, load_address=base),
        initializer_call=dict(address=address, word=word),
        reset_stage=flash_extent(data, bias, reset_at - bias, reset_size, load_address=0),
        section4_load={name: load[name] for name in LOAD_FIELDS},
        section4=section4(table, recipe, bias, os_section),
        sections=sections(table, os_section),
        os_section=os_section,
    )


def sections(table, os_section):
    """Every RAM extent the section table declares: images, their BSS and the overlay arena.
    The OS section must overlap none of the others, so that a word of it means one thing."""
    found = []
    for ident, address, size, bss, bss_size, *_ in table['rows']:
        if address and size:
            found.append(dict(id=str(ident), address=address, size=size))
        if bss and bss_size:
            found.append(dict(id=f'{ident} bss', address=bss, size=bss_size))
    if table['banks']:
        found.append(dict(id='overlays', address=table['arena'], size=table['arena_size']))
    mine = [row for row in found if row['id'] == str(os_section)]
    if len(mine) != 1:
        raise ValueError(f'the section table does not declare one section {os_section}')
    for row in found:
        if row is not mine[0] and (row['address'] < mine[0]['address'] + mine[0]['size']
                                   and mine[0]['address'] < row['address'] + row['size']):
            raise ValueError(f"section {os_section} overlaps section {row['id']}")
    return found


def section4(table, recipe, bias, os_section):
    """The OS section's range from the cold section table, agreeing with the recipe's plan."""
    plan = {region['name']: region for region in recipe['plan']['regions']}
    rows = [row for row in table['rows'] if row[0] == os_section]
    if len(rows) != 1:
        raise ValueError(f'the section table does not declare one section {os_section}')
    if f'section{os_section}' not in plan:
        raise ValueError(f"the recipe's plan has no section {os_section}")
    _, address, size, _, _, offset, allocated, _, compressed = rows[0]
    region = plan[f'section{os_section}']
    source = region['source']
    if (not compressed or not size or address != region['address']
            or bias + offset != source['dat_offset'] or allocated != source['size']):
        raise ValueError(f'the section {os_section} table row differs from the recipe')
    return dict(load_address=address, size=size, flash_offset=offset, flash_size=allocated)


def resident_region(entry, found):
    """The body's mod region, which the loader may fill; it must overlap none of the firmware.
    A target whose `region` serves another build mode (an emulator region inside section 0 BSS,
    say) names the loader's own in `resident_region`."""
    path = registry.ROOT / 'decomp/mods/targets' / f"{entry['id']}.json"
    if not path.is_file():
        raise ValueError(f"{entry['id']}: SD boot v2 needs a mod target with a resident region")
    target = json.loads(path.read_text())
    region = target.get('resident_region') or target['region']
    address, size = int(region['address'], 0), int(region['size'], 0)
    for row in found:
        if address < row['address'] + row['size'] and row['address'] < address + size:
            raise ValueError(f"the resident region overlaps section {row['id']}")
    return dict(address=address, size=size)


def require_serial_nor(entry):
    """The loader reads the setup through the flash aperture, which serial NAND does not have."""
    path = catalog_path(entry) / 'flash.generated.json'
    if not path.is_file() or json.loads(path.read_text())['device']['kind'] != 'serial-nor':
        raise ValueError(f"{entry['id']}: SD boot v2 needs a catalogued serial NOR")


def document(entry):
    firmware_id = entry['id']
    recipe = xp5_sd_boot_patch.recipe(firmware_id)
    if recipe['source_sha256'] != entry['source']['sha256']:
        raise ValueError(f'{firmware_id}: the recovery recipe names another update')
    require_serial_nor(entry)
    data = read_inverted(registry.source_path(entry), sha256=entry['source']['sha256'],
                         size=entry['source']['size'])
    found = facts(data, recipe)
    found.pop('os_section')     # the document's `section4` fields hold this section, whatever its id
    return {'$schema': SCHEMA_URI, 'schema': 1, 'id': f'{firmware_id}-sd-boot-v2',
            'firmware_id': firmware_id, 'update_sha256': entry['source']['sha256'], **found,
            'resident_region': resident_region(entry, found['sections'])}


def path(entry):
    return catalog_path(entry) / GENERATED


def load(firmware_id):
    """The published document. Consumers use this; it refuses a body that has not published."""
    entry = registry.load(firmware_id)
    if not path(entry).is_file():
        raise ValueError(f'{firmware_id}: no published {GENERATED}')
    value = json.loads(path(entry).read_text())
    if value.get('schema') != 1 or not all(name in value for name in SECTIONS):
        raise ValueError(f'{firmware_id}: {GENERATED} has another schema')
    if (value['firmware_id'], value['update_sha256']) != (entry['id'], entry['source']['sha256']):
        raise ValueError(f'{firmware_id}: {GENERATED} describes another update')
    return value


def published():
    return sorted(fid for fid, entry in registry.entries().items() if path(entry).is_file())


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument('--write', action='store_true')
    mode.add_argument('--check', action='store_true')
    parser.add_argument('firmware', nargs='*', help='firmware ids (default: the published ones)')
    args = parser.parse_args(argv)
    selected = args.firmware or published()
    if not selected:
        print(f'no published {GENERATED}', file=sys.stderr)
        return 1
    failures = 0
    for firmware_id in selected:
        try:
            entry = registry.load(firmware_id)
            text = render(document(entry))
        except ValueError as error:
            print(f'{firmware_id}: {error}', file=sys.stderr)
            failures += 1
            continue
        target = path(entry)
        current = target.read_text() if target.is_file() else None
        if args.write:
            target.write_text(text)
            print(f'{firmware_id}: written')
        elif current != text:
            print(f'{firmware_id}: {GENERATED} differs from a fresh generation', file=sys.stderr)
            failures += 1
        else:
            print(f'{firmware_id}: current')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
