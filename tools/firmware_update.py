"""Build a stock-updater DAT from an image mod and its checked target policy.

EXR Processor II (type 4) is packaged here; X-Processor 4 (type 6) in `firmware_update_xp4`.
"""
import argparse
import json
from pathlib import Path
import struct

ROOT = Path(__file__).resolve().parents[1]
from fujimod import firmware, recovery
from tools import firmware_registry as registry
from tools.sd_boot import image, mods


def word(data, offset):
    return struct.unpack_from('<I', data, offset)[0]


def validate_container(source, stock):
    """Validate the main checksum and both unchanged stock preservation lists."""
    if len(stock) >= 4 and word(stock, 0) == 6:
        # X-Processor 4 container: five integrity words, no preservation lists.
        from tools import firmware_update_xp4
        return firmware_update_xp4.validate_container(source, stock)
    if len(source) != len(stock) or len(source) < 0x25c or word(source, 0) != 4:
        raise ValueError('Update container type or size differs from stock')
    if source[:0x20c] != stock[:0x20c] or source[0x210:0x25c] != stock[0x210:0x25c]:
        raise ValueError('Update identity, version, selectors or preservation descriptors changed')
    offset, size = struct.unpack_from('<2I', source, 0x23c)
    if offset != 0 or size < 32 or 0x25c + size > len(source):
        raise ValueError('Invalid main update extent')
    inverted = registry.invert(source)
    if word(source, 0x20c) != (~sum(inverted[0x25c:0x25c + size]) & 0xffffffff):
        raise ValueError('Update main checksum differs')
    end = 0x25c + size
    for at in (0x244, 0x250):
        start, count, checksum = struct.unpack_from('<3I', source, at)
        # The stock header decoder (X70 0x010e2888, X-E2S 0x0110876c) reads a
        # list only when all three words pass this test.
        if start == 0xffffffff or not count or not checksum:
            continue
        if count > 0x10000:
            raise ValueError('Update preservation list exceeds the stock limit')
        payload = source[end:end + count]
        if start + 0x25c != end or len(payload) != count or payload != stock[end:end + count]:
            raise ValueError('Update preservation list changed or truncated')
        if (~sum(payload) & 0xffffffff) != checksum:
            raise ValueError('Update preservation checksum differs')
        end += count
    if end != len(source):
        raise ValueError('Trailing update bytes')
    return inverted


# Stock loader routines the reference preload policy calls: the bl closure of
# the section-4 decoder (0x2278) and NAND block reader (0x2164).
LOADER_CODE = (0x20c4, 0x4214)
# The section-4 decoder's own block buffer pointer, reused as preload scratch.
LOADER_BUFFER = 0x445c


MOVE_IMMEDIATE = ('movw', 'movt')
LOADER_BYTES = 0x40000


def same_code_but_data(code, reference):
    """The same A32 instructions, except where the loader's data moved.

    Sibling loaders keep their globals and geometry constants at other
    addresses or values: `movw`/`movt` immediates may differ, and a literal
    word may differ when both values lie in the loader and move by a shift
    one of the `movw` immediates also shows. The preload only calls these
    readers at fixed offsets, so neither changes the policy.
    """
    import capstone
    if len(code) != len(reference) or len(code) % 4:
        return False
    disassembler = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_ARM)
    disassembler.detail = True
    shifts, literals = set(), []
    for offset in range(0, len(code), 4):
        ours, theirs = code[offset:offset + 4], reference[offset:offset + 4]
        if ours == theirs:
            continue
        a = next(disassembler.disasm(ours, offset), None)
        b = next(disassembler.disasm(theirs, offset), None)
        if (a is not None and b is not None and a.mnemonic == b.mnemonic
                and a.mnemonic.startswith(MOVE_IMMEDIATE)
                and a.op_str.split(',')[0] == b.op_str.split(',')[0]):
            if a.mnemonic.startswith('movw'):
                shifts.add(a.operands[1].imm - b.operands[1].imm)
            continue
        literals.append((struct.unpack('<I', ours)[0], struct.unpack('<I', theirs)[0]))
    return all(ours < LOADER_BYTES and theirs < LOADER_BYTES and ours - theirs in shifts
               for ours, theirs in literals)


REFERENCE_TARGET = ROOT / 'decomp/mods/targets/x70-110.json'


def reference_policy():
    """The X70's checked flash-update policy, the reference every sibling is compared with."""
    return json.loads(REFERENCE_TARGET.read_text())['flash_update']


