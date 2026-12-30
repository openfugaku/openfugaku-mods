"""The RAM an X-Processor 5 body's mods link into, checked against its loader, kernel page pool and catalog."""
import json

from tools import firmware_registry as registry
from tools import stock_facts
from tools.bringup.catalog_files import catalog_directory
from tools.bringup.locators import loader_bss_memory
from tools.bringup.locators.facts import fact
from tools.bringup.locators.mod_placement64 import interval
from tools.runtime_install import xp5_page_pool


def catalog(entry):
    """The same fixed exclusions used by the stock memory map."""
    directory = catalog_directory(entry)
    if directory is None:
        raise ValueError(f"{entry['id']} has no published firmware record")
    return directory / 'firmware.json', directory / 'memory-reservations.generated.json'


def checked_arena(target):
    """The executable arena of a firmware's runtime-install facts as a region row, the runtime
    region of a target that declares none. None without those facts, or while they name no core
    for it (an unqualified arena, such as the X-T5 one inside an active REC log bank)."""
    if not target.get('firmware'):
        return None
    entry = registry.load(target['firmware'])
    runtime = stock_facts.firmware_file(entry, 'runtime-install.json')
    if not runtime.is_file():
        return None
    facts = json.loads(runtime.read_text())
    if facts.get('core') is None:
        return None
    return json.loads(stock_facts.firmware_file(entry, facts['callback_profile']).read_text())['arena']


def inputs(entry):
    """Files consumed by the late-placement step, including the camera evidence when published."""
    paths = [*catalog(entry), stock_facts.firmware_file(entry, 'facts.json')]
    evidence = stock_facts.firmware_file(entry, loader_bss_memory.DOCUMENT)
    if evidence.exists():
        paths.append(evidence)
    runtime = stock_facts.firmware_file(entry, 'runtime-install.json')
    if runtime.is_file():
        paths += [runtime, stock_facts.firmware_file(entry, json.loads(runtime.read_text())['callback_profile'])]
    return paths


def windows(target, mode, explicit=None):
    """Ordered, same-base link budgets. Only ready-time loads may grow.

    The USB region remains the first runtime choice. A larger offline link
    never enlarges the normal camera callback's reservation. Keep the SD
    card donor, preloaded image and payload on their own placement paths.
    """
    if mode not in ('emulator', 'runtime'):
        return []
    ready = target.get('load_ready')
    rows = []
    arena = None
    if mode == 'runtime':
        usb = target.get('runtime_region')
        if not usb:
            usb = arena = checked_arena(target)
        if usb:
            rows.append(usb)
    if mode == 'emulator' or ready:
        rows.extend(target.get('regions') or ([target['region']] if target.get('region') else []))
    if ready and 'mod_load_window_first' in target:
        first = registry.number(target['mod_load_window_first'])
        rows.append(dict(address=first, size=registry.number(target['mod_load_window_end']) - first))
    if arena is not None:
        # A load window elsewhere cannot grow the arena; an explicit
        # region then sizes the arena itself, outside any window.
        base = registry.number(arena['address'])
        rows = [row for row in rows if registry.number(row['address']) == base]
        if explicit is not None and len(rows) == 1:
            return []
    regions = []
    for row in rows:
        address, size = (registry.number(row[key]) for key in ('address', 'size'))
        if regions and address != regions[0]['address']:
            first = regions[0]['address']
            if address + size <= first or address >= first + regions[-1]['size']:
                continue  # a placement elsewhere cannot grow this window
        if size <= 0 or address % 0x4000 or size % 0x4000:
            raise ValueError('XP5 load windows require whole 16 KiB blocks')
        if regions and address != regions[0]['address']:
            raise ValueError('XP5 nested load windows must share their link base')
        if not regions or size > regions[-1]['size']:
            regions.append(dict(address=address, size=size))
    if explicit is not None:
        # SD card builds first size the whole window, then relink at its
        # upper end. Both requests must use the same checked map. Leave
        # unrelated explicit probes on the stock replacement path.
        if mode != 'runtime' or not regions:
            return []
        address, size = explicit
        start = regions[-1]['address']
        end = start + regions[-1]['size']
        if address >= end or address + size <= start:
            return []
        if not start <= address < address + size <= end:
            raise ValueError('Explicit runtime region crosses the XP5 load window')
        return [dict(address=address, size=size)]
    return regions


