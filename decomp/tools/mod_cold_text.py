"""Verify that late executable text has only explicit late entrances."""

from bisect import bisect_right
from collections import defaultdict
import struct

from elftools.elf.relocation import RelocationSection

from decomp.tools import mod_elf


SECTION = ".x70mod.cold_text"
# Ordinary text in an executable data region (`.x70mod.data_text`) is hot code, not cold
# text: no late-entrance rule applies to it, and this verifier only governs SECTION above.
# Calls from it into cold text are still checked like calls from .text.
ARM_ABS32 = 2


def verify(data, hooks, page_references, live_view_references=()):
    """Check all inbound linked relocations, including those from callback data.

    An inbound edge is required for every relocation-visible path from a hook,
    event, timer or boot function to cold text. Checking all inbound edges also
    catches pointers that boot code could load through computed table indices.
    The target may name exact Focal page pointers that are read on user entry.
    FULL live view can also enter cold code once its worker has started.
    In both cases the pointer must have exactly the declared reader. Direct
    branches and pointers in hook or event records remain prohibited.
    """
    elf = mod_elf.load_elf(data)
    cold = elf.get_section_by_name(SECTION)
    low, high = cold["sh_addr"], cold["sh_addr"] + cold["sh_size"]
    allowed = {}
    for references in (page_references, live_view_references):
        for row in references:
            if (not isinstance(row, list) or len(row) != 3
                    or not all(isinstance(name, str) and name for name in row)):
                raise ValueError("cold text references must name the pointer, destination and reader")
            pointer, destination, reader = row
            allowed[pointer, destination] = reader
    symbols = tuple(elf.iter_symbols())
    pointers = {sym["st_value"]: sym.name for sym in symbols
                if sym["st_info"]["type"] == "STT_FUNC" and low <= sym["st_value"] < high}
    # Constants private to a page can themselves contain callbacks. Track who
    # reads each immutable object, including tables reached through other tables.
    objects = sorted((sym["st_value"], sym["st_size"], sym.name) for sym in symbols
                     if sym["st_info"]["type"] == "STT_OBJECT" and sym["st_size"]
                     and isinstance(index := sym["st_shndx"], int)
                     and elf.get_section(index).name in (".rodata", ".x70mod.data_region")
                     and not sym.name.startswith(("fm_on_", "fm_work_", "xpp_late_start_")))
    starts = [address for address, _, _ in objects]
    functions = sorted((sym["st_value"] & ~1, sym.name) for sym in symbols
                       if sym["st_info"]["type"] == "STT_FUNC" and sym["st_size"]
                       and isinstance(sym["st_shndx"], int))
    function_starts = [address for address, _ in functions]

    def object_at(address):
        index = bisect_right(starts, address) - 1
        if index >= 0:
            item = objects[index]
            if address < item[0] + item[1]:
                return item
        return None

    users = defaultdict(set)
    inbound = []
    problems = [f"hook {record['name']} -> {record['value']:#x}"
                for record in hooks if low <= record["value"] < high]
    has_relocations = False
    for relocations in elf.iter_sections():
        if not isinstance(relocations, RelocationSection):
            continue
        source = elf.get_section(relocations["sh_info"])
        if not source["sh_flags"] & 2:
            continue
        has_relocations = True
        table = elf.get_section(relocations["sh_link"])
        loaded = source.data()
        for relocation in relocations.iter_relocations():
            site = relocation["r_offset"]
            symbol = (elf.get_symbol(relocation["r_info_sym"]) if table.name == ".symtab"
                      else table.get_symbol(relocation["r_info_sym"]))
            index = symbol["st_shndx"]
            target = elf.get_section(index) if isinstance(index, int) else None
            absolute = relocation["r_info_type"] == ARM_ABS32
            if absolute:
                word = struct.unpack_from("<I", loaded, site - source["sh_addr"])[0]
            elif relocation["r_info_type"] == 3:  # R_ARM_REL32
                word = (site + struct.unpack_from("<I", loaded, site - source["sh_addr"])[0]) & 0xffffffff
            else:
                word = symbol["st_value"]
            origin = object_at(site)
            if item := object_at(word):
                reader = None
                if source["sh_flags"] & 4:
                    function = bisect_right(function_starts, site) - 1
                    if function >= 0:
                        reader = functions[function][1]
                users[item].add((source.name, origin, reader))
            if source.name == SECTION:
                continue
            if symbol.name == "__x70mod_data_region_ro_end" and word == low:
                continue
            in_cold = low <= word < high
            if not in_cold and not (target is not None and target.name == SECTION):
                continue
            destination = pointers.get(word)
            reader = (allowed.get((origin[2], destination))
                      if absolute and origin and origin[:2] == (site, 4) else None)
            inbound.append((origin, source.name, site, destination or symbol.name or SECTION, reader))
    if not has_relocations:
        raise ValueError("cold text guard needs linked relocations")
    def only_cold_readers(item, visited):
        inbound_users = users[item]
        if not inbound_users or item in visited:
            return False
        return all(section == SECTION or (data is not None and only_cold_readers(data, visited | {item}))
                   for section, data, _ in inbound_users)

    for origin, section, site, destination, reader in inbound:
        if reader and users[origin] and all(reader == (data[2] if data else function)
                                            for _, data, function in users[origin]):
            continue
        if origin is not None and only_cold_readers(origin, set()):
            continue
        problems.append(f"{origin[2] if origin else section} at {site:#x} -> {destination}")
    if problems:
        raise ValueError("unapproved inbound cold text references:\n" + "\n".join(sorted(set(problems))))
