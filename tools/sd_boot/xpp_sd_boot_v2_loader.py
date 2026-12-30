"""Build the fixed XPP loader; selected mods and patch bytes are never inputs."""
import argparse
import copy
import hashlib
import io
import json
from pathlib import Path
import struct
from string import Template
import subprocess
import zlib

from elftools.elf.elffile import ELFFile

from decomp.tools.mod_ninja_compile import ObjectEdge, build_object
from decomp.tools.mod_ninja_link import LinkEdge, build as link
from decomp.tools.ninja_graph import write_if_changed
from tools import firmware_registry as registry, stock_facts
from tools.sd_boot import xpp_flash_loader as flash, xpp_segment_loader as segments

COMPONENT = registry.ROOT / 'firmware/x-processor-pro/sd-boot-v2-loader'
FLASH_READER = COMPONENT / 'flash_reader.c'
LIBS = registry.ROOT / 'decomp/mods/lib'
RELEASE_RECORD = LIBS / 'sd-boot-v2-stage2-record'
PATCH = LIBS / 'patching'
BUILD = registry.ROOT / 'out/sd-boot-v2/loader-build'
RELEASE_WORK_SIZE = 0x10000
RELEASE_STACK_SIZE = 0x4000
ENTRY_ADDRESS = 0x10000  # Loader allocation, below the existing low payload.
RELEASE_FILE_LIMIT = 0x20000  # FM_XPP_LOADER_FILE_LIMIT in fm_xpp_loader_stamp.h
# Every section of the boot file, in file order. The warm restart's stamp is taken at its
# end, so check_release_file refuses a build with a section that is not listed here.
FILE_SECTIONS = ''' .text : { *(.entry) *(.text*) *(.rodata*) }
 .ARM.exidx : { *(.ARM.exidx*) }
 .data : { *(.data*) *(.x70mod.shared.*) }
 __ffboot_file_bytes = (MAX(MAX(ADDR(.text) + SIZEOF(.text), ADDR(.ARM.exidx) + SIZEOF(.ARM.exidx)),
                            ADDR(.data) + SIZEOF(.data)) + 511) & ~511;'''


ROM_CALLS = ('mount', 'open', 'read')   # rom-api.json routines the loader calls


def declared_boot_rom(entry):
    """The registry declaration of the body's boot ROM, following boot references."""
    while entry.get('boot_rom') is None:
        reference = entry.get('boot_reference')
        if reference is None:
            raise ValueError(f'{entry["id"]} has no registered boot ROM')
        entry = registry.load(reference)
    return entry['boot_rom']


def check_boot_rom(entry, rom_sha256, calls):
    """The body's registered boot ROM is the one that hashes to rom_sha256, or a declared prefix of
    it (the X-T2's 32 KiB) that holds every called ROM address. The registry's hashes decide, so a
    build needs no ROM; whatever reads the ROM checks its bytes against them."""
    declared = declared_boot_rom(entry)
    if declared['content']['sha256'] == rom_sha256:
        return
    start = declared['address']
    end = start + declared['content']['size']
    if declared.get('prefix_of') != rom_sha256 or not all(start <= address < end for address in calls):
        raise ValueError('Facts identify a different boot ROM')


def load(firmware_id):
    entry = registry.load(firmware_id)
    facts = json.loads(stock_facts.firmware_file(entry, 'sd-boot-v2.json').read_text())
    if (facts['format_version'] != 1 or facts['firmware_id'] != firmware_id or
            facts['source_sha256'] != entry['source']['sha256']):
        raise ValueError('SD boot v2 facts identify a different firmware')
    sf, mapping, stage2, ffsys = segments.load(firmware_id)
    ff = flash.load(firmware_id)
    rom = json.loads((COMPONENT / 'rom-api.json').read_text())
    if rom['format_version'] != 1:
        raise ValueError('ROM API facts identify a different boot ROM')
    check_boot_rom(entry, rom['rom_sha256'], [rom[name] for name in ROM_CALLS])
    low, size = facts['resident_space']['address'], facts['resident_space']['size']
    if not sf['payload']['address'] < low < low + size <= ff['layout']['result']:
        raise ValueError('Resident overlaps loader hooks or flash bootstrap')
    staging = facts['staging']
    if (facts['patch_file']['name'] != 'FMPATCH.BIN' or
            facts['patch_file']['capacity'] != staging['size'] or
            not any(u['id'] in sf['early_units'] and u['bss'] <= staging['address'] and
                    staging['address'] + staging['size'] <= u['bss'] + u['bss_size']
                    for u in mapping['units'])):
        raise ValueError('Staging must fit BSS cleared before kernel handoff')
    _, _, inverted = segments.image.load_facts(firmware_id)
    _check_hooks(sf, mapping, inverted)
    return facts, sf, ff, mapping, rom, ffsys


def _check_hooks(sf, mapping, inverted):
    unit = next(u for u in mapping['units'] if u['id'] == 5)
    code = segments.image.source_bytes(inverted, unit['source'])
    for hook in ('unit6_loaded', 'unit7_map'):
        row = sf['hooks'][hook]
        expected = (row['word'] if 'word' in row else
                    segments.branch(row['address'], row['call'], True))
        segments.expected(code, row['address'] - unit['address'], expected)



# Shared X-Processor Pro loader facts. The catalog bytes match shared_loader.h.
SHARED_RECORD_MAGIC = 0x32505058
SHARED_RECORD_VERSION = 2
SHARED_RECORD_HEADER_SIZE = 16
SHARED_RECORD_SIZE = 304
SHARED_RECORD_CRC_OFFSET = 12
SHARED_RECORD_FIRMWARE_SIZE = 32
SHARED_STATE_OFFSET = 0x10
SHARED_STATE_SIZE = 48
SHARED_RELEASE_WORKSPACE_SIZE = 0x10000
SHARED_RELEASE_STACK_SIZE = 0x4000
SHARED_IDENTIFY_BASE = 0x8000


def _selected_payload_facts(entry, mapping):
    document = json.loads(stock_facts.firmware_file(entry, 'update-load-map.json').read_text())
    top = document['facts']['load_map']['value']
    if 'payloads' not in top:
        return document['facts']
    matches = [
        payload['facts'] for payload in top['payloads']
        if payload['facts']['load_map']['value'].get('table_dat') == mapping['table_dat']
        and payload['facts']['load_map']['value'].get('table_address') == mapping['table_address']
    ]
    if len(matches) != 1:
        raise ValueError('Shared loader cannot select one update payload identity')
    return matches[0]


def _section_table(entry, mapping):
    data = _selected_payload_facts(entry, mapping)
    rows = {}
    for plan in data.get('ram_plans', {}).get('value', {}).values():
        for row in plan.get('regions', ()):
            source = row.get('source', {})
            if (source.get('dat_offset') == mapping['table_dat']
                    and row.get('address') == mapping['table_address']):
                rows[(row['name'], row['address'], source['size'], source['sha256'])] = (
                    row['name'], row['address'], source['size'], source['sha256'])
    if len(rows) != 1:
        raise ValueError('Shared loader needs one section-table fact per body')
    name, address, size, sha256 = next(iter(rows.values()))
    if data['load_map']['value'].get('flash_dat_bias') is None:
        raise ValueError('Shared loader table lacks a flash bias')
    offset = mapping['table_dat'] - mapping['flash_dat_bias']
    if len(sha256) != 64 or size != 0x400:
        raise ValueError('Shared loader section-table fact has an unexpected shape')
    return dict(name=name, address=address, offset=offset, size=size, sha256=sha256)


