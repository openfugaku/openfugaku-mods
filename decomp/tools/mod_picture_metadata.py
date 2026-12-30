"""Validate selected MakerNote records against each target's stock writer."""

from hashlib import sha256
from struct import iter_unpack


SECTION = "fm_picture_tags"


def declarations(data):
    """ARM32 linker records: owner, tag, TIFF type, format version, callbacks."""
    return [list(record[:4]) for record in iter_unpack("<IHBBII", data)]


def validate(target, records, stocks, symbols, selected_owners=()):
    firmware = target["firmware"]
    metadata = target.get("picture_metadata", {})
    inventory = metadata.get("maker_note")
    namespace = inventory["namespace"] if inventory else metadata.get("namespace", "MakerNote")
    label = f"{firmware} {namespace}"
    retained = [row for row in metadata.get("retained", ())
                if row["owner"] in selected_owners]
    if not records and not retained and inventory is None:
        return
    if inventory is None:
        raise ValueError(f"{label}: missing stock writer inventory")
    address = int(inventory["address"], 0)
    count = inventory["count"]
    stride = inventory["stride"]
    digest = inventory["sha256"]
    capacity = inventory["capacity"]
    extent = count * stride
    table = next((row["data"][address - row["base"]:address - row["base"] + extent]
                  for row in stocks if row["base"] <= address
                  and address + extent <= row["base"] + len(row["data"])), b"")
    if (len(table) != extent or symbols.get(inventory["symbol"]) != address
            or sha256(table).hexdigest() != digest):
        raise ValueError(f"{label}: stale stock writer inventory at {address:#x}")
    reserved = {int.from_bytes(table[i:i + 2], "little") for i in range(0, extent, stride)}
    seen = {}
    for row in retained:
        owner = row["owner"]
        for tag in row["ids"]:
            tag = int(tag, 0)
            name = f"{owner} (retained registration)"
            if tag in reserved:
                raise ValueError(f"{label} {tag:#06x}: {name} conflicts with stock")
            if tag in seen:
                raise ValueError(f"{label} {tag:#06x}: {name} conflicts with {seen[tag]}")
            seen[tag] = name
    for library, (owner, tag, kind, version) in records:
        name = f"{library} (feature {owner})"
        if not owner or not version or kind not in (3, 4):
            raise ValueError(f"{label} {tag:#06x}: invalid declaration by {name}")
        if tag in reserved:
            raise ValueError(f"{label} {tag:#06x}: {name} conflicts with stock")
        if tag in seen:
            raise ValueError(f"{label} {tag:#06x}: {name} conflicts with {seen[tag]}")
        seen[tag] = name
    if len(seen) > 32:
        raise ValueError(f"{label}: {len(seen)} selected declarations exceed snapshot capacity 32")
    if count + len(seen) > capacity:
        raise ValueError(f"{label}: {count} stock rules and {len(seen)} selected declarations "
                         f"exceed writer capacity {capacity}")
