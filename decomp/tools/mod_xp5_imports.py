"""Stock imports owned by the selected XP5 implementations.

Every locator must agree with the firmware ledger where both provide a
symbol. A different spelling of the same function is a linker alias, never
a second function at that address (which would make CALL ambiguous).
"""

import hashlib
import struct


def providers():
    from decomp.mods.lib.development.xp5 import locate as development
    from decomp.mods.lib.screen.xp5 import locate as screen

    return {"screen/xp5": screen, "development/xp5": development}


def normalized(word):
    # Retain opcodes, register allocation, local control flow and constants.
    # Function distances, global pages and structure offsets vary by release.
    if word >> 26 == 0x25:  # BL
        return word & 0xfc000000
    if word & 0x9f000000 == 0x90000000:  # ADRP
        return word & 0x9f00001f
    if word & 0xffc00000 == 0x91000000 or word & 0x3b000000 == 0x39000000:
        return word & ~0x3ffc00  # ADD X, or load/store with unsigned offset
    return word


def fingerprint(code):
    shape = b"".join(struct.pack("<I", normalized(w)) for w, in struct.iter_unpack("<I", code))
    return hashlib.sha256(shape).hexdigest()


def symbol(name, address, data, *, kind="function", suffix=b""):
    row = dict(name=name, address=hex(address), end=hex(address + len(data)),
               kind=kind, sha256=hashlib.sha256(data).hexdigest())
    if suffix:
        # A reviewed ledger extent may also include an adjacent literal
        # pool or helper. Verify the entire longer extent in that case.
        row["extended"] = dict(end=hex(address + len(data) + len(suffix)),
                               sha256=hashlib.sha256(data + suffix).hexdigest())
    return row


def bind(rows, located):
    """Respect existing ledger names and reject disagreement with the locator."""
    aliases = {}
    functions_at = {}
    for name, row in rows.items():
        if row["kind"] == "function":
            functions_at.setdefault(int(row["address"], 0), []).append(name)
    for name, found in located.items():
        address = int(found["address"], 0)
        matches = functions_at.get(address, []) if found["kind"] == "function" else []
        if len(matches) > 1:
            raise ValueError(f"ambiguous XP5 ledger entry for {name}")
        key = matches[0] if matches else name
        if key != name:
            if name in rows:
                raise ValueError(f"conflicting XP5 ledger name {name}")
            aliases[name] = key
        current = rows.setdefault(key, found)
        if "extended" in found and current["end"] and int(current["end"], 0) == int(found["extended"]["end"], 0):
            found = found | found["extended"]
        if (current["kind"] != found["kind"] or current["sha256"] != found["sha256"]
                or any(not current[k] or int(current[k], 0) != int(found[k], 0) for k in ("address", "end"))):
            raise ValueError(f"XP5 locator disagrees with ledger for {key}")
    return aliases