def _shared_common_values(body):
    facts, sf, ff, mapping, rom, table = (
        body['facts'], body['segment'], body['flash'], body['mapping'],
        body['rom'], body['table'])
    result = (ff['layout']['result'] + ff['layout']['result_size'] + 63) & ~63
    gpio = ff['gpio_writes']
    if len(gpio) != 7:
        raise ValueError('Shared loader flash facts need seven GPIO rows')
    return {
        'V2_RESIDENT': facts['resident_space']['address'],
        'V2_RESIDENT_SIZE': facts['resident_space']['size'],
        'V2_RESULT': result,
        'V2_ROM_STACK': rom['stack'],
        'V2_PATCH_NAME': facts['patch_file']['name'],
        'V2_RELEASE_RECORD': facts['release_record_space']['address'],
        'release_record_size': facts['release_record_space']['size'],
        'layout.file_body': ff['layout']['file_body'],
        'layout.reader': ff['layout']['reader'],
        'layout.stack_low': ff['layout']['stack_low'],
        'layout.result': ff['layout']['result'],
        'layout.result_size': ff['layout']['result_size'],
        'layout.sector_size': ff['layout']['sector_size'],
        'reset_entry': ff['reset_entry'],
        'stage2_offset': ff['stage2_offset'],
        'controller': ff['controller'],
        'clock': ff['clock'],
        'window': ff['window'],
        'polls': ff['polls'],
        'training_offset': ff['training_offset'],
        'training_size': ff['training_size'],
        'payload.end': sf['payload']['end'],
        'kernel_jump.address': sf['stage2']['kernel_jump']['address'],
        'kernel_jump.word': sf['stage2']['kernel_jump']['word'],
        'boot_source_flag.value': sf['stage2']['boot_source_flag']['value'],
        'hook6_stock_word': sf['hooks']['unit6_loaded']['word'],
        'early_units': tuple(sf['early_units']),
        'rom': tuple(rom[key] for key in (
            'format_version', 'rom_sha256', 'mount', 'open', 'read', 'filesystem',
            'sd_host', 'sd_card_flags', 'stack')),
        'gpio_selectors': tuple(row['selector'] for row in gpio),
        'gpio_addresses': tuple(row['address'] for row in gpio),
        'gpio_common_values': tuple(
            None if index in (0, 5) else row['value']
            for index, row in enumerate(gpio)),
        'table.flash_offset': table['offset'],
        'table.address': table['address'],
        'table.size': table['size'],
    }


def _check_shared_common(bodies):
    common = _shared_common_values(bodies[0])
    for body in bodies[1:]:
        values = _shared_common_values(body)
        for key, value in common.items():
            if values[key] != value:
                raise ValueError(
                    f"Shared X-Processor Pro loader processor value {key} differs: "
                    f"{body['firmware_id']}={values[key]!r}, {bodies[0]['firmware_id']}={value!r}")
    for body in bodies:
        body['common'] = common
    return common


def _shared_immediate_ranges(facts):
    """Fit touching link extents into the two write ranges of a shared record."""
    # Preserve the exact record when it fits already, including the X-T2's
    # two touching extents. Only compress bodies which need more slots.
    compact = len(facts['immediate_ranges']) > 2
    ranges = []
    for row in facts['immediate_ranges']:
        address, size = row['address'], row['size']
        if (not 0 < size < 1 << 32 or address < 0 or address + size > 1 << 32
                or (ranges and address < sum(ranges[-1]))):
            raise ValueError('Invalid immediate range in shared loader record')
        # The X100F splits executable code from adjacent data for the linker.
        # Both are copied at the same phase. Never span even a one-byte gap.
        if compact and ranges and sum(ranges[-1]) == address:
            start, length = ranges[-1]
            if length + size >= 1 << 32:
                raise ValueError('Combined immediate range does not fit a loader word')
            ranges[-1] = (start, length + size)
        else:
            ranges.append((address, size))
    if len(ranges) > 2:
        raise ValueError('Immediate ranges exceed the shared loader record layout')
    return ranges


def _shared_record_fields(body):
    fid = body['firmware_id']
    facts, sf, ff, mapping, table = (
        body['facts'], body['segment'], body['flash'], body['mapping'], body['table'])
    identity = registry.release_identity(fid)
    if len(identity) >= SHARED_RECORD_FIRMWARE_SIZE:
        raise ValueError('Shared loader firmware identity is too long')
    immediate = _shared_immediate_ranges(facts)
    groups = []
    for low, high, unit in segments.ranges(mapping, sf['early_units']):
        group = 1 if unit == 6 else 2 if unit == 7 else 0
        groups.append((group, low, high - low))
    triggers = [row['address'] for row in facts['triggers']]
    if len(groups) > 8 or len(triggers) > 3:
        raise ValueError('Shared loader record table exceeds its fixed layout')
    h6, h7 = sf['hooks']['unit6_loaded'], sf['hooks']['unit7_map']
    gpio = ff['gpio_writes']
    if [row['selector'] for row in gpio] != [6, 3, 4, 2, 0, 1, 7]:
        raise ValueError('Shared loader GPIO row order differs from the fixed layout')
    stage2_sha256 = bytes.fromhex(sf['stage2']['sha256'])
    if len(stage2_sha256) != 32:
        raise ValueError('Shared loader stage-2 digest is not SHA-256')
    return {
        'device_selector': body['device_selector'],
        'magic': SHARED_RECORD_MAGIC,
        'version': SHARED_RECORD_VERSION,
        'record_size': SHARED_RECORD_SIZE,
        'crc32': 0,
        'section_table_sha256': bytes.fromhex(table['sha256']),
        'firmware_id': identity,
        'stage2_size': sf['stage2']['size'],
        'stage2_sha256': stage2_sha256,
        'gpio0_value': gpio[0]['value'],
        'gpio5_value': gpio[5]['value'],
        'hook_payload': sf['payload']['address'],
        'hook6_site': h6['address'],
        'hook6_stock_word': h6['word'],
        'hook7_site': h7['address'],
        'hook7_stock_word': segments.branch(h7['address'], h7['call'], True),
        'hook7_mapper': h7['call'],
        'boot_source_flag_addr': sf['stage2']['boot_source_flag']['address'],
        'boot_source_flag_stock_word': sf['stage2']['boot_source_flag']['value'],
        'staging_addr': facts['staging']['address'],
        'staging_size': facts['staging']['size'],
        'immediate_ranges': immediate,
        'group_ranges': groups,
        'trigger_sites': triggers,
    }


def _pack_shared_record(fields):
    record = bytearray(SHARED_RECORD_SIZE)

    def put32(offset, value):
        if type(value) is not int or not 0 <= value <= 0xffffffff:
            raise ValueError(f'Shared loader record value {value!r} is not u32')
        struct.pack_into('<I', record, offset, value)

    put32(0, fields['magic'])
    put32(4, fields['version'])
    put32(8, fields['record_size'])
    record[16:48] = fields['section_table_sha256']
    identity = fields['firmware_id'].encode('ascii')
    record[48:48 + len(identity)] = identity
    put32(80, fields['stage2_size'])
    record[84:116] = fields['stage2_sha256']
    put32(116, fields['gpio0_value'])
    put32(120, fields['gpio5_value'])
    put32(124, fields['hook_payload'])
    put32(128, fields['hook6_site'])
    put32(132, fields['hook6_stock_word'])
    put32(136, fields['hook7_site'])
    put32(140, fields['hook7_stock_word'])
    put32(144, fields['hook7_mapper'])
    put32(148, fields['boot_source_flag_addr'])
    put32(152, fields['boot_source_flag_stock_word'])
    put32(156, fields['staging_addr'])
    put32(160, fields['staging_size'])
    put32(164, len(fields['immediate_ranges']))
    for index, (address, size) in enumerate(fields['immediate_ranges']):
        put32(168 + 8 * index, address)
        put32(172 + 8 * index, size)
    put32(184, len(fields['group_ranges']))
    for index, (group, address, size) in enumerate(fields['group_ranges']):
        put32(188 + 12 * index, group)
        put32(192 + 12 * index, address)
        put32(196 + 12 * index, size)
    put32(284, len(fields['trigger_sites']))
    for index, address in enumerate(fields['trigger_sites']):
        put32(288 + 4 * index, address)
    put32(300, fields['device_selector'])
    crc = zlib.crc32(record[SHARED_RECORD_HEADER_SIZE:]) & 0xffffffff
    put32(SHARED_RECORD_CRC_OFFSET, crc)
    fields['crc32'] = crc
    return bytes(record)