def preload_policy(firmware_id, reference=None):
    """The stock loader's preload ABI on a body whose loader matches the X70's.

    Format, stream alignment, preloaded units and the loader call, readers and
    scratch buffer; no flash storage. `boot_schedule` uses it, and
    `locate_policy` adds the storage a flashable update also needs.
    """
    reference = reference or reference_policy()
    entry, document, inverted = image.load_facts(firmware_id)
    _, reference_document, reference_inverted = image.load_facts('x70-110')
    mapping = document['facts']['load_map']['value']
    if mapping['flash_dat_bias'] != 0x25c:
        raise ValueError('Flash-update policy requires a type-4 payload')
    loader = reference['preload']
    from tools import sd_boot_v2_stage1_internal_flash
    code_space = sd_boot_v2_stage1_internal_flash.load_facts(firmware_id)[1]['code_space']

    def code(load_map, data):
        base = load_map['loader_dat']
        return word(data, base + loader['call']), data[base + LOADER_CODE[0]:base + LOADER_CODE[1]]
    call, readers = code(mapping, inverted)
    reference_call, reference_readers = code(reference_document['facts']['load_map']['value'],
                                             reference_inverted)
    if call != reference_call or not same_code_but_data(readers, reference_readers):
        raise ValueError('Stock loader call or NAND readers differ from the X70 reference')
    if word(inverted, mapping['loader_dat'] + LOADER_BUFFER) != loader['scratch']:
        raise ValueError('Stock loader block buffer differs from the preload scratch')
    offset = mapping['loader_dat'] + code_space['address']
    if (code_space['address'] + code_space['capacity'] > mapping['loader_size']
            or inverted[offset:offset + code_space['capacity']] != b'\xff' * code_space['capacity']):
        raise ValueError('Loader code allocation is not erased')
    if any(unit['flash_offset'] % reference['alignment'] for unit in mapping['units']):
        raise ValueError('Stock flash units are not block aligned')
    return {key: reference[key] for key in ('format', 'alignment', 'preload_units', 'preload')}


def boot_schedule(firmware_id):
    """The stream block and preloaded units a boot patch schedules with.

    A body whose stock loader matches the X70's streams overlays in its flash
    blocks (`preload_policy`). A body that copies overlays with the transfer
    engine (X20) reports smaller chunks; its mod target declares that chunk as
    `boot_patch_stream_block`. The preloaded units are the reference's either way.
    """
    target = json.loads((ROOT / 'decomp/mods/targets' / f'{firmware_id}.json').read_text())
    block = target.get('boot_patch_stream_block')
    if block is None:
        policy = preload_policy(firmware_id)
        return dict(alignment=policy['alignment'], preload_units=policy['preload_units'])
    return dict(alignment=int(block, 0), preload_units=reference_policy()['preload_units'])


def locate_policy(firmware_id, reference=None):
    """The preload ABI plus this body's flash storage for the preloaded copies."""
    policy = preload_policy(firmware_id, reference)
    entry, document, inverted = image.load_facts(firmware_id)
    stock = registry.source_path(entry).read_bytes()
    validate_container(stock, stock)
    mapping = document['facts']['load_map']['value']
    bias, alignment = mapping['flash_dat_bias'], policy['alignment']
    # Preload storage is the erased run that ends the main extent, before its 32-byte trailer.
    end = start = (word(stock, 0x240) - 32) // alignment * alignment
    while start and inverted[bias + start - alignment:bias + start] == b'\xff' * alignment:
        start -= alignment
    if start == end:
        raise ValueError('No erased flash ends the main update extent')
    preloaded = sum((unit['source']['decoded_size'] + alignment - 1) // alignment * alignment
                    for unit in mapping['units'] if unit['id'] in policy['preload_units'])
    if end - start < preloaded:
        raise ValueError(f'Erased flash after the main extent holds {end - start:#x} bytes; '
                         f'the preloaded units need {preloaded:#x}')
    return dict(format=policy['format'], alignment=alignment, preload_flash_offset=start,
                preload_flash_capacity=end - start, preload_units=policy['preload_units'],
                preload=policy['preload'])


