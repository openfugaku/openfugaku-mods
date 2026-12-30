"""Project reviewed XP5 late-load observations into the legacy mod-memory fact."""
from datetime import date
import json

from tools import stock_facts
from .facts import fact
from .mod_placement64 import interval

DOCUMENT = 'mod-memory-facts.json'
LOCATOR = 'camera.loader_bss_headroom'


def locate(entry):
    """Check one Movie standby observation against the registered SD load map."""
    if (entry['generation']['processor'] != 'X-Processor 5'
            or entry['cpu']['arch'] != 'aarch64'):
        raise ValueError('Loader BSS headroom requires X-Processor 5 AArch64')
    declared = json.loads(stock_facts.firmware_file(entry, DOCUMENT).read_text())
    loading = json.loads(stock_facts.firmware_file(entry, 'update-load-map.json').read_text())
    for document in (declared, loading):
        if (document.get('firmware_id') != entry['id']
                or document.get('firmware_sha256') != entry['source']['sha256']):
            raise ValueError('Loader BSS memory input firmware identity mismatch')
    if declared['schema'] != 1 or loading['format_version'] != 2:
        raise ValueError('Unsupported loader BSS memory input format')

    plan = loading['facts']['ram_plans']['value']['full']
    bss = [row for row in plan['bss'] if row['name'] == 'section0']
    if len(bss) != 1:
        raise ValueError('Expected one section0 loader BSS range')
    bss_start, bss_end = interval(bss[0])
    region = declared['region']
    start, end = interval(region)
    allocator = declared['allocator']
    observation = declared['observation']
    date.fromisoformat(observation['date'])
    if observation['mode'] != 'normal-movie-standby' or observation['nonzero_bytes'] != 0:
        raise ValueError('Expected a zero-filled observation in normal Movie standby')

    page_size = allocator['page_size']
    base = observation['base']
    count, cap = observation['count'], allocator['cap']
    threshold = allocator['region_threshold']
    if (any(type(value) is not int for value in (page_size, base, count, cap, threshold))
            or page_size != 0x1000 or any(value % page_size for value in (base, start, end))
            or not 0 <= count < threshold < cap
            or not bss_start <= base < start < end <= base + cap * page_size <= bss_end
            or base + threshold * page_size != start
            or observation['next_page'] != base + count * page_size
            or observation['free_list_head'] != 0):
        raise ValueError('Loader allocator observation does not establish headroom')

    cells = [allocator[name] for name in ('base_address', 'count_address', 'free_list_address')]
    if len(set(cells)) != len(cells) or any(type(cell) is not int or cell % 8
            or not bss_start <= cell <= base - 8 for cell in cells):
        raise ValueError('Loader allocator cells are outside the pre-pool BSS')
    mapping = observation['mapping']
    mapped_start, mapped_end = interval(mapping)
    if (not mapped_start <= start < end <= mapped_end
            or mapping['memory_type'] != 'normal-write-back'
            or mapping['el1_writable'] is not True or mapping['el1_executable'] is not True):
        raise ValueError('Expected a normal write-back, writable, executable mapping for the region')

    for loaded in plan['regions']:
        source = loaded['source']
        initialized = source.get('initialized_prefix', {}).get('size', source['decoded_size'])
        if start < loaded['address'] + initialized and loaded['address'] < end:
            raise ValueError('Late-load region overlaps initialized firmware')
    return fact(dict(regions=[dict(address=start, size=end-start)],
                     bss_clears=[dict(start=lo, end=hi) for lo, hi in map(interval, plan['bss'])]),
                LOCATOR)
