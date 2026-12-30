"""X30 1.03 film-register shadow decoder.

The X30 image keeps the 56 film-bank descriptors at 0x00b9c290; the bytes are
identical to the X70/X-E2 table (same SHA-256), so the checked X-E2 parser is
reused. The reset at 0x01106be4 passes SHADOW to the wrapper 0x0093b7ec, which
calls the warp copy helper 0x0093b7b4 (DESCRIPTORS, count 56). Film decoding
itself is shared with :mod:`emulator.film_stage`.
"""
import hashlib
import struct
from types import MappingProxyType

from emulator import film_stage as model
from emulator.firmwares.xe2_411 import film_stage as xe2
from tools import firmware_registry

FIRMWARE_ID = "x30-103"
FIRMWARE_SHA256 = "76c9fcbdd6d02ca0b376146fd326927e1ea7a5b0055daac755eb8c152e983084"

SHADOW = 0x0155E6AC
SHADOW_BYTES = xe2.SHADOW_BYTES
DESCRIPTORS = 0x00B9C290

_SECTION_SHA256 = {
    "stream-0016025c": "19bd9d935f4493fd998f5812d9c5bca234584c854f5b479a998eb40e726238f3",
    "stream-0032025c": "bbc09fef435fb963e669408d38c599be6640de21fffadd164a0ed262b88fdd1c",
}

# Reset (tst #0x1000; r0=SHADOW; bl wrapper), wrapper, and copy helper
# (r1=DESCRIPTORS, r2=56): complete bodies.
_ROLE_WITNESSES = (
    (0x01106BE4, 0x140,
     "551341d75916447f313bac7f78e5ae6176dd9061ad1b6ec588b52245abe87941"),
    (0x0093B7EC, 0x10,
     "22d7180997dd801b01523eb904aa058c4411654d038db81ee53b3744a1e4f5c7"),
    (0x0093B7B4, 0x1C,
     "9f54606bb436ab47e83be714f7ac1d8a8ca4767df5994d5d4e480779d8c140ac"),
)


def _section_bytes(address, size, sections):
    matches = [(base, data) for base, data in sections
               if base <= address and address + size <= base + len(data)]
    if len(matches) != 1:
        raise ValueError(f"pinned X30 range {address:#x}+{size:#x} is outside its main section")
    base, data = matches[0]
    return data[address - base:address - base + size]


def _verified_shadow_map(firmware_id):
    if firmware_id != FIRMWARE_ID:
        raise ValueError(f"film shadow decoder requires {FIRMWARE_ID}, got {firmware_id!r}")
    entry = firmware_registry.load(FIRMWARE_ID)
    manifest = firmware_registry.mapped_manifest(entry)
    if entry["source"]["sha256"] != FIRMWARE_SHA256 or manifest["source_sha256"] != FIRMWARE_SHA256:
        raise ValueError(f"{FIRMWARE_ID} source firmware identity changed")
    sections = []
    for name, expected in _SECTION_SHA256.items():
        matches = [s for s in manifest["sections"] if s["name"] == name]
        raw = (firmware_registry.ROOT / matches[0]["file"]).read_bytes() if len(matches) == 1 else b""
        if len(matches) != 1 or matches[0]["sha256"] != expected or hashlib.sha256(raw).hexdigest() != expected:
            raise ValueError(f"{FIRMWARE_ID} section {name} identity changed")
        sections.append((matches[0]["address"], raw))
    for address, size, expected in _ROLE_WITNESSES:
        if hashlib.sha256(_section_bytes(address, size, sections)).hexdigest() != expected:
            raise ValueError(f"X30 film shadow role witness changed at {address:#x}")
    return xe2._parse_descriptors(_section_bytes(DESCRIPTORS, xe2.DESCRIPTOR_BYTES, sections))


class VerifiedFilmStageDecoder:
    """Validated X30 decoder for repeated RAM-shadow snapshots."""
    __slots__ = ("_firmware_id", "_register_to_shadow")

    def __init__(self, firmware_id=FIRMWARE_ID):
        self._firmware_id = firmware_id
        self._register_to_shadow = MappingProxyType(_verified_shadow_map(firmware_id))

    @property
    def firmware_id(self):
        return self._firmware_id

    @property
    def register_to_shadow(self):
        return self._register_to_shadow

    def registers_from_shadow(self, shadow):
        if len(shadow) < SHADOW_BYTES:
            raise ValueError(f"X30 film shadow requires {SHADOW_BYTES} bytes")
        return {register_offset: struct.unpack_from("<I", shadow, shadow_offset)[0]
                for register_offset, shadow_offset in sorted(self._register_to_shadow.items())}

    def decode_shadow(self, shadow):
        return model.decode(self.registers_from_shadow(shadow))
