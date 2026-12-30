"""Static extraction of native X100VI 1.31 UI resources, never execution.

Read-only input is the hash-pinned DAT checked by generate.py. Resource
addresses are catalog-derived static mappings, not camera RAM observations.
Generated blobs and receipts stay in the mod's ignored build directory.
"""
import hashlib
import struct


def _sha(data):
    return hashlib.sha256(data).hexdigest()

RESOURCE_BASE = 0x681000
CATALOG_OFFSET = 0xbfb0
CATALOG_COUNT = 0x114a
LANGUAGE_DAT = 0x31202bc
LANGUAGE_BASE = 0xf41000
TEXT_COUNT = 0x132b
# Order matches generate.X100VI_NAMES: the five color films, then ACROS N,
# Ye, R and G. The original descriptions are fixed lines, including Bleach
# Bypass's trailing space; no rewording or reflow. ACROS has no extracted
# artwork (film_icons.py draws it), so ICONS lists the color films only.
DESCRIPTIONS = [0x8de, 0xb28, 0xbe9, 0xd38, 0x11b5, 0x32c, 0x32d, 0x32e, 0x32f]
ICONS = {
    'picker': [0x9cf, 0x9cb, 0x9d1, 0x9cd, 0x9c5],
    'q': [0xaa9, 0xaa7, 0xaaa, 0xaa8, 0xaa4],
}
# The same films' I.Q. picker badges (150x42, the menu row value), in the same profile order:
# the X100VI picker records hold each badge word 24 bytes before the film's picker icon above,
# with its DESCRIPTIONS id between (decoded stream 009c02bc offsets 0x76fc10, 0x76fb50,
# 0x76fc70, 0x76fbb0, 0x76fa30, each repeated 0xb60 later). Not in ICONS: the X-T20 port uses
# no badges.
BADGES = [0xc14, 0xc12, 0xc15, 0xc13, 0xc0f]
SIZES = {'picker': (36, 36), 'q': (80, 48), 'badge': (150, 42)}


def vectors(decoded):
    """vector(ident, style) -> (blob, pointer): a GVFF resource of the decoded stream's catalog,
    to the next distinct catalog pointer (alignment padding included), checked against SIZES."""
    rows = [struct.unpack_from('<HHIQ', decoded, CATALOG_OFFSET + 16*i)
            for i in range(CATALOG_COUNT)]
    pointers = sorted({row[3] for row in rows
                       if RESOURCE_BASE <= row[3] < RESOURCE_BASE+len(decoded)})

    def vector(ident, style):
        width, height, kind, pointer = rows[ident]
        end = next(p for p in pointers if p > pointer)
        blob = decoded[pointer-RESOURCE_BASE:end-RESOURCE_BASE]
        if kind != 1 or blob[:4] != b'GVFF' or blob[8:12] != b'\x02\x00\x01\x00':
            raise ValueError('Unsupported modern vector resource')
        if (width, height) != SIZES[style]:
            raise ValueError('Unexpected modern icon dimensions')
        return blob, pointer
    return vector


def extract(inverted, decoded, sha, *, bitmap_first):
    vector = vectors(decoded)
    icons = []
    for style, ids in ICONS.items():
        for profile, ident in enumerate(ids):
            blob, pointer = vector(ident, style)
            width, height = SIZES[style]
            icons.append(dict(style=style, profile=profile, source_resource=hex(0xff000000+ident),
                              source_catalog_address=hex(RESOURCE_BASE+CATALOG_OFFSET+16*ident),
                              source_address=hex(pointer), decoded_offset=hex(pointer-RESOURCE_BASE),
                              width=width, height=height, size=len(blob), sha256=sha(blob),
                              extent='To next distinct catalog pointer, including any alignment padding',
                              blob=blob, resource=bitmap_first+len(icons)))
    return icons, descriptions(inverted)


def descriptions(inverted):
    """The X100VI English film descriptions (text only, no artwork)."""
    descriptions = []
    for ident in DESCRIPTIONS:
        catalog = LANGUAGE_DAT+ident*16
        header = inverted[catalog:catalog+16]
        count = header[2]
        pointer = struct.unpack_from('<Q', header, 8)[0]
        if not 1 <= count <= 3:
            raise ValueError('Unexpected description line count')
        lines = []
        for i in range(count):
            record = LANGUAGE_DAT+pointer-LANGUAGE_BASE+16*i
            line_pointer = struct.unpack_from('<Q', inverted, record)[0]
            offset = LANGUAGE_DAT+line_pointer-LANGUAGE_BASE
            end = offset
            while end+2 <= LANGUAGE_DAT+0x60000 and inverted[end:end+2] != b'\0\0':
                end += 2
            if end+2 > LANGUAGE_DAT+0x60000:
                raise ValueError('Unterminated native description')
            raw = inverted[offset:end+2]
            text = raw[:-2].decode('utf-16le')
            if not text or any(not 32 <= ord(ch) < 127 for ch in text):
                raise ValueError('Unexpected English description encoding')
            lines.append(dict(text=text, DAT_offset=hex(offset), source_address=hex(line_pointer),
                              line_record_DAT_offset=hex(record), sha256=_sha(raw)))
        descriptions.append(dict(source_resource=hex(ident),
                                 catalog_DAT_offset=hex(catalog), header_sha256=_sha(header), lines=lines))
    return descriptions
