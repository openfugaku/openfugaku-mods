"""lib/memory/xp4: the one X-Processor 4 allocator and the ranges each body gives it.

Every body that selects memory/xp4 declares spare_memory_ranges: ordered
start/end pairs that miss every allocator reservation the catalog names for its
firmware and every card region the image does not link into. A range may hold
the image's own code region, text region or bulk region (the X-T3's do), because
the allocator skips the linked extent through the image's start and end symbols.
The X-Processor 4 card link script defines exactly those symbols and no spill range.
"""
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[6]
MODS = ROOT / 'decomp/mods'
LINKED_SYMBOLS = ('region', 'text_region', 'bulk_region')


def number(value):
    return int(value, 0) if isinstance(value, str) else value


def selecting_targets():
    selection = json.loads((MODS / 'lib/spare-memory/lib.json').read_text())
    sections = [selection['target_libs'], selection.get('xp4', {}).get('target_libs', {})]
    return sorted({target for libs in sections for target, names in libs.items() if 'memory/xp4' in names})


def spans(target):
    values = [number(value) for value in target['spare_memory_ranges']]
    assert values and len(values) % 2 == 0, values
    return list(zip(values[::2], values[1::2]))


def overlaps(a, b):
    return a[0] < b[1] and b[0] < a[1]


def extent(region):
    return number(region['address']), number(region['address']) + number(region['size'])


def linked_regions(target):
    """Names of the card regions an image build links into: the code regions and their text and bulk regions."""
    card = {region['name']: region for region in target.get('card_regions', ())}
    names = {region['name'] for region in target.get('regions', ())}
    for name in list(names):
        for key in ('text_region', 'bulk_region'):
            if card.get(name, {}).get(key):
                names.add(card[name][key])
    return names


def test_every_xp4_body_with_spare_memory_selects_the_one_allocator():
    assert selecting_targets() == ['xs10-311', 'xt3-511', 'xt30-201']
    assert not (MODS / 'lib/spare-memory/xt3-511').exists()
    assert not (MODS / 'lib/spare-memory/xt30-201').exists()


def test_no_body_that_selects_the_allocator_maps_an_uncached_alias():
    # The allocator refuses uncached storage (tests/spare_check.c runs it on the host and checks that, the
    # linked-image skip and the lease placement); it is right only while no X-Processor 4 body maps an alias.
    from tools import firmware_registry as registry
    for name in selecting_targets():
        assert registry.load(name)['cpu']['uncached_alias'] is None, name


def test_ranges_are_ordered_and_miss_unlinked_card_regions_and_reservations():
    for name in selecting_targets():
        target = json.loads((MODS / f'targets/{name}.json').read_text())
        ranges = spans(target)
        # Leases are aligned to 32 bytes inside a range, so a range needs only word alignment.
        assert all(start < end and start % 4 == 0 and end % 4 == 0 for start, end in ranges), (name, ranges)
        assert all(a[1] <= b[0] for a, b in zip(ranges, ranges[1:])), (name, ranges)
        linked = linked_regions(target)
        regions = [(region['name'], extent(region))
                   for region in target.get('card_regions', ()) + target.get('regions', ())
                   if region['name'] not in linked]
        assert regions, name
        for span in ranges:
            for region, bounds in regions:
                assert not overlaps(span, bounds), (name, region, hex(span[0]), hex(span[1]))
        body, version = name.split('-')[0], target['firmware'].split('-')[1]
        reservations = ROOT / f'fujimod/catalog/firmware/{body}/{version[0]}.{version[1:]}/memory-reservations.generated.json'
        assert reservations.is_file(), (name, reservations)
        for item in json.loads(reservations.read_text())['reservations']:
            stock = (item['address'], item['address'] + item['size'])
            for span in ranges:
                assert not overlaps(span, stock), (name, item['name'])


def test_the_x_t3_ranges_hold_its_linked_text_and_bulk_regions():
    """The X-T3 offers the card regions located-2 (text) and located-1 (bulk) because the allocator skips the linked part."""
    target = json.loads((MODS / 'targets/xt3-511.json').read_text())
    card = {region['name']: region for region in target['card_regions']}
    ranges = spans(target)
    for key in ('text_region', 'bulk_region'):
        start, end = extent(card[card['located-0'][key]])
        assert any(low <= start and end <= high for low, high in ranges), (key, hex(start), hex(end))


def test_the_card_link_script_defines_the_skipped_bounds_and_no_spill():
    """Every X-Processor 4 image links through the SD card link script. It defines the
    bounds the allocator skips, as an empty range when the image has no text or bulk
    region, and has no spill range; a spill there would need its own skip here."""
    import re
    from decomp.tools import mod_sd_card_a7
    expected = sorted(f'__x70mod_{symbol}_{edge}' for symbol in LINKED_SYMBOLS for edge in ('start', 'end'))
    for regions in ({}, dict(text_region=(0x00ca0000, 0x80000), bulk_region=(0x085be000, 0x200000))):
        script = mod_sd_card_a7.linker_script(0x00e88700, 0x98900, **regions)
        defined = sorted(set(re.findall(r'(__x70mod_(?:region|text_region|bulk_region)_(?:start|end))\s*=', script)))
        assert defined == expected, (regions, defined)
        assert '__x70mod_spill' not in script, regions