def shared_variants(fid, facts, sf, mapping):
    """One release identity may have two distinct stock section tables."""
    if 'shared_variants' not in facts:
        yield 0, facts, sf, mapping
        return
    _, document, inverted = segments.image.load_facts(fid)
    payloads = document['facts']['load_map']['value']['payloads']
    variants = facts['shared_variants']
    for rows in (payloads, variants):
        if sorted(row['device_selector'] for row in rows) != [1, 2]:
            raise ValueError('Expected exactly one entry for each device selector')
    for variant in variants:
        selector = variant['device_selector']
        payload = next(p for p in payloads if p['device_selector'] == selector)
        target = payload['facts']['load_map']['value']
        segment, config = copy.deepcopy((sf, facts))
        segment['device_selector'] = selector
        # The card contains one FFSYS and one stage 2. Both must match
        # the pinned bytes at the same flash offsets on each variant.
        for key in ('stage2', 'ffsys'):
            spec = segment[key]
            spec['dat_offset'] += target['flash_dat_bias'] - mapping['flash_dat_bias']
            segments.checked_source(inverted, spec)
        if segments.segment_map(document, segment) != target:
            raise ValueError('Stock inputs disagree with device selector')
        segment['hooks']['unit7_map'].update(address=variant['hook7_site'],
                                            call=variant['hook7_call'])
        trigger, = (t for t in config['triggers'] if t['name'] == 'unit7-map')
        trigger['address'] = variant['hook7_site']
        _check_hooks(segment, target, inverted)
        yield selector, config, segment, target


def shared_catalog():
    """Load every registered XPP body with SD boot v2 facts and its record."""
    bodies = []
    for firmware_id, entry in sorted(registry.entries().items()):
        if entry.get('generation', {}).get('processor') != 'X-Processor Pro':
            continue
        if not stock_facts.firmware_file(entry, 'sd-boot-v2.json').is_file():
            continue
        # The shared reader sends RDID before it can identify the body; these
        # bodies' stock stage 2 never does, so they use the per-firmware build.
        if 'volatile_config' in flash.load(firmware_id):
            continue
        facts, sf, ff, mapping, rom, ffsys = load(firmware_id)
        for selector, config, segment, target in shared_variants(firmware_id, facts, sf, mapping):
            bodies.append(dict(firmware_id=firmware_id, device_selector=selector, entry=entry,
                               facts=config, segment=segment, flash=ff, mapping=target, rom=rom,
                               ffsys=ffsys, table=_section_table(entry, target)))
    if not bodies:
        raise ValueError('No registered X-Processor Pro body has SD boot v2 facts')
    common = _check_shared_common(bodies)
    fingerprints = set()
    identities = set()
    for body in bodies:
        fields = _shared_record_fields(body)
        record = _pack_shared_record(fields)
        identity = (fields['firmware_id'], fields['device_selector'])
        if fields['section_table_sha256'] in fingerprints or identity in identities:
            raise ValueError('Shared loader catalog has a duplicate identity or fingerprint')
        fingerprints.add(fields['section_table_sha256'])
        identities.add(identity)
        body.update(fields=fields, record=record)
    return bodies


def _shared_release_workspace(bodies):
    ranges = []
    for body in bodies:
        units = {unit['id']: unit for unit in body['mapping']['units']}
        unit = units.get(0)
        if unit is None or not unit.get('bss_size') or unit['id'] not in body['segment']['early_units']:
            raise ValueError('Shared release loader needs unit-0 BSS facts on every body')
        ranges.append((unit['bss'], unit['bss'] + unit['bss_size']))
    low = max(start for start, _ in ranges)
    high = min(end for _, end in ranges)
    stack_top = high & ~127
    workspace = stack_top - SHARED_RELEASE_WORKSPACE_SIZE
    limit = stack_top - SHARED_RELEASE_STACK_SIZE
    if workspace < low or stack_top <= workspace:
        raise ValueError('Shared release workspace does not fit every body BSS')
    return workspace, stack_top, limit


def _shared_common_header(common, bodies, release_store=False, release=None):
    lines = ['/* Generated from the shared X-Processor Pro checked facts. */',
             '#ifndef V2_SHARED_COMMON_GENERATED_H',
             '#define V2_SHARED_COMMON_GENERATED_H',
             '#include "shared_loader.h"']
    macros = {
        'V2_RESIDENT': common['V2_RESIDENT'],
        'V2_RESIDENT_SIZE': common['V2_RESIDENT_SIZE'],
        'V2_RESULT': common['V2_RESULT'],
        'V2_ROM_STACK': common['V2_ROM_STACK'],
        'V2_RELEASE_RECORD': common['V2_RELEASE_RECORD'],
        'V2_STATE': common['V2_RESULT'] + SHARED_STATE_OFFSET,
        'V2_TABLE_FLASH_OFFSET': common['table.flash_offset'],
        'V2_TABLE_SIZE': common['table.size'],
        'V2_CATALOG_COUNT': len(bodies),
        'V2_PAYLOAD_END': common['payload.end'],
        'V2_SHARED_IDENTIFY_ADDR': SHARED_IDENTIFY_BASE,
    }
    if release_store:
        workspace, stack, limit = release
        macros.update(V2_RELEASE_WORKSPACE=workspace,
                      V2_RELEASE_WORKSPACE_SIZE=SHARED_RELEASE_WORKSPACE_SIZE,
                      V2_RELEASE_STACK=stack,
                      V2_RELEASE_STACK_LIMIT=limit)
    for name, value in macros.items():
        lines.append(f'#define {name} {value:#x}u')
    lines.append(f'#define V2_PATCH_NAME {json.dumps(common["V2_PATCH_NAME"])}')
    lines.append('#endif')
    return '\n'.join(lines) + '\n'


def _shared_loader_bindings(common, bodies, release_store=False, release=None):
    return ('/* Generated from the shared X-Processor Pro checked facts. */\n'
            '#include "shared_common.generated.h"\n')


def _shared_flash_bindings(common, bodies):
    values = {
        'CTL': common['controller'],
        'CLOCK': common['clock'],
        'WINDOW': common['window'],
        'RESULT': common['layout.result'],
        'POLLS': common['polls'],
        'TRAINING_OFFSET': common['training_offset'],
        'TRAINING_SIZE': common['training_size'],
        'STAGE2_OFFSET': common['stage2_offset'],
        'KERNEL_JUMP': common['kernel_jump.address'],
        'KERNEL_WORD': common['kernel_jump.word'],
        'GPIO0_ADDRESS': common['gpio_addresses'][0],
        'GPIO0_VALUE': None,
        'GPIO1_ADDRESS': common['gpio_addresses'][1],
        'GPIO1_VALUE': common['gpio_common_values'][1],
        'GPIO2_ADDRESS': common['gpio_addresses'][2],
        'GPIO2_VALUE': common['gpio_common_values'][2],
        'GPIO3_ADDRESS': common['gpio_addresses'][3],
        'GPIO3_VALUE': common['gpio_common_values'][3],
        'GPIO4_ADDRESS': common['gpio_addresses'][4],
        'GPIO4_VALUE': common['gpio_common_values'][4],
        'GPIO5_ADDRESS': common['gpio_addresses'][5],
        'GPIO5_VALUE': None,
        'GPIO6_ADDRESS': common['gpio_addresses'][6],
        'GPIO6_VALUE': common['gpio_common_values'][6],
    }
    lines = ['/* Generated from the shared X-Processor Pro checked facts. */',
             '#ifndef V2_SHARED_FLASH_BINDINGS_GENERATED_H',
             '#define V2_SHARED_FLASH_BINDINGS_GENERATED_H',
             '#include "shared_common.generated.h"']
    for name, value in values.items():
        if value is not None:
            lines.append(f'#define {name} {value:#x}u')
    lines.append('#endif')
    return '\n'.join(lines) + '\n'


