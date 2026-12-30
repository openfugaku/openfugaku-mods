"""Refuse a mod's stored setting value that the camera's own firmware has no row for.

Stock turns a stored setting into a native value through one code table per
setting. A mod that replaces or extends such a table to add a choice leaves the added value
in the camera's settings, where a start without mods reads it back through the
stock table: the lookup misses and answers native value 0, whatever that means
for the setting. Every added value needs X70_STOCK_CHOICE, or a stock_fallbacks
declaration of the accepted stock result, or a known defect line in the ratchet.
"""

import bisect
import struct
import sys

from decomp.tools import mod

RATCHET = "stock-values"
# The located array of code table pointers, indexed by setting id.
ARRAYS = ("ui_setting_code_tables", "setp_conv_tables")
RUN_TIME = "run-time"
END, NO_VALUE, ROW_LIMIT = 0xFFFF, 0x7FFFFFFE, 4096


def code_table(read, table):
    """({stored value: whether its row has a native value}, end address), or None when unreadable.

    Stock's lookup takes the first row with the stored value; a row without a native value is a miss."""
    values = {}
    for row in range(table, table + 16 * ROW_LIMIT, 16):
        try:
            words = [read(row + column) for column in (0, 4, 8)]
        except (mod.ModError, ValueError):
            return None
        if words == [END] * 3:
            values.pop(NO_VALUE, None)
            return values, row + 16
        values.setdefault(words[0], words[2] != NO_VALUE)
    return None


def patched_reader(words, elf, read_stock):
    """Read memory as the build leaves it: linked data, then patched words, then stock.

    Storage a mod fills at run time has no build-time value."""
    patched = {word["address"]: word["new"] for word in words}

    def read(address):
        for section in elf["sections"].values():
            offset = address - section["address"]
            if 0 <= offset < section["size"]:
                if section["nobits"]:
                    raise ValueError(f"{address:#x} is filled at run time")
                return struct.unpack_from("<I", section["data"], offset)[0]
        return patched[address] if address in patched else read_stock(address)
    return read