def link_memory(entry, target, mode, stock_bytes, explicit=None):
    """Bound late links by the loader, kernel allocator and catalog.

    The result describes link capacity only. It cannot authorize a camera
    install, make a pool available to scratch users, or qualify free RAM.
    """
    regions = windows(target, mode, explicit)
    if not regions:
        raise ValueError('No XP5 link region for this mode')
    firmware_path, reservations_path = catalog(entry)
    firmware = json.loads(firmware_path.read_text())
    reservations = json.loads(reservations_path.read_text())
    loading = json.loads(stock_facts.firmware_file(entry, 'update-load-map.json').read_text())
    if (entry['generation']['processor'] != 'X-Processor 5'
            or firmware['id'] != entry['id'] or firmware['update']['sha256'] != entry['source']['sha256']
            or target['firmware'] != entry['id'] or target['firmware_sha256'] != entry['source']['sha256']
            or loading['format_version'] != 2 or loading['firmware_id'] != entry['id']
            or loading['firmware_sha256'] != entry['source']['sha256']
            or reservations['schema'] != 1 or reservations['firmware_id'] != entry['id']):
        raise ValueError('XP5 memory inputs disagree on firmware identity or schema')
    if reservations['locator_failures'] or not reservations['reservations']:
        raise ValueError('Incomplete XP5 memory reservations')

    plan = loading['facts']['ram_plans']['value']['full']
    loader, = (row for row in plan['regions'] if row['name'] == 'section0')
    bss, = (interval(row) for row in plan['bss'] if row['name'] == 'section0')
    start = loader['address']
    if not 0 < bss[0] - start <= loader['source']['decoded_size']:
        raise ValueError('Invalid XP5 loader extent')
    data = stock_bytes(start, bss[0] - start)
    pool = xp5_page_pool.locate(xp5_page_pool.LoaderImage(start, data))
    xp5_page_pool.check_target(pool, target)
    if not bss[0] <= pool.counter < pool.base < pool.end <= bss[1]:
        raise ValueError('XP5 kernel pool is outside loader BSS')

    address, end = interval(regions[-1])
    # Some emulator-only probes live outside the loader. They cannot
    # inherit its headroom or grow beyond their declared region.
    first_page = None
    # A ready-time load grows into the declared load window inside the pool. A
    # target can know its ready state (load_ready) without declaring one: its
    # emulator window is then its own region, checked like any other probe.
    grows = bool(target.get('load_ready')) and 'mod_load_window_first' in target
    if mode == 'runtime' or grows or (address < pool.end and pool.base < end):
        first_page = pool.first_page(address, end - address)
        if first_page <= target.get('mod_load_margin_pages', 0):
            raise ValueError('XP5 load window leaves no kernel headroom')
    elif len(regions) != 1 or (address < bss[1] and bss[0] < end):
        raise ValueError('Unqualified XP5 loader BSS window')

    # Standby observations narrow the admitted probe. They do not make
    # the remainder of a translation-table pool available for placement.
    evidence = stock_facts.firmware_file(entry, loader_bss_memory.DOCUMENT)
    published = json.loads(stock_facts.firmware_file(entry, 'facts.json').read_text())['facts'].get('mod_memory', {})
    if evidence.exists() or published.get('locator') == loader_bss_memory.LOCATOR:
        observed = loader_bss_memory.locate(entry)
        declared = json.loads(evidence.read_text())
        alloc = declared['allocator']
        if (observed != published or declared['observation']['base'] != pool.base
                or alloc['count_address'] != pool.counter or alloc['cap'] != pool.pages
                or alloc['page_size'] != pool.page_size
                or not any(lo <= address < end <= hi for lo, hi in map(interval, observed['value']['regions']))):
            raise ValueError('XP5 camera observation disagrees with the load window or allocator')
    exclusions = list(reservations['reservations'])
    for row in plan['regions']:
        source = row['source']
        size = source.get('initialized_prefix', {}).get('size', source['decoded_size'])
        exclusions.append(dict(address=row['address'], size=size, name=row['name']))
    exclusions.extend(row for row in plan['bss'] if row['name'] != 'section0')
    if target.get('island') and registry.number(target['island']['size']):
        exclusions.append(dict(name='veneer island', address=registry.number(target['island']['address']),
                               size=registry.number(target['island']['size'])))
    for row in exclusions:
        lo, hi = interval(row)
        if address < hi and lo < end:
            raise ValueError(f"XP5 load window overlaps {row['name']}")
    return fact(dict(regions=regions, bss_clears=[dict(start=lo, end=hi)
                     for lo, hi in map(interval, plan['bss'])],
                     allocator=dict(address=pool.allocator, sha256=pool.digest, base=pool.base,
                                    count_address=pool.counter, page_size=pool.page_size,
                                    cap=pool.pages, region_threshold=first_page)),
                'mod_xp5_memory.link_memory')