def _shared_catalog_header(bodies):
    lines = ['/* Generated from every registered X-Processor Pro SD boot v2 body. */',
             '#include "shared_common.generated.h"',
             'const struct v2_body_record v2_catalog[V2_CATALOG_COUNT] = {']
    for body in bodies:
        f = body['fields']
        bytes_list = lambda data: ', '.join(f'0x{b:02x}' for b in data)
        words = lambda data: ', '.join(f'0x{w:08x}u' for w in struct.unpack('>8I', data))
        imm = list(f['immediate_ranges']) + [(0, 0)] * (2 - len(f['immediate_ranges']))
        grp = list(f['group_ranges']) + [(0, 0, 0)] * (8 - len(f['group_ranges']))
        trig = list(f['trigger_sites']) + [0] * (3 - len(f['trigger_sites']))
        lines.append(f'''    {{
        .magic = {f['magic']:#x}u,
        .version = {f['version']:#x}u,
        .device_selector = {f['device_selector']}u,
        .record_size = {f['record_size']:#x}u,
        .crc32 = {f['crc32']:#x}u,
        .section_table_sha256 = {{{bytes_list(f['section_table_sha256'])}}},
        .firmware_id = {json.dumps(f['firmware_id'])},
        .stage2_size = {f['stage2_size']:#x}u,
        .stage2_sha256 = {{{bytes_list(f['stage2_sha256'])}}},
        .gpio0_value = {f['gpio0_value']:#x}u,
        .gpio5_value = {f['gpio5_value']:#x}u,
        .hook_payload = {f['hook_payload']:#x}u,
        .hook6_site = {f['hook6_site']:#x}u,
        .hook6_stock_word = {f['hook6_stock_word']:#x}u,
        .hook7_site = {f['hook7_site']:#x}u,
        .hook7_stock_word = {f['hook7_stock_word']:#x}u,
        .hook7_mapper = {f['hook7_mapper']:#x}u,
        .boot_source_flag_addr = {f['boot_source_flag_addr']:#x}u,
        .boot_source_flag_stock_word = {f['boot_source_flag_stock_word']:#x}u,
        .staging_addr = {f['staging_addr']:#x}u,
        .staging_size = {f['staging_size']:#x}u,
        .immediate_range_count = {len(f['immediate_ranges']):#x}u,
        .immediate_ranges = {{{{{imm[0][0]:#x}u, {imm[0][1]:#x}u}}, {{{imm[1][0]:#x}u, {imm[1][1]:#x}u}}}},
        .group_range_count = {len(f['group_ranges']):#x}u,
        .group_ranges = {{{{{grp[0][0]:#x}u, {grp[0][1]:#x}u, {grp[0][2]:#x}u}}, {{{grp[1][0]:#x}u, {grp[1][1]:#x}u, {grp[1][2]:#x}u}}, {{{grp[2][0]:#x}u, {grp[2][1]:#x}u, {grp[2][2]:#x}u}}, {{{grp[3][0]:#x}u, {grp[3][1]:#x}u, {grp[3][2]:#x}u}}, {{{grp[4][0]:#x}u, {grp[4][1]:#x}u, {grp[4][2]:#x}u}}, {{{grp[5][0]:#x}u, {grp[5][1]:#x}u, {grp[5][2]:#x}u}}, {{{grp[6][0]:#x}u, {grp[6][1]:#x}u, {grp[6][2]:#x}u}}, {{{grp[7][0]:#x}u, {grp[7][1]:#x}u, {grp[7][2]:#x}u}}}},
        .trigger_count = {len(f['trigger_sites']):#x}u,
        .trigger_sites = {{{trig[0]:#x}u, {trig[1]:#x}u, {trig[2]:#x}u}},
    }},''')
    lines.append('};')
    lines.append('const uint32_t v2_catalog_count = V2_CATALOG_COUNT;')
    return '\n'.join(lines) + '\n'


def bindings(facts, sf, mapping, rom, result):
    values = dict(V2_STAGING=facts['staging']['address'], V2_CAPACITY=facts['patch_file']['capacity'],
        V2_RESIDENT=facts['resident_space']['address'], V2_RESIDENT_SIZE=facts['resident_space']['size'],
        V2_RESULT=result, V2_ROM_STACK=rom['stack'],
        V2_HOOK6_SITE=sf['hooks']['unit6_loaded']['address'],
        V2_HOOK7_SITE=sf['hooks']['unit7_map']['address'])
    header = '/* Generated from checked loader and firmware facts. */\n#include <stdint.h>\n'
    header += ''.join(f'#define {name} {value:#x}\n' for name, value in values.items())
    header += '#define V2_FIRMWARE_ID ' + json.dumps(registry.release_identity(facts['firmware_id'])) + '\n'
    header += '#define V2_PATCH_NAME ' + json.dumps(facts['patch_file']['name']) + '\n'
    header += 'static const uint32_t v2_immediate_ranges[][2] __attribute__((unused)) = {\n'
    # A body with no immediate range gets one zero-size row, which fits no bytes.
    immediate = facts['immediate_ranges'] or [dict(address=0, size=0)]
    header += ''.join(f' {{{r["address"]:#x}, {r["size"]:#x}}},\n' for r in immediate) + '};\n'
    header += 'static const uint32_t v2_group_ranges[][3] __attribute__((unused)) = {\n'
    for low, high, unit in segments.ranges(mapping, sf['early_units']):
        group = 1 if unit == 6 else 2 if unit == 7 else 0
        header += f' {{{group}, {low:#x}, {high-low:#x}}},\n'
    header += '};\n'
    header += 'static const uint32_t v2_trigger_sites[3] __attribute__((unused)) = {' + ','.join(hex(t['address']) for t in facts['triggers']) + '};\n'
    return header


def rom_bindings(rom):
    return f'''/* Generated from the checked Agate ROM API. */
#include <stdint.h>
#define XPP_ROM_MOUNT ((int32_t (*)(uint32_t, void *)){rom['mount']:#x}u)
#define XPP_ROM_OPEN ((int32_t (*)(uint32_t, const char *)){rom['open']:#x}u)
#define XPP_ROM_READ ((int32_t (*)(uint32_t, void *, uint32_t, uint16_t *)){rom['read']:#x}u)
#define XPP_ROM_FILESYSTEM {rom['filesystem']:#x}u
#define XPP_ROM_SD_HOST {rom['sd_host']:#x}u
#define XPP_ROM_SD_CARD_FLAGS {rom['sd_card_flags']:#x}u
'''


def compile_sources(directory, sources, flags, inputs, *, build_root):
    from tools.boot_patch.xpp_resident import check_alignment
    objects = []
    for source in sources:
        obj = build_object(ObjectEdge(directory / 'arm-none-eabi-gcc', source, flags, inputs), root=build_root)
        inspect = lambda tool, *args: subprocess.check_output(
            [directory / ('arm-none-eabi-' + tool), *args, obj], text=True, timeout=30)
        check_alignment(inspect('readelf', '-A'), inspect('objdump', '-d'))
        objects.append(obj)
    return tuple(objects)


def compile_loader(directory, sources, flags, inputs, *, build_root):
    """The loader's objects, with FatFs as Thumb-2.

    That keeps a release-store loader within the warm restart's file limit.
    Entry, ROM calls and hooks stay in ARM mode.
    """
    fatfs = tuple(source for source in sources if source.parent == LIBS / 'fatfs/upstream')
    core = tuple(source for source in sources if source not in fatfs)
    objects = compile_sources(directory, core, flags, inputs, build_root=build_root)
    if fatfs:
        thumb = tuple('-mthumb' if flag == '-marm' else flag for flag in flags)
        objects += compile_sources(directory, fatfs, thumb, inputs, build_root=build_root)
    return objects


def check_release_file(elf, data):
    """Refuse a boot file the warm restart would refuse (fm_xpp_loader_size_valid)
    or whose stamped size is not its size."""
    stamped, = elf.get_section_by_name('.symtab').get_symbol_by_name('__ffboot_file_bytes')
    if stamped['st_value'] != len(data):
        raise ValueError(f'ROM loader file is {len(data):#x} bytes but its warm-restart stamp says '
                         f'{stamped["st_value"]:#x}: the linker script leaves a section out')
    if not ENTRY_ADDRESS < len(data) <= RELEASE_FILE_LIMIT:
        raise ValueError(f'ROM loader file is {len(data):#x} bytes; the warm restart takes at most '
                         f'{RELEASE_FILE_LIMIT:#x}')


def elf_bytes(path):
    elf = ELFFile(io.BytesIO(path.read_bytes()))
    sections = [s for s in elf.iter_sections() if s['sh_flags'] & 2 and s.data_size and s['sh_type'] != 'SHT_NOBITS']
    base = min(s['sh_addr'] for s in sections)
    data = bytearray(max(s['sh_addr'] + s.data_size for s in sections) - base)
    for section in sections:
        start = section['sh_addr'] - base
        data[start:start + section.data_size] = section.data()
    return base, bytes(data), elf


