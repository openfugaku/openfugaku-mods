"""X-E2 4.11 film-register shadow decoder.

The X-E2 image reads its 56 film-bank descriptors at 0x00b7d570 from the
0x01545398 snapshot. The descriptor bytes and the code that connects them are
pinned below; film decoding itself is shared with :mod:`emulator.film_stage`.
"""
import hashlib
import struct
from types import MappingProxyType

from emulator import film_stage as model
from tools import firmware_registry

FIRMWARE_ID = "xe2-411"
FIRMWARE_SHA256 = "d324e1475dd99d5ebace3bf689262df671829adb32262ba13cd9b0743ca99bb7"

SHADOW = 0x01545398
SHADOW_BYTES = 0x180
REGISTER_BASE = 0xFFF19000
DESCRIPTORS = 0x00B7D570
DESCRIPTOR_COUNT = 56
DESCRIPTOR_BYTES = DESCRIPTOR_COUNT * 12
DESCRIPTOR_SHA256 = "22bf4f967f7dfdbff1f0f7effa51efb6c39dbc0d3fd6ce14c50a004cc0d09be4"

_SECTION_SHA256 = {
    "stream-0016025c": "57236181275971691cc1248489626464115aa2bf3957ad52d65c201ef7e82403",
    "stream-0032025c": "e993218f5860e82c08befab54490a361465efc3cfff32290236c7f1bf5447d35",
}

# Complete selected-firmware bodies establish the shadow/table relationship:
# reset uses SHADOW, then the warp copy helper loads DESCRIPTORS and count 56.
_ROLE_WITNESSES = (
    (0x010E3658, 0x140,
     "7dbd0d4a3d297b700085a7236cb913f8a8555e1852034cc198dfa13de2848949"),
    (0x009390F8, 0x1C,
     "c7fdb7f058b784ab8ab9d6efc1c16d7ba62909771955768338cb4228e8b0f928"),
)


def _source_firmware(firmware_id):
    if firmware_id != FIRMWARE_ID:
        raise ValueError(f"film shadow decoder requires {FIRMWARE_ID}, got {firmware_id!r}")
    entry = firmware_registry.load(FIRMWARE_ID)
    if entry["source"]["sha256"] != FIRMWARE_SHA256:
        raise ValueError(f"{FIRMWARE_ID} source firmware identity changed")
    return entry


def _verified_sections(entry):
    manifest = firmware_registry.mapped_manifest(entry)
    if manifest["source_sha256"] != FIRMWARE_SHA256:
        raise ValueError(f"{FIRMWARE_ID} mapped image belongs to another source")
    verified = {}
    for name, expected_hash in _SECTION_SHA256.items():
        matches = [section for section in manifest["sections"] if section["name"] == name]
        if len(matches) != 1 or matches[0]["sha256"] != expected_hash:
            raise ValueError(f"{FIRMWARE_ID} section {name} identity changed")
        section = matches[0]
        raw = (firmware_registry.ROOT / section["file"]).read_bytes()
        if hashlib.sha256(raw).hexdigest() != expected_hash:
            raise ValueError(f"{FIRMWARE_ID} section {name} bytes changed")
        verified[name] = (section["address"], raw)
    return verified


def _section_bytes(address, size, sections):
    matches = [(base, data) for base, data in sections.values()
               if base <= address and address + size <= base + len(data)]
    if len(matches) != 1:
        raise ValueError(f"pinned XE2 range {address:#x}+{size:#x} is outside its main section")
    section_base, section = matches[0]
    offset = address - section_base
    return section[offset:offset + size]


def _parse_descriptors(raw):
    if len(raw) != DESCRIPTOR_BYTES:
        raise ValueError(f"expected {DESCRIPTOR_BYTES} descriptor bytes, got {len(raw)}")
    if hashlib.sha256(raw).hexdigest() != DESCRIPTOR_SHA256:
        raise ValueError("X-E2 film descriptor table identity changed")

    mapping = {}
    word_count = 0
    for destination, source_offset, count, reserved in struct.iter_unpack("<IIHH", raw):
        if (reserved != 0 or count == 0 or destination < REGISTER_BASE
                or destination >= REGISTER_BASE + 0x1000
                or (destination - REGISTER_BASE) % 4 or source_offset % 4
                or source_offset + count * 4 > SHADOW_BYTES):
            raise ValueError("X-E2 film descriptor contract changed")
        for index in range(count):
            register_offset = destination - REGISTER_BASE + index * 4
            shadow_offset = source_offset + index * 4
            if register_offset in mapping:
                raise ValueError("X-E2 film descriptors overlap")
            mapping[register_offset] = shadow_offset
            word_count += 1
    if word_count != 96 or max(mapping.values()) + 4 != SHADOW_BYTES:
        raise ValueError("X-E2 film descriptor extent changed")
    return mapping


def _verified_shadow_map(firmware_id):
    entry = _source_firmware(firmware_id)
    sections = _verified_sections(entry)

    for address, size, expected_hash in _ROLE_WITNESSES:
        body = _section_bytes(address, size, sections)
        if hashlib.sha256(body).hexdigest() != expected_hash:
            raise ValueError(f"X-E2 film shadow role witness changed at {address:#x}")

    table = _section_bytes(DESCRIPTORS, DESCRIPTOR_BYTES, sections)
    return _parse_descriptors(table)


class FilmStageDecoder:
    """Decode repeated RAM snapshots using a checked descriptor map."""

    __slots__ = ("_firmware_id", "_register_to_shadow")

    def __init__(self, firmware_id, register_to_shadow):
        self._firmware_id = firmware_id
        self._register_to_shadow = MappingProxyType(register_to_shadow)

    @property
    def firmware_id(self):
        return self._firmware_id

    @property
    def register_to_shadow(self):
        return self._register_to_shadow

    def registers_from_shadow(self, shadow):
        """Decode the XE2 snapshot prefix into FFF19000 register words."""
        if len(shadow) < SHADOW_BYTES:
            raise ValueError(f"{self.firmware_id} film shadow requires {SHADOW_BYTES} bytes")
        return {register_offset: struct.unpack_from("<I", shadow, shadow_offset)[0]
                for register_offset, shadow_offset in sorted(self._register_to_shadow.items())}

    def decode_shadow(self, shadow):
        """Decode one XE2 snapshot with the shared film-stage arithmetic."""
        return model.decode(self.registers_from_shadow(shadow))


class VerifiedFilmStageDecoder(FilmStageDecoder):
    def __init__(self, firmware_id=FIRMWARE_ID):
        super().__init__(firmware_id, _verified_shadow_map(firmware_id))
