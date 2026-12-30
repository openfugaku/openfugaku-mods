"""The room each linked region of an SD card image has left, read from the linker's map.

The linker script's own assertions give the limits, so a reserve they keep is not counted as free."""

from collections import Counter
import re

LIMIT = re.compile(r'ASSERT\((__x70mod_\w*?region)_end <= (0x[0-9a-f]+), "mod (?:(\w+) )?region overflow"\)')
SYMBOL = re.compile(r"^\s+0x([0-9a-f]+)\s+(__x70mod_\w+) = ", re.MULTILINE)
ROOM = "free bytes by region"
INPUT = re.compile(r"^\s+(?:\S+\s+)?0x([0-9a-f]+)\s+0x([0-9a-f]+)\s+(\S.*)$", re.MULTILINE)


def region_rooms(script, link_map, card_regions, owners):
    """[{name, kind, address, size, used, owners}] in script order.

    `card_regions` are the target's, for their names; `owners` maps an object path to its owner.
    `owners` in a row is [[owner, bytes]], largest first."""
    symbols = {name: int(value, 16) for value, name in SYMBOL.findall(link_map)}
    names = {int(str(region["address"]), 0): region["name"] for region in card_regions}
    inputs = [(int(address, 16), int(size, 16), owners.get(path)) for address, size, path in INPUT.findall(link_map)]
    rooms = []
    for prefix, limit, kind in LIMIT.findall(script):
        start, end = symbols.get(prefix + "_start"), symbols.get(prefix + "_end")
        if start is None or end is None:
            continue
        held = Counter()
        for address, size, owner in inputs:
            if owner is not None and size and start <= address < end:
                held[owner] += size
        rooms.append(dict(name=names.get(start, f"{start:#x}"), kind=kind or "code", address=start,
                          size=int(limit, 16) - start, used=end - start, owners=[list(row) for row in held.most_common()]))
    return rooms


def room_line(rooms):
    return f"{ROOM}: " + ", ".join(
        f"{room['name']} ({room['kind']}) {room['size'] - room['used']:,} of {room['size']:,}" for room in rooms)


def overflow_report(rooms):
    """One line for each region that is too full, then the room of all of them; empty when all fit."""
    lines = [
        f"mod {room['kind']} region overflow: {room['name']} at {room['address']:#x} holds {room['size']:,} bytes and "
        f"needs {room['used']:,}, {room['used'] - room['size']:,} too many; by owner "
        + ", ".join(f"{owner} {size:,}" for owner, size in room["owners"])
        for room in rooms if room["used"] > room["size"]]
    return "\n".join([*lines, room_line(rooms)]) if lines else ""