def flash_reader(directory, ff, sf, flags, *, build_root=None):
    """Compile the SD boot v2 flash reader with the loader's strict flags.

    The legacy xpp_flash_loader keeps its original source and pinned witness.
    """
    build_root = BUILD if build_root is None else build_root
    header = build_root / 'flash-bindings.generated.h'
    text = flash.bindings(ff, sf)
    write_if_changed(header, text)
    objects = compile_sources(directory, (FLASH_READER.resolve(),), flags, (header,), build_root=build_root)
    script = build_root / 'flash-reader.generated.ld'
    layout = f'''ENTRY({flash.ENTRY})
SECTIONS {{
 . = {ff['layout']['reader']:#x};
 .text : {{ *(.text.{flash.ENTRY}) *(.text*) *(.rodata*) }}
 .data : {{ *(.data*) }}
 .bss : {{ *(.bss*) *(COMMON) }}
 /DISCARD/ : {{ *(.comment) *(.note*) }}
}}
'''
    write_if_changed(script, layout)
    result = link(LinkEdge(directory / 'arm-none-eabi-ld', script, objects,
                            flags=('--gc-sections', '--no-undefined')), root=build_root)
    base, code, elf = elf_bytes(result.elf)
    if (base != ff['layout']['reader'] or elf['e_entry'] != base or
            any(s['sh_flags'] & 3 == 3 and s.data_size for s in elf.iter_sections())):
        raise ValueError('Flash reader has an unexpected entry or mutable allocation')
    provenance = dict(compiler=subprocess.check_output(
        [directory / 'arm-none-eabi-gcc', '--version'], text=True, timeout=30).splitlines()[0],
        flags=flags, tool_hashes=arm_tool_hashes(directory, ff),
        source_sha256=hashlib.sha256(FLASH_READER.read_bytes()).hexdigest(),
        bindings_sha256=hashlib.sha256(text.encode()).hexdigest(), linker_script=layout,
        code_sha256=hashlib.sha256(code).hexdigest())
    return code, provenance


def arm_tool_hashes(directory, facts):
    from toolchains import arm_gnu
    return arm_gnu.verified_files(directory, facts['compiler']['files'])


def _shared_identify_helper(directory, flags, build_root):
    """Link the low-RAM identify entry and catalog at SHARED_IDENTIFY_BASE."""
    inputs = (build_root / 'flash-bindings.generated.h',
              build_root / 'shared_common.generated.h',
              build_root / 'shared_catalog.generated.h',
              COMPONENT / 'shared_loader.h')
    objects = compile_sources(directory, (FLASH_READER, COMPONENT / 'shared_catalog.c'),
                              flags, inputs, build_root=build_root)
    script = build_root / 'shared-identify.generated.ld'
    layout_text = f'''ENTRY(v2_shared_identify_entry)
SECTIONS {{
 . = {SHARED_IDENTIFY_BASE:#x};
 .text : {{ *(.text.v2_shared_identify_entry) *(.text*) *(.rodata*) }}
 /DISCARD/ : {{ *(.comment) *(.note*) *(.ARM.attributes) }}
}}
'''
    write_if_changed(script, layout_text)
    result = link(LinkEdge(directory / 'arm-none-eabi-ld', script, objects,
                           flags=('--gc-sections', '--no-undefined')), root=build_root)
    base, code, elf = elf_bytes(result.elf)
    allocated = [s.name for s in elf.iter_sections() if s['sh_flags'] & 2 and s.data_size]
    if (base != SHARED_IDENTIFY_BASE or elf['e_entry'] != base or
            allocated != ['.text'] or base + len(code) > ENTRY_ADDRESS):
        raise ValueError('Shared identify helper has an unexpected layout')
    return code


def _shared_flash_reader(directory, ff, flags, build_root):
    """Compile the shared flash reader with its record catalog at layout.reader."""
    layout = ff['layout']
    reader_source = FLASH_READER
    catalog_source = COMPONENT / 'shared_catalog.c'
    inputs = (build_root / 'flash-bindings.generated.h',
              build_root / 'shared_common.generated.h',
              build_root / 'shared_catalog.generated.h',
              COMPONENT / 'shared_loader.h')
    objects = compile_sources(directory, (reader_source, catalog_source), flags,
                              inputs, build_root=build_root)
    script = build_root / 'flash-reader.generated.ld'
    reader_at = layout['reader']
    layout_text = f'''ENTRY({flash.ENTRY})
SECTIONS {{
 . = {reader_at:#x};
 .text : {{ *(.text.{flash.ENTRY}) *(.text*) *(.rodata*) }}
 .data : {{ *(.data*) }}
 .bss : {{ *(.bss*) *(COMMON) }}
 /DISCARD/ : {{ *(.comment) *(.note*) }}
}}
'''
    write_if_changed(script, layout_text)
    result = link(LinkEdge(directory / 'arm-none-eabi-ld', script, objects,
                           flags=('--gc-sections', '--no-undefined')), root=build_root)
    base, code, elf = elf_bytes(result.elf)
    if (base != reader_at or elf['e_entry'] != base or
            any(s['sh_flags'] & 3 == 3 and s.data_size for s in elf.iter_sections())):
        raise ValueError('Shared flash reader has an unexpected entry or mutable allocation')
    provenance = dict(
        compiler=subprocess.check_output(
            [directory / 'arm-none-eabi-gcc', '--version'], text=True, timeout=30).splitlines()[0],
        flags=list(flags), tool_hashes=arm_tool_hashes(directory, ff),
        source_sha256=hashlib.sha256(reader_source.read_bytes()).hexdigest(),
        catalog_sha256=hashlib.sha256(catalog_source.read_bytes()).hexdigest(),
        bindings_sha256=hashlib.sha256((build_root / 'flash-bindings.generated.h').read_bytes()).hexdigest(),
        linker_script=layout_text, code_sha256=hashlib.sha256(code).hexdigest())
    return code, provenance


def _shared_hooks(directory, flags, common, bodies, build_root):
    """Link the one position-independent hook blob and check every hook site."""
    state = common['V2_RESULT'] + SHARED_STATE_OFFSET
    template = Template((COMPONENT / 'hooks.S').read_text()).substitute(
        shared='1', state=hex(state), result=hex(common['V2_RESULT']),
        hook6_site='0', hook6_word='0', hook6_branch='0',
        hook7_site='0', hook7_word='0', hook7_branch='0',
        flag='0', mapper='0', lamp='0', lamp_green='0', lamp_red='0')
    source = build_root / 'hooks.generated.c'
    write_if_changed(source, '__asm__(' + json.dumps(
        '.syntax unified\n.arch armv7-a\n.arm\n.text\n'
        '.global v2_hooks\nv2_hooks:\n' + template) + ');\n')
    obj = compile_sources(directory, (source,), flags, (COMPONENT / 'hooks.S',),
                          build_root=build_root)

    def link_at(at):
        script = build_root / f'hooks-{at:x}.generated.ld'
        write_if_changed(script, f'ENTRY(v2_hooks)\nSECTIONS {{ . = {at:#x}; .text : {{ *(.text*) }} }}\n')
        return link(LinkEdge(directory / 'arm-none-eabi-ld', script, obj,
                             flags=('--gc-sections', '--no-undefined')), root=build_root)

    _, hooks, _ = elf_bytes(link_at(0).elf)
    probe, other, _ = elf_bytes(link_at(0x1000).elf)
    if probe != 0x1000 or other != hooks or len(hooks) % 4:
        raise ValueError('Shared hook blob depends on its load address')
    for body in bodies:
        fields = body['fields']
        hook = fields['hook_payload']
        if (hook % 4 or fields['stage2_size'] > hook or
                hook + len(hooks) > common['V2_RESIDENT']):
            raise ValueError('Shared hook blob does not fit one body payload')
    return hooks


