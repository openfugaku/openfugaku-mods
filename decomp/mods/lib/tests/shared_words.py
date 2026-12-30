"""Hook words of a shared build, limited to the firmware images a harness maps.

A shared runtime build holds several mods, and another mod's hook words can lie in
an image the test does not map; the harness refuses a patch outside the images it was
given, so a test passes only the words inside them."""
import json
import struct
from pathlib import Path

MAPPED = Path(__file__).resolve().parents[4]/'firmware/mapped/manifest.json'


def inside(words, sections):
    """The `words` whose address lies in one of the named mapped `sections`."""
    ranges = [(s['address'], s['address'] + s['size']) for s in json.loads(MAPPED.read_text())['sections']
              if s['name'] in sections]
    return [w for w in words if any(low <= int(w['address'], 16) < high for low, high in ranges)]


def patches(words, sections):
    """(address, little-endian new word) for the words inside `sections`."""
    return [(int(w['address'], 16), struct.pack('<I', int(w['new'], 16))) for w in inside(words, sections)]