def build(firmware_id, directory):
    if registry.load(firmware_id)['source'].get('outer_type') == 6:
        from tools import firmware_update_xp4
        return firmware_update_xp4.build(firmware_id, directory)
    entry, document, inverted = image.load_facts(firmware_id)
    target = json.loads((ROOT / 'decomp/mods/targets' / (firmware_id + '.json')).read_text())
    policy = target.get('flash_update')
    if target['firmware'] != firmware_id or target['firmware_sha256'] != entry['source']['sha256']:
        raise ValueError('Flash-update target differs from the supplied firmware')
    if not policy or policy['format'] != 'exr2-type4':
        raise ValueError(f'{firmware_id}: no checked flash-update packaging policy: '
                         + target.get('flash_update_refusal', 'none located'))
    from tools import sd_boot_v2_stage1_internal_flash
    _, nand_document, _ = sd_boot_v2_stage1_internal_flash.load_facts(firmware_id)
    code_space = nand_document['code_space']
    policy['loader'] = dict(address=code_space['address'], capacity=code_space['capacity'],
                            **policy.pop('preload'))
    stock = registry.source_path(entry).read_bytes()
    validate_container(stock, stock)
    mapping = document['facts']['load_map']['value']
    bias = mapping['flash_dat_bias']
    if bias != 0x25c:
        raise ValueError('Flash-update policy requires a type-4 payload')
    # Assemble actual stock bytes without the SD loader's preloaded-RAM edits.
    plan = dict(document['facts']['ram_plans']['value']['full'], edits=[])
    base = recovery.transform(inverted, plan)
    composed = mods.compose(base, Path(directory), firmware_id, entry['source']['sha256'])
    manifest_bytes = (Path(directory) / 'manifest.json').read_bytes()
    manifest = json.loads(manifest_bytes)
    units = mapping['units']
    regions = []
    for region in manifest['regions']:
        address, size = mods.number(region['address']), mods.number(region['size'])
        if region.get('initialization') == 'runtime-zero':
            continue
        if (not any(mods.number(r['address']) <= address
                           and address + size <= mods.number(r['address']) + mods.number(r['size'])
                           for r in target['regions'])):
            raise ValueError(f'No early preload policy contains mod at {address:#x}')
        regions.append((address, size))
    result = bytearray(inverted)
    changes = []
    alignment = policy['alignment']
    for unit in units:
        source = unit['source']
        if not source['size'] or not unit['address']:
            continue
        original = image.source_bytes(inverted, source)
        address, offset = unit['address'], source['dat_offset']
        desired = composed.data[address:address + len(original)]
        capacity = unit['flash_size']
        if desired == original:
            continue
        payload = (firmware.recompress(inverted[offset:offset + capacity], desired)
                   if source['compression'] == 'method4' else desired)
        if len(payload) > capacity:
            raise ValueError(f'Updated stream {unit["id"]} exceeds its flash allocation')
        result[offset:offset + len(payload)] = payload
        actual = (firmware.decompress(bytes(result[offset:offset + capacity]))[0]
                  if source['compression'] == 'method4' else bytes(result[offset:offset + len(payload)]))
        if actual != desired:
            raise ValueError('Updated unit does not decode to the compiled bytes')
        changes.append(dict(id=unit['id'], address=address, dat_offset=offset,
                            bytes=len(payload), sha256=image.sha(desired)))
    loader_receipt = None
    if regions:
        # Image mods initialize UI services before the stock NAND task loads
        # section 5. SD boot already preloads this unit; preserve that ordering
        # without changing the stock section descriptors or BSS clears.
        for unit_id in policy['preload_units']:
            unit = next(row for row in units if row['id'] == unit_id)
            regions.append((unit['address'], unit['source']['decoded_size']))
        from tools.flash_preload import compile_loader
        storage = policy['preload_flash_offset']
        allocation_end = storage + policy['preload_flash_capacity']
        if storage % alignment or allocation_end > word(stock, 0x240) - 32:
            raise ValueError('Invalid mod storage allocation')
        placements = []
        for address, size in regions:
            allocated = (size + alignment - 1) // alignment * alignment
            if (storage + allocated > allocation_end
                    or any(other['flash_size'] and storage < other['flash_offset'] + other['flash_size']
                           and other['flash_offset'] < storage + allocated for other in units)
                    or inverted[bias + storage:bias + storage + allocated] != b'\xff' * allocated):
                raise ValueError('Mod storage allocation is occupied or too small')
            result[bias + storage:bias + storage + size] = composed.data[address:address + size]
            placements.append((storage, address, size))
            storage += allocated
        if len(placements) > 3:
            raise ValueError('Loader preload supports at most three initialized regions')
        output = ROOT / '.tools/flash-preload' / image.sha(manifest_bytes)[:20]
        payload, patches, source_hash = compile_loader(policy, placements, inverted, mapping, output)
        loader = policy['loader']
        offset = mapping['loader_dat'] + loader['address']
        if (loader['address'] + loader['capacity'] > mapping['loader_size']
                or inverted[offset:offset + len(payload)] != b'\xff' * len(payload)):
            raise ValueError('Loader code allocation is occupied')
        result[offset:offset + len(payload)] = payload
        for patch in patches:
            struct.pack_into('<I', result, mapping['loader_dat'] + patch['address'], patch['new'])
        loader_receipt = dict(address=loader['address'], bytes=len(payload), sha256=image.sha(payload),
                              source_sha256=source_hash, patches=patches, regions=placements)
    encoded = bytearray(registry.invert(bytes(result)))
    main_size = word(stock, 0x240)
    struct.pack_into('<I', encoded, 0x20c, ~sum(result[bias:bias + main_size]) & 0xffffffff)
    encoded = bytes(encoded)
    validate_container(encoded, stock)
    return encoded, dict(schema=1, firmware=firmware_id, source_sha256=entry['source']['sha256'],
        mods_manifest_sha256=image.sha(manifest_bytes), bytes=len(encoded), sha256=image.sha(encoded),
        units=changes, loader=loader_receipt,
        qualification='constructed; update and cold boot require emulator qualification')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--firmware', required=True)
    parser.add_argument('--mods', required=True, type=Path)
    parser.add_argument('--output', required=True, type=Path)
    args = parser.parse_args()
    data, receipt = build(args.firmware, args.mods)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes(data)
    args.output.with_suffix('.json').write_text(json.dumps(receipt, indent=2) + '\n')
    print(json.dumps(receipt, indent=2))


if __name__ == '__main__':
    main()
