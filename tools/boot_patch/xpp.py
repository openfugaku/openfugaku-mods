"""XPP image-mode boot patches with fixed-loader trigger ownership."""
import json
from pathlib import Path
import re
import struct

from tools import firmware_registry as registry, stock_facts
from tools.boot_patch import format as fmt
from tools.boot_patch.build import BuildError, link_resident, split_range_run
from tools.sd_boot import image, mods, xpp_segment_loader as segments


def _immediate_runs(address, data):
    """Encode word-aligned zero spans of at least one sector as RAM fills."""
    # Leave short spans and unaligned edges in the surrounding literals to
    # limit record overhead and keep the literal sources word-aligned.
    sector = 512
    cursor = 0
    for match in re.finditer(rb'\x00{512,}', data):
        if match.span() == (0, len(data)):
            break  # The encoder already handles an entirely zero region.
        start = (match.start() + 3) & ~3
        end = match.end() & ~3
        if end - start < sector:
            continue
        if cursor < start:
            yield fmt.Run(address + cursor, bytes(start - cursor), data[cursor:start],
                          executable=True, unchecked=True)
        yield fmt.Run(address + start, bytes(end - start), data[start:end],
                      executable=True, unchecked=True)
        cursor = end
    if cursor < len(data):
        yield fmt.Run(address + cursor, bytes(len(data) - cursor), data[cursor:],
                      executable=True, unchecked=True)


def load_facts(firmware_id):
    """Read the fixed loader's checked contract from the firmware registry."""
    entry = registry.load(firmware_id)
    return json.loads(stock_facts.firmware_file(entry, 'sd-boot-v2.json').read_text())


def stock_units(facts, official_dat, *, segment_facts=None):
    """Decode initialized units from the exact official DAT, using the checked load map."""
    firmware_id = facts['firmware_id']
    entry, document, _ = image.load_facts(firmware_id)
    source = (bytes(official_dat) if isinstance(official_dat, (bytes, bytearray, memoryview))
              else Path(official_dat).read_bytes())
    if (facts.get('format_version') != 1 or facts.get('source_sha256') != entry['source']['sha256']
            or image.sha(source) != entry['source']['sha256']):
        raise BuildError('XPP facts or official DAT identify a different firmware')
    inverted = registry.invert(source)
    if segment_facts is None:
        segment_facts = json.loads(stock_facts.firmware_file(entry, 'segment-loader.json').read_text())
    mapping = segments.segment_map(document, segment_facts)
    if (segment_facts['firmware_id'] != firmware_id
            or segment_facts['source_sha256'] != facts['source_sha256']
            or segment_facts['early_units'] != [0, 3, 4, 5]):
        raise BuildError('unsupported XPP segment-loader contract')
    units = []
    for row in mapping['units']:
        if row['id'] not in (0, 3, 4, 5, 6, 7):
            continue
        units.append((row['address'], image.source_bytes(inverted, row['source']), row['id']))
    return units, mapping, segment_facts


def _space(row):
    address, size = row['address'], row['size']
    if (type(address) is not int or type(size) is not int or address & 3
            or size <= 0 or address < 0 or address + size > 0x40000000):
        raise BuildError('invalid XPP reserved range')
    return address, address + size