def _shared_transport(reader, hooks, bodies, common, toolchain):
    """Place the shared reader, continuation and hooks in the low file image."""
    ff = bodies[0]['flash']
    sf = bodies[0]['segment']
    layout = ff['layout']
    base, body_at = layout['reader'], layout['file_body']
    result, result_size, stack_low = layout['result'], layout['result_size'], layout['stack_low']
    payload_end = common['payload.end']
    sector = layout['sector_size']
    if (not reader or not hooks or len(reader) % 4 or len(hooks) % 4 or
            any(value % 4 for value in (base, result, stack_low)) or
            sf['stage2']['size'] > common['V2_RESIDENT'] or
            not result + result_size <= stack_low < base < payload_end or
            body_at < 4 or body_at % 4 or sector != 512):
        raise ValueError('Invalid shared flash-loader layout')
    for body in bodies:
        fields = body['fields']
        hook = fields['hook_payload']
        if not fields['stage2_size'] <= hook < hook + len(hooks) <= common['V2_RESIDENT']:
            raise ValueError('Shared hooks overlap the stage-2 or resident space')
    high_return = base + len(reader)
    reset_entry = ff['reset_entry']
    if not 0 <= reset_entry < min(body['fields']['stage2_size'] for body in bodies) or reset_entry % 4:
        raise ValueError('Invalid shared stage-2 reset entry')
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
    if base + len(body) > payload_end:
        raise ValueError('Shared flash reader exceeds its reservation')
    state = common['V2_RESULT'] + SHARED_STATE_OFFSET
    stub = segments.assemble(f'''
        cpsid if
        mrc p15, 0, r0, c0, c0, 5
        and r0, r0, #3
        cmp r0, #0
        bne hang
        mrc p15, 0, r0, c1, c0, 0
        tst r0, #5
        bne hang
        {flash.const('r0', body_at)}
        {flash.const('r1', base)}
        {flash.const('r2', len(body))}
        bl copy
        {flash.const('r4', state)}
        ldr r5, [r4, #4]
        cmp r5, #0
        beq skip_hooks
        {flash.const('r0', body_at + len(body))}
        mov r1, r5
        {flash.const('r2', len(hooks))}
        bl copy
    skip_hooks:
        dsb sy
        mov r0, #0
        mcr p15, 0, r0, c7, c1, 0
        mcr p15, 0, r0, c7, c1, 6
        dsb sy
        isb sy
        {flash.const('sp', base)}
        {flash.const('lr', high_return)}
        {flash.const('r12', base)}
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
        raise ValueError('Shared flash relocation stub exceeds its file reservation')
    data = stub + bytes(body_at - len(stub)) + body + hooks
    data += bytes(-len(data) % sector)
    layout_info = dict(
        reader=[base, base + len(body)], stack=[stack_low, base],
        result=[result, result + result_size], high_return=high_return,
        stub_size=len(stub), reader_file_offset=body_at,
        hooks_file_offset=body_at + len(body), hook_code_bytes=len(hooks),
        hooks={body['firmware_id']: [body['fields']['hook_payload'],
                                    body['fields']['hook_payload'] + len(hooks)]
               for body in bodies})
    return data, layout_info


def build(firmware_id='xt20-211', *, toolchain, experimental_fast_sd=False,
          release_store=False, autostart=False, root=None, settings_generated=None,
          shared=False):
    if shared:
        return build_shared(firmware_id, toolchain=toolchain,
                            experimental_fast_sd=experimental_fast_sd,
                            release_store=release_store, autostart=autostart,
                            root=root, settings_generated=settings_generated)
    if release_store and experimental_fast_sd:
        raise ValueError('The release store has its own SD driver')
    facts, sf, ff, mapping, rom, ffsys = load(firmware_id)
    directory = flash.checked_toolchain(toolchain, ff)
    root = BUILD if root is None else Path(root)
    build_root = root / 'release-store' if release_store else root
    build_root.mkdir(parents=True, exist_ok=True)
    result = (ff['layout']['result'] + ff['layout']['result_size'] + 63) & ~63
    if result + 16 > ff['layout']['stack_low']:
        raise ValueError('No room for SFV2 result beside SFR1')
    header = build_root / 'loader_bindings.generated.h'
    rom_header = build_root / 'rom_bindings.generated.h'
    loader_bindings = bindings(facts, sf, mapping, rom, result)
    staging = facts['staging']
    staging_end = staging['address'] + staging['size']
    bss_address = ''
    bss_limit = sf['payload']['address']
    if release_store:
        # Leave the SFR1 and SFV2 diagnostics in their own cache lines.
        record_address = facts['release_record_space']['address']
        if (facts['release_record_space']['size'] != 64 or record_address % 64 or
                record_address < result + 64 or record_address + 64 > ff['layout']['stack_low']):
            raise ValueError('No room for the release record beside SFV2')
        if staging['size'] <= RELEASE_WORK_SIZE or staging_end % 512:
            raise ValueError('No aligned release-store workspace in staging')
        bss_address = hex(staging_end - RELEASE_WORK_SIZE)
        bss_limit = staging_end - RELEASE_STACK_SIZE
        loader_bindings += f'#define V2_RELEASE_CAPACITY {staging["size"] - RELEASE_WORK_SIZE:#x}\n'
        loader_bindings += f'#define V2_RELEASE_STACK {staging_end:#x}\n'
        loader_bindings += f'#define V2_RELEASE_RECORD {record_address:#x}\n'
    write_if_changed(header, loader_bindings)
    write_if_changed(rom_header, rom_bindings(rom))
    includes = (build_root, COMPONENT, PATCH / 'include', PATCH.parent / 'boot-patch-format/include',
                PATCH.parent / 'caches/include', LIBS / 'word-access/include',
                LIBS / 'boot-handoff/include')
    flags = (*flash.FLAGS, '-mno-unaligned-access',
             *(arg for path in includes for arg in ('-I', str(path))))
    sources = (COMPONENT / 'start.c', COMPONENT / 'loader.c', COMPONENT / 'rom_file.c',
               PATCH / 'camera/boot_patch.c', PATCH.parent / 'boot-patch-format/format.c', PATCH.parent / 'caches/xpp/boot/cache_armv7a.c', LIBS / 'word-access/word_access.c')
    loader_flags = flags
    if experimental_fast_sd:
        sources += (COMPONENT / 'fast_sd.c',)
        loader_flags += ('-DXPP_SD_BOOT_V2_FAST_SD',)
    archive = None
    if release_store:
        from tools.sd_boot import xpp_release_card
        release_sources, release_flags, archive = xpp_release_card.inputs(
            LIBS, COMPONENT, directory / 'arm-none-eabi-gcc', exfat=True,
            settings_generated=settings_generated)
        sources += (*release_sources, RELEASE_RECORD / 'stage2_record.c')
        loader_flags += ('-DXPP_SD_BOOT_V2_RELEASE_STORE',
                         f'-I{RELEASE_RECORD / "include"}', *release_flags)
    objects = compile_loader(directory, sources, loader_flags, (header, rom_header), build_root=build_root)
    script = build_root / 'loader.generated.ld'
    write_if_changed(script, f'''ENTRY(xpp_sd_boot_v2_entry)
SECTIONS {{
 . = {ENTRY_ADDRESS:#x};
{FILE_SECTIONS}
 .bss {bss_address} (NOLOAD) : {{ . = ALIGN(4); __bss_start = .; *(.bss*) *(COMMON) __bss_end = .; }}
 /DISCARD/ : {{ *(.comment) *(.note*) }}
 ASSERT(ADDR(.data) + SIZEOF(.data) <= {sf['payload']['address']:#x}, "loader overlaps hook payload")
 ASSERT(__bss_end <= {bss_limit:#x}, "loader BSS overlaps the next allocation")
}}
''')
    linked = link(LinkEdge(directory / 'arm-none-eabi-ld', script, objects, archive=archive,
                            flags=('--gc-sections', '--no-undefined')), root=build_root)
    base, program, elf = elf_bytes(linked.elf)
    if base + len(program) > sf['payload']['address']:
        raise ValueError('Fixed loader overlaps hook payload')
    if base != ENTRY_ADDRESS or elf['e_entry'] != ENTRY_ADDRESS:
        raise ValueError('Fixed-loader entry differs')
    h6, h7 = sf['hooks']['unit6_loaded'], sf['hooks']['unit7_map']
    hook_base = sf['payload']['address']
    lamp = ff.get('progress_lamp', dict(port=0, green=0, red=0))
    template = Template((COMPONENT / 'hooks.S').read_text()).substitute(
        shared='0', state='0',
        hook6_site=hex(h6['address']), hook6_word=hex(h6['word']),
        hook6_branch=hex(segments.branch(h6['address'], hook_base + 4)),
        hook7_site=hex(h7['address']), hook7_word=hex(segments.branch(h7['address'], h7['call'], True)),
        hook7_branch=hex(segments.branch(h7['address'], hook_base + 8, True)),
        flag=hex(sf['stage2']['boot_source_flag']['address']), mapper=hex(h7['call']), result=hex(result),
        lamp=hex(lamp['port']), lamp_green=hex(lamp['green']), lamp_red=hex(lamp['red']))
    hook_source = build_root / 'hooks.generated.c'
    write_if_changed(hook_source, '__asm__(' + json.dumps('.syntax unified\n.arch armv7-a\n.arm\n.text\n'
        '.global v2_hooks\nv2_hooks:\n' + template) + ');\n')
    hook_obj = compile_sources(directory, (hook_source,), flags, (COMPONENT / 'hooks.S',), build_root=build_root)
    hook_script = build_root / 'hooks.generated.ld'
    write_if_changed(hook_script, f'ENTRY(v2_hooks)\nSECTIONS {{ . = {hook_base:#x}; .text : {{ *(.text*) }} }}\n')
    hook_link = link(LinkEdge(directory / 'arm-none-eabi-ld', hook_script, hook_obj,
                               flags=('--gc-sections', '--no-undefined')), root=build_root)
    _, hooks, _ = elf_bytes(hook_link.elf)
    if hook_base + len(hooks) > facts['resident_space']['address']:
        raise ValueError('Fixed hooks overlap resident')
    reader, provenance = flash_reader(directory, ff, sf, flags, build_root=build_root)
    transport, layout = flash.transport(reader, hooks, ff, sf, toolchain=directory)
    if len(transport) > ENTRY_ADDRESS:
        raise ValueError('Flash transport overlaps ROM loader')
    data = bytearray(transport) + bytes(ENTRY_ADDRESS-len(transport)) + program
    struct.pack_into('<I', data, 0, segments.branch(0, ENTRY_ADDRESS))
    data += bytes(-len(data) % ff['layout']['sector_size'])
    if release_store:
        check_release_file(elf, data)
    files = {'ffboot.bin': bytes(data), 'ffsys.bin': ffsys}
    source_paths = (*sources, COMPONENT / 'hooks.S', COMPONENT / 'rom-api.json', Path(__file__),
                    Path(flash.__file__), FLASH_READER, Path(segments.__file__),
                    stock_facts.firmware_file(registry.load(firmware_id), 'sd-boot-v2.json'))
    if release_store:
        source_paths += (Path(xpp_release_card.__file__), COMPONENT / 'release_card.h',
                         RELEASE_RECORD / 'include/x70_ota_stage2.h',
                         RELEASE_RECORD / 'include/fm_xpp_loader_stamp.h')
    if autostart:
        from . import xpp_sd_autostart
        autostart_facts = xpp_sd_autostart.load_facts(firmware_id)
        files[xpp_sd_autostart.MANIFEST_NAME] = xpp_sd_autostart.sd_card_manifest(files['ffboot.bin'], autostart_facts)
        source_paths += (Path(xpp_sd_autostart.__file__),
                         stock_facts.firmware_file(registry.load(firmware_id), 'sd-autostart.json'))
    if experimental_fast_sd:
        source_paths += (COMPONENT / 'fast_sd.h',)
    manifest = dict(format_version=1, kind='xpp-fixed-sd-boot-v2-loader', firmware_id=firmware_id,
        source_sha256=facts['source_sha256'], rom_sha256=rom['rom_sha256'], result_address=result,
        resident_space=facts['resident_space'], staging=facts['staging'], flash_layout=layout,
        compiler=provenance, flags=loader_flags, entry_address=ENTRY_ADDRESS,
        source_hashes={str(p.relative_to(registry.ROOT)) if p.is_relative_to(registry.ROOT) else 'settings/' + p.name:
                       hashlib.sha256(p.read_bytes()).hexdigest() for p in source_paths},
        files={n: dict(size=len(b), sha256=hashlib.sha256(b).hexdigest()) for n, b in files.items()},
        qualification='Offline construction; real ROM reader gate and separate graph boots; no camera acceptance')
    if release_store:
        manifest['release_store'] = dict(record_address=record_address,
                                        patch_capacity=staging['size'] - RELEASE_WORK_SIZE,
                                        workspace_address=int(bss_address, 0), workspace_size=RELEASE_WORK_SIZE,
                                        stack_size=RELEASE_STACK_SIZE,
                                        runtime_sha256=hashlib.sha256(archive.read_bytes()).hexdigest())
        manifest['qualification'] = 'Release-store loader for emulator use only'
    if experimental_fast_sd:
        manifest['qualification'] = 'Experimental SD host programming for emulator use only'
        manifest['experimental_fast_sd'] = True
    return files, manifest


def build_shared(firmware_id='xt20-211', *, toolchain, experimental_fast_sd=False,
                 release_store=False, autostart=False, root=None, settings_generated=None):
    """Build one FFBOOT.BIN shared by every registered XPP SD boot v2 body."""
    if release_store and experimental_fast_sd:
        raise ValueError('The release store has its own SD driver')
    bodies = shared_catalog()
    selected = next((body for body in bodies if body['firmware_id'] == firmware_id), None)
    if selected is None:
        raise ValueError(f'{firmware_id}: not an X-Processor Pro body with SD boot v2 facts')
    facts, sf, ff, mapping, rom, ffsys = (
        selected['facts'], selected['segment'], selected['flash'], selected['mapping'],
        selected['rom'], selected['ffsys'])
    directory = flash.checked_toolchain(toolchain, ff)
    root = BUILD if root is None else Path(root)
    build_root = root / 'release-store' if release_store else root
    build_root.mkdir(parents=True, exist_ok=True)
    common = selected['common']
    result = common['V2_RESULT']
    release = _shared_release_workspace(bodies) if release_store else None
    shared_common_path = build_root / 'shared_common.generated.h'
    header = build_root / 'loader_bindings.generated.h'
    rom_header = build_root / 'rom_bindings.generated.h'
    flash_header = build_root / 'flash-bindings.generated.h'
    catalog_header = build_root / 'shared_catalog.generated.h'
    write_if_changed(shared_common_path,
                     _shared_common_header(common, bodies, release_store, release))
    write_if_changed(header, _shared_loader_bindings(common, bodies, release_store, release))
    write_if_changed(rom_header, rom_bindings(rom))
    write_if_changed(flash_header, _shared_flash_bindings(common, bodies))
    write_if_changed(catalog_header, _shared_catalog_header(bodies))
    includes = (build_root, COMPONENT, PATCH / 'include', PATCH.parent / 'boot-patch-format/include',
                PATCH.parent / 'caches/include', LIBS / 'word-access/include',
                LIBS / 'boot-handoff/include')
    flags = (*flash.FLAGS, '-mno-unaligned-access', '-DXPP_SD_BOOT_V2_SHARED_LOADER',
             *(arg for path in includes for arg in ('-I', str(path))))
    sources = (COMPONENT / 'start.c', COMPONENT / 'loader.c', COMPONENT / 'rom_file.c',
               PATCH / 'camera/boot_patch.c', PATCH.parent / 'boot-patch-format/format.c', PATCH.parent / 'caches/xpp/boot/cache_armv7a.c', LIBS / 'word-access/word_access.c')
    loader_flags = flags
    if experimental_fast_sd:
        sources += (COMPONENT / 'fast_sd.c',)
        loader_flags += ('-DXPP_SD_BOOT_V2_FAST_SD',)
    archive = None
    if release_store:
        from tools.sd_boot import xpp_release_card
        release_sources, release_flags, archive = xpp_release_card.inputs(
            LIBS, COMPONENT, directory / 'arm-none-eabi-gcc', exfat=True,
            settings_generated=settings_generated)
        sources += (*release_sources, RELEASE_RECORD / 'stage2_record.c')
        loader_flags += ('-DXPP_SD_BOOT_V2_RELEASE_STORE',
                         f'-I{RELEASE_RECORD / "include"}', *release_flags)
    min_hook_payload = min(body['fields']['hook_payload'] for body in bodies)
    if release_store:
        workspace, stack_top, bss_limit = release
        bss_address = hex(workspace)
    else:
        bss_address = ''
        bss_limit = min_hook_payload
    inputs = (header, rom_header, flash_header, catalog_header,
              COMPONENT / 'shared_loader.h')
    objects = compile_loader(directory, sources, loader_flags, inputs, build_root=build_root)
    script = build_root / 'loader.generated.ld'
    write_if_changed(script, f'''ENTRY(xpp_sd_boot_v2_entry)
SECTIONS {{
 . = {ENTRY_ADDRESS:#x};
{FILE_SECTIONS}
 .bss {bss_address} (NOLOAD) : {{ . = ALIGN(4); __bss_start = .; *(.bss*) *(COMMON) __bss_end = .; }}
 /DISCARD/ : {{ *(.comment) *(.note*) }}
 ASSERT(ADDR(.data) + SIZEOF(.data) <= {min_hook_payload:#x}, "loader overlaps hook payload")
 ASSERT(__bss_end <= {bss_limit:#x}, "loader BSS overlaps the next allocation")
}}
''')
    linked = link(LinkEdge(directory / 'arm-none-eabi-ld', script, objects, archive=archive,
                           flags=('--gc-sections', '--no-undefined')), root=build_root)
    base, program, elf = elf_bytes(linked.elf)
    if base != ENTRY_ADDRESS or elf['e_entry'] != ENTRY_ADDRESS:
        raise ValueError('Shared fixed-loader entry differs')
    if base + len(program) > min_hook_payload:
        raise ValueError('Shared fixed loader overlaps hook payload')
    hooks = _shared_hooks(directory, flags, common, bodies, build_root)
    identify = _shared_identify_helper(directory, flags, build_root)
    reader, provenance = _shared_flash_reader(directory, ff, flags, build_root)
    transport, layout = _shared_transport(reader, hooks, bodies, common, toolchain=directory)
    if len(transport) > SHARED_IDENTIFY_BASE:
        raise ValueError('Shared transport overlaps the identify helper')
    transport = transport + bytes(SHARED_IDENTIFY_BASE - len(transport)) + identify
    if len(transport) > ENTRY_ADDRESS:
        raise ValueError('Shared low image overlaps the ROM loader')
    data = bytearray(transport) + bytes(ENTRY_ADDRESS - len(transport)) + program
    struct.pack_into('<I', data, 0, segments.branch(0, ENTRY_ADDRESS))
    data += bytes(-len(data) % ff['layout']['sector_size'])
    if release_store:
        check_release_file(elf, data)
    files = {'ffboot.bin': bytes(data), 'ffsys.bin': ffsys}
    source_paths = [*sources, COMPONENT / 'hooks.S', COMPONENT / 'shared_loader.h',
                    COMPONENT / 'shared_catalog.c', FLASH_READER, COMPONENT / 'rom-api.json',
                    Path(__file__), Path(flash.__file__), Path(segments.__file__)]
    for body in bodies:
        for name in ('sd-boot-v2.json', 'segment-loader.json', 'flash-loader.json',
                     'update-load-map.json'):
            source_paths.append(stock_facts.firmware_file(body['entry'], name))
    if release_store:
        source_paths += (Path(xpp_release_card.__file__), COMPONENT / 'release_card.h',
                         RELEASE_RECORD / 'include/x70_ota_stage2.h',
                         RELEASE_RECORD / 'include/fm_xpp_loader_stamp.h')
    if autostart:
        from . import xpp_sd_autostart
        autostart_facts = xpp_sd_autostart.load_facts(firmware_id)
        files[xpp_sd_autostart.MANIFEST_NAME] = xpp_sd_autostart.sd_card_manifest(
            files['ffboot.bin'], autostart_facts)
        source_paths += (Path(xpp_sd_autostart.__file__),
                         stock_facts.firmware_file(registry.load(firmware_id), 'sd-autostart.json'))
    if experimental_fast_sd:
        source_paths.append(COMPONENT / 'fast_sd.h')
    catalog_bytes = b''.join(body['record'] for body in bodies)
    catalog_meta = dict(
        catalog_count=len(bodies), record_version=SHARED_RECORD_VERSION,
        record_size=SHARED_RECORD_SIZE, catalog_sha256=hashlib.sha256(catalog_bytes).hexdigest(),
        identify_base=SHARED_IDENTIFY_BASE, identify_bytes=len(identify),
        table_flash_offset=common['table.flash_offset'], table_size=common['table.size'],
        records=[dict(firmware_id=body['firmware_id'], device_selector=body['device_selector'],
                      section_table_sha256=body['fields']['section_table_sha256'].hex(),
                      crc32=body['fields']['crc32'],
                      stage2_size=body['fields']['stage2_size'],
                      hook_payload=body['fields']['hook_payload'],
                      staging_address=body['fields']['staging_addr'],
                      staging_size=body['fields']['staging_size'])
                 for body in bodies])
    manifest = dict(
        format_version=1, kind='xpp-fixed-sd-boot-v2-loader', firmware_id=firmware_id,
        source_sha256=facts['source_sha256'], rom_sha256=rom['rom_sha256'],
        result_address=result, resident_space=facts['resident_space'],
        staging=facts['staging'], flash_layout=layout, compiler=provenance,
        flags=loader_flags, entry_address=ENTRY_ADDRESS,
        source_hashes={str(p.relative_to(registry.ROOT)) if p.is_relative_to(registry.ROOT)
                       else 'settings/' + p.name: hashlib.sha256(p.read_bytes()).hexdigest()
                       for p in source_paths},
        files={n: dict(size=len(b), sha256=hashlib.sha256(b).hexdigest())
               for n, b in files.items()},
        shared=catalog_meta,
        qualification='Offline construction; shared XPP catalog; real ROM reader gate and '
                      'separate graph boots; no camera acceptance')
    if release_store:
        manifest['release_store'] = dict(
            record_address=common['V2_RELEASE_RECORD'],
            patch_capacity=facts['staging']['size'],
            workspace_address=release[0], workspace_size=SHARED_RELEASE_WORKSPACE_SIZE,
            stack_size=SHARED_RELEASE_STACK_SIZE,
            runtime_sha256=hashlib.sha256(archive.read_bytes()).hexdigest())
        manifest['qualification'] = (
            'Offline shared release-store build. Hardware testing applies only to the documented '
            'camera, selector and payload. See firmware/x-processor-pro/sd-boot-v2-loader/README.md.')
    if experimental_fast_sd:
        manifest['qualification'] = 'Experimental SD host programming for emulator use only'
        manifest['experimental_fast_sd'] = True
    return files, manifest


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('firmware_id')
    parser.add_argument('--toolchain', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--experimental-fast-sd', action='store_true', help='Emulator use only')
    parser.add_argument('--release-store', action='store_true', help='Read an A/B release store in the emulator')
    parser.add_argument('--autostart', action='store_true', help='write FFAUTO.BIN for normal power-on')
    parser.add_argument('--shared', action='store_true', help='build the shared X-Processor Pro FFBOOT')
    args = parser.parse_args(argv)
    output = args.output.resolve()
    if not output.is_relative_to(registry.ROOT) or subprocess.run(
            ['git', 'check-ignore', '--quiet', str(output / 'manifest.json')], cwd=registry.ROOT,
            timeout=30).returncode:
        parser.error('output must be an ignored directory inside the worktree')
    if output.exists():
        parser.error('output must be fresh')
    files, manifest = build(args.firmware_id, toolchain=args.toolchain,
                            experimental_fast_sd=args.experimental_fast_sd,
                            release_store=args.release_store, autostart=args.autostart,
                            shared=args.shared)
    output.mkdir(parents=True)
    for name, data in files.items():
        (output / name).write_bytes(data)
    (output / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    print(json.dumps(manifest['files'], indent=2))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