def added_values(words, base, read_stock, read_new):
    """[(word, setting, stock table, values stock misses, or None when unreadable)] per changed table.

    A table changes through its pointer or through its own rows. The array ends at the first
    pointer that is not a code table; words past it are other data."""
    hooks = {word["address"]: word for word in words}
    addresses, tables, added, address = sorted(hooks), {}, [], base
    while True:
        pointer = read_stock(address)
        if pointer and pointer not in tables:
            tables[pointer] = code_table(read_stock, pointer)
        if (table := tables[pointer] if pointer else ({}, 0)) is None:
            break
        stock, end = table
        inside = bisect.bisect_left(addresses, pointer)
        inside = addresses[inside] if inside < len(addresses) and addresses[inside] < end else None
        if word := hooks.get(address) or hooks.get(inside):
            new = code_table(read_new, read_new(address))
            values = None if new is None else {value for value, native in new[0].items()
                                               if value not in stock or native and not stock[value]}
            added.append((word, (address - base) // 4, pointer, values))
        address += 4
    if not tables or not any(tables.values()):
        raise mod.ModError(f"The setting code tables are not at 0x{base:08x}, where the target locates them")
    return added


def declared_fallbacks(components, firmware):
    """[(component, table, values)] the selected manifests accept on this firmware."""
    rows = []
    for component in components:
        for entry in component["meta"].get("stock_fallbacks", []):
            problem = f"{component['name']}: stock_fallbacks needs tables, values, stock and targets with evidence"
            if not isinstance(entry, dict) or set(entry) != {"tables", "values", "stock", "targets"}:
                raise mod.ModError(problem)
            tables, values, stock, targets = (entry[key] for key in ("tables", "values", "stock", "targets"))
            texts = [stock, *targets.values()] if isinstance(targets, dict) else [None]
            if (not isinstance(tables, list) or not tables or any(not isinstance(name, str) for name in tables)
                    or not (values == RUN_TIME or isinstance(values, list) and values
                            and all(type(value) is int for value in values))
                    or len(texts) < 2 or any(not isinstance(text, str) or not text.strip() for text in texts)):
                raise mod.ModError(problem)
            if firmware in targets:
                rows.extend((component["name"], table, [None] if values == RUN_TIME else values) for table in tables)
    return rows


def known_defects(text, firmware):
    """[(owner, table, value)] of the ratchet's `firmware owner table value problem` lines."""
    from tools import firmware_registry

    rows = []
    for number, line in enumerate(text.splitlines(), 1):
        if not line.strip() or line.startswith("#"):
            continue
        fields = line.split(None, 4)
        if len(fields) < 5 or not fields[3].isdigit():
            raise mod.ModError(f"{RATCHET}.txt:{number}: expected `firmware owner table value problem`")
        if fields[0] not in firmware_registry.entries():
            raise mod.ModError(f"{RATCHET}.txt:{number}: unknown firmware {fields[0]}")
        library = fields[1].startswith(mod.LIB_PREFIX)
        manifest = (mod.LIBS / fields[1].removeprefix(mod.LIB_PREFIX) / "lib.json" if library
                    else mod.MODS / fields[1] / "mod.json")
        if not manifest.is_file():
            raise mod.ModError(f"{RATCHET}.txt:{number}: {fields[1]} is no mod or library")
        if fields[0] == firmware:
            rows.append((fields[1], fields[2], int(fields[3])))
    return rows


def framework_owned(setting, values, choices):
    """The added values X70_STOCK_CHOICE keeps out of stock storage for this setting."""
    choice = next((choice for choice in choices if choice["setting"] == setting), None)
    if choice is None:
        return set()
    count = len(choice["values"])
    # A profile_value callback maps the keys to the table's values; only their number is known here.
    if choice["maps_values"]:
        return values if len(values) == count else set()
    return values & set(range(choice["first_key"], choice["first_key"] + count))


def check(words, elf_bytes, elf, *, firmware, symbols, read_stock, components, ratchet=None):
    """Raise on an unaccepted value; return the notes a build report must show."""
    if ratchet is None:
        ratchet = (mod.MODS / "ratchets" / f"{RATCHET}.txt").read_text()
    fallbacks, defects = declared_fallbacks(components, firmware), known_defects(ratchet, firmware)
    base = next((symbols[name] for name in ARRAYS if name in symbols), None)
    if base is None:
        if fallbacks:
            raise mod.ModError(f"{firmware} has stock_fallbacks but no located setting code tables")
        return report([f"NOT checked: {firmware} has no located setting code tables ({' or '.join(ARRAYS)})"])
    replaced = [row for row in added_values(words, base, read_stock, patched_reader(words, elf, read_stock))
                if row[3] != set()]
    choices = mod.check_stock_choice_persistence(elf_bytes, linked=elf) if replaced else []
    names = {component["name"] for component in components}
    used, notes, problems = set(), [], []
    for word, setting, table, values in replaced:
        aliases = {name for name, address in symbols.items() if address in (base + 4 * setting, table)}
        values = {None} if values is None else values - framework_owned(setting, values, choices)
        for value in sorted(values, key=lambda value: -1 if value is None else value):
            accepted = {(name, alias, value) for name, alias, listed in fallbacks
                        if alias in aliases and value in listed}
            known = {row for row in defects if row[0] == word["mod"] and row[1] in aliases and row[2] == value}
            used |= accepted | known
            what = (f"{word['mod']}: setting {setting:#x} ({'/'.join(sorted(aliases)) or hex(table)}) "
                    + ("has a table with no build-time values" if value is None
                       else f"stores {value}, which stock {firmware} has no row for"))
            if known:
                notes.append(f"known defect: {what}; see ratchets/{RATCHET}.txt")
            elif not accepted:
                problems.append(f"{what}. Keep it out of stock storage with X70_STOCK_CHOICE, or declare the "
                                "documented stock result in stock_fallbacks (decomp/mods/lib/resources/README.md)")
    declared = {(name, table, value) for name, table, listed in fallbacks for value in listed}
    declared |= {row for row in defects if row[0] in names}
    problems.extend(f"{name}: {table} value {RUN_TIME if value is None else value} is declared for {firmware}, "
                    "but no changed table adds it; remove the declaration"
                    for name, table, value in sorted(declared - used, key=str))
    if problems:
        raise mod.ModError("\n".join(problems))
    return report(notes)


def report(notes):
    for note in notes:
        print(f"stock values: {note}", file=sys.stderr)
    return notes