def build(facts, official_dat, mod_image, *, stock_card=None, shared_selector=None):
    directory = Path(mod_image)
    if shared_selector is None:
        units, mapping, segment_facts = stock_units(facts, official_dat)
    else:
        from tools.sd_boot import xpp_sd_boot_v2_loader as loader

        firmware = facts['firmware_id']
        checked, sf, _, mapping, _, _ = loader.load(firmware)
        if type(shared_selector) is not int or shared_selector not in (1, 2) or checked != facts:
            raise BuildError('Expected registered shared loader facts and a valid device selector')
        variants = loader.shared_variants(firmware, checked, sf, mapping)
        matches = [(config, row) for selector, config, row, _ in variants if selector == shared_selector]
        if len(matches) != 1:
            raise BuildError('Missing or duplicate shared loader selector')
        facts, segment = matches[0]
        units, mapping, segment_facts = stock_units(facts, official_dat, segment_facts=segment)
    manifest = json.loads((directory / 'manifest.json').read_text())
    firmware_id = facts['firmware_id']
    if (manifest.get('target') != firmware_id or manifest.get('mode') != 'image'
            or manifest.get('firmware_sha256') != facts['source_sha256']):
        raise BuildError('mod image identifies a different firmware or mode')
    if manifest.get('device_selector') != segment_facts.get('device_selector'):
        raise BuildError('mod image and loader target different device selectors')
    if manifest.get('overrides') or any(row.get('changed') for row in manifest.get('sections', {}).values()):
        raise BuildError('XPP boot patches require region-and-word image builds')
    if any(lib.get('boot_files') for lib in manifest.get('libs', [])):
        raise BuildError('XPP fixed loader does not supply boot files')
    triggers = facts['triggers']
    if ([row['name'] for row in triggers] != ['kernel-handoff', 'unit6-complete', 'unit7-map']
            or [row['kind'] for row in triggers] != ['once', 'once', 'range']):
        raise BuildError('unsupported XPP trigger order')
    resident_low, resident_high = _space(facts['resident_space'])
    allowed = [_space(row) for row in facts['immediate_ranges']]
    spans = segments.ranges(mapping, segment_facts['early_units'])
    if any(resident_low < high and low < resident_high for low, high, _ in spans):
        raise BuildError('resident overlaps initialized firmware')
    if any(resident_low < high and low < resident_high for low, high in allowed):
        raise BuildError('resident overlaps immediate ranges')
    for row in mapping['units']:
        if resident_low < row['bss'] + row['bss_size'] and row['bss'] < resident_high:
            raise BuildError('resident overlaps firmware BSS')
    immediate, groups, occupied = [], [[], [], []], []

    def claim(address, size):
        if size <= 0 or any(address < high and low < address + size for low, high in occupied):
            raise BuildError('empty or overlapping XPP mod runs')
        if address < resident_high and resident_low < address + size:
            raise BuildError('mod run overlaps resident')
        occupied.append((address, address + size))

    for row in manifest.get('regions', []):
        address, size = (mods.number(row[key]) for key in ('address', 'size'))
        if row.get('initialization') == 'uninitialized':
            # Bulk-zero storage (lib/bulk-zero): not on the card and no loader run;
            # claim the extent so no run or word may overlap it.
            if address & 3:
                raise BuildError('unaligned bulk region')
            claim(address, size)
            continue
        if size == 0 and not mods.read_file(directory, row):
            continue  # a word-only mod links an empty region; it places nothing
        if address & 3 or not any(low <= address and address + size <= high for low, high in allowed):
            raise BuildError('mod region is outside immediate_ranges')
        if row.get('initialization') not in (None, 'runtime-zero'):
            raise BuildError('unsupported XPP region initialization')
        data = mods.read_file(directory, row)
        if len(data) != size or (row.get('initialization') == 'runtime-zero' and any(data)):
            raise BuildError('mod region size or zero initialization differs')
        if any(address < high and low < address + size for low, high, _ in spans):
            raise BuildError('mod region overlaps initialized firmware')
        claim(address, size)
        # These facts reserve free mod RAM; no power-on zero preimage is assumed.
        immediate.extend(_immediate_runs(address, data))
    hook_sites = [segment_facts['hooks'][name]['address'] for name in ('unit6_loaded', 'unit7_map')]
    for row in manifest.get('words', []):
        address, old, new = (mods.number(row[key]) for key in ('address', 'old', 'new'))
        fits = [(low, high, unit) for low, high, unit in spans if low <= address and address + 4 <= high]
        if (address & 3 or len(fits) != 1 or address < segment_facts['payload']['end']
                or address // segments.PAGE != (address + 3) // segments.PAGE):
            raise BuildError(f'word outside a unique initialized XPP extent: {address:#x}')
        if any(address < site + 4 and site < address + 4 for site in hook_sites):
            raise BuildError('mod word conflicts with fixed loader hook')
        sources = [(base, data) for base, data, _ in units if base <= address and address + 4 <= base + len(data)]
        if len(sources) != 1:
            raise BuildError('word has no unique decoded stock source')
        base, data = sources[0]
        original = data[address - base:address - base + 4]
        if original != struct.pack('<I', old):
            raise BuildError(f'stock word differs at {address:#x}')
        claim(address, 4)
        group = {0: 0, 3: 0, 4: 0, 5: 0, 6: 1, 7: 2}[fits[0][2]]
        groups[group].append(fmt.Run(address, original, struct.pack('<I', new), True))
    # Page boundaries are also safe unit-7 mapper chunk boundaries.
    groups = [tuple(part for run in sorted(group, key=lambda r: r.address)
                    for part in split_range_run(run, segments.PAGE)) for group in groups]
    code, entry, _ = link_resident(resident_low, firmware_id)
    # Fixed loader owns all hook sites: this file contains no trampoline runs/checks.
    patch = fmt.Patch(registry.release_identity(firmware_id), (), tuple(immediate),
                      tuple(fmt.Group(group, trigger['address'])
                            for group, trigger in zip(groups, triggers)), resident_low, code, entry)
    encoded = fmt.encode(patch)
    resident_size = struct.unpack_from('<I', encoded, fmt.HEADER_FIELDS['resident_size'])[0]
    if resident_size > resident_high - resident_low:
        raise BuildError('resident part exceeds reserved space')
    if facts['patch_file']['name'] != 'FMPATCH.BIN' or len(encoded) > facts['patch_file']['capacity']:
        raise BuildError('patch file exceeds capacity or has unsupported filename')
    cross_check(encoded, facts, units, directory, stock_card=stock_card)
    return encoded


def cross_check(encoded, facts, units, directory, *, stock_card=None):
    """Apply decoded file runs to stock RAM, then compare all mod regions and words.

    This host model establishes file/image equivalence, not boot or camera behavior.
    The full-image builder owns its separate preload/boot helper bytes.
    """
    from tools.sd_boot import xpp_mods
    decoded = fmt.decode(encoded)
    manifest = json.loads((Path(directory) / 'manifest.json').read_text())
    full = xpp_mods.ffboot_image(facts['firmware_id'], directory, device_selector=manifest.get('device_selector'), stock_card=stock_card)
    end = max(len(full), *(base + len(data) for base, data, _ in units),
              *(mods.number(row['address']) + mods.number(row['size'])
                for row in manifest.get('regions', [])))
    # Full-image runtime-zero/BSS regions can extend beyond its stored bytes.
    full = full.ljust(end, b'\0')
    ram = bytearray(end)
    for base, data, _ in units:
        ram[base:base + len(data)] = data
    # Uninitialized (bulk) regions are never loaded: exclude them from the
    # sentinel fill and the full-image comparison.
    regions = [(mods.number(row['address']), mods.number(row['size']))
               for row in manifest.get('regions', [])
               if row.get('initialization') != 'uninitialized']
    for address, size in regions:
        # A missing zero run must fail just like a missing literal run.
        ram[address:address + size] = b'\xa5' * size

    def apply(runs):
        # Match the resident's compare-all-before-write behavior at each trigger.
        for run in runs:
            original = bytes(ram[run.address:run.address + len(run.new)])
            if not run.matches_old(original):
                raise BuildError(f'host preimage mismatch at {run.address:#x}')
        for run in runs:
            ram[run.address:run.address + len(run.new)] = run.new

    apply(decoded.immediate)
    for index, group in enumerate(decoded.groups):
        if index < 2:
            apply(group.runs)
        else:
            # Replaying smaller page reports also proves every unit-7 run
            # fits a complete mapper range, including an end-of-bank page.
            pages = sorted({run.address // segments.PAGE for run in group.runs})
            for page in pages:
                runs = [run for run in group.runs if run.address // segments.PAGE == page]
                if any(run.address + len(run.new) > (page + 1) * segments.PAGE for run in runs):
                    raise BuildError('unit-7 run crosses a mapper page')
                apply(runs)
    compared = regions + [(mods.number(row['address']), 4) for row in manifest.get('words', [])]
    for address, size in compared:
        if ram[address:address + size] != full[address:address + size]:
            raise BuildError(f'full image differs at {address:#x}+{size:#x}')
    return dict(regions=len(manifest.get('regions', [])), words=len(manifest.get('words', [])))
