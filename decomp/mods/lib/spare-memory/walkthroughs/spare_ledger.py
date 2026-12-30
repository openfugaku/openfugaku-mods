"""lib/memory's EXR II spare-memory ledger, as a build's mods.elf names it, and the free bytes and largest free
block FM_Memory_providerAvailable would report from it (lib/memory/exr2/provider.c `gaps`).

The provider publishes both tables by global name: `fm_memory_spare_ranges` (the body's fixed ranges, start/end
pairs) and `fm_memory_spare_leases` (16 start/end pairs, end 0 for a free slot). The linked image's own spans
(`__x70mod_region_*` and every window of the link's `__x70mod_spill_ranges_*` table) are taken too, and so is every planned buffer while it is held: the
build gives each one a `struct fm_memory_place` (start, end, held) between `__x70mod_memory_places_start` and
`__x70mod_memory_places_end`. Free bytes are the bytes no one holds. Anything the reader does not recognize raises
LedgerError, so a renamed table or a changed entry layout fails the soak instead of being skipped."""

PAIR_BYTES = 8
PLACE_BYTES = 12                   # struct fm_memory_place (lib/memory/include/fm_memory_plan.h)
LEASES = 'fm_memory_spare_leases'
RANGES = 'fm_memory_spare_ranges'
REGION = ('__x70mod_region_start', '__x70mod_region_end')
SPILLS = ('__x70mod_spill_ranges_start', '__x70mod_spill_ranges_end')   # a table of start/end pairs
PLACES = ('__x70mod_memory_places_start', '__x70mod_memory_places_end')
FAULTS = 'fm_memory_plan_faults'     # count, first fault, place, holder
NAMES = {LEASES, RANGES, FAULTS, *PLACES, *REGION, *SPILLS}
UNCACHED_ALIAS = 0x40000000        # MEMORY_EXR2_UNCACHED_ALIAS: the provider's physical() clears it


class LedgerError(AssertionError):
    pass


def elf_symbols(path):
    """{name: (value, size)} for the ledger's global symbols in the mods.elf at `path`."""
    from elftools.elf.elffile import ELFFile
    found = {}
    with open(path, 'rb') as stream:
        table = ELFFile(stream).get_section_by_name('.symtab')
        if table is None:
            raise LedgerError(f'{path}: no symbol table')
        for symbol in table.iter_symbols():
            if symbol.name in NAMES and symbol['st_info']['bind'] == 'STB_GLOBAL':
                if symbol.name in found:
                    raise LedgerError(f'{path}: {symbol.name} is defined twice')
                found[symbol.name] = (symbol['st_value'], symbol['st_size'])
    return found


def layout(symbols):
    """The table addresses and slot counts, checked: every symbol present and each table a whole number of pairs."""
    missing = sorted(NAMES - set(symbols))
    if missing:
        raise LedgerError(f'spare-memory ledger symbols missing from mods.elf: {", ".join(missing)}')
    tables = {}
    for name in (LEASES, RANGES):
        address, size = symbols[name]
        if not size or size % PAIR_BYTES:
            raise LedgerError(f'{name}: {size} bytes is not a table of start/end pairs')
        tables[name] = (address, size // PAIR_BYTES)
    places, end = (symbols[name][0] for name in PLACES)
    places_bytes = end - places
    if places_bytes < 0 or places_bytes % PLACE_BYTES:
        raise LedgerError(f'{PLACES[0]}: {places_bytes} bytes is not a table of planned places')
    spills, end = (symbols[name][0] for name in SPILLS)
    if end < spills or (end - spills) % PAIR_BYTES:
        raise LedgerError(f'{SPILLS[0]}: {end - spills} bytes is not a table of start/end pairs')
    return dict(leases=tables[LEASES], ranges=tables[RANGES], region=tuple(symbols[name][0] for name in REGION),
                spills=(spills, (end - spills) // PAIR_BYTES),
                places=(places, places_bytes // PLACE_BYTES))


def pairs(read_word, address, count):
    words = [read_word(address + 4 * i) for i in range(2 * count)]
    return [(words[2 * i], words[2 * i + 1]) for i in range(count)]


def linked_spans(read_word, region, spills):
    """The image's own spans, physical: its region and every spill window, in whatever order the link placed them."""
    return [(start & ~UNCACHED_ALIAS, end & ~UNCACHED_ALIAS) for start, end in [region, *pairs(read_word, *spills)]
            if end & ~UNCACHED_ALIAS > start & ~UNCACHED_ALIAS]


def held_places(read_word, address, count):
    """The (start, end) of every planned buffer held now; a place the build put nowhere has start 0."""
    words = [read_word(address + 4 * i) for i in range(3 * count)]
    return [(words[i], words[i + 1]) for i in range(0, len(words), 3) if words[i] and words[i + 2]]


def plan_faults(read_word, symbols):
    """FM_MemoryPlanFaults' four words when a planned borrow was refused, else None."""
    address = symbols[FAULTS][0]
    return [read_word(address + 4 * i) for i in range(4)] if read_word(address) else None


def availability(ranges, spans, leases):
    """(free bytes, largest free block, held leases) for these tables, as provider.c `gaps` and `count` compute
    them. A held lease must lie inside one range and above its start; anything else means the tables were read
    with the wrong layout."""
    ranges = [(start, end) for start, end in ranges if end > start]
    held = [(start, end) for start, end in leases if end]
    for start, end in held:
        if not (start < end and any(low <= start and end <= high for low, high in ranges)):
            raise LedgerError(f'lease {start:#x}..{end:#x} lies outside the spare ranges {ranges}: '
                              'the ledger layout is not the one this reader knows')
    taken = list(spans) + held
    free = largest = 0
    for low, high in ranges:
        cursor = low
        while True:
            covering = [end for start, end in taken if start <= cursor < end]
            if covering:
                cursor = covering[0]
                continue
            if cursor >= high:
                break
            following = min([start for start, _ in taken if cursor < start < high], default=high)
            free += following - cursor
            largest = max(largest, following - cursor)
            if following == high:
                break
            cursor = following
    return free, largest, sorted(held)


def read(read_word, symbols):
    """The ledger row a soak checkpoint prints: free bytes, largest free block and what is held, leased or planned."""
    found = layout(symbols)
    ranges = pairs(read_word, *found['ranges'])
    leases = pairs(read_word, *found['leases']) + held_places(read_word, *found['places'])
    spans = linked_spans(read_word, found['region'], found['spills'])
    free, largest, held = availability(ranges, spans, leases)
    return dict(free=free, largest=largest, leases=[dict(start=hex(start), bytes=end - start) for start, end in held])
