"""Checked X-E2S 1.11 shadow and descriptor map for the live film bank."""
from hashlib import sha256

from emulator.firmwares.xe2_411 import film_stage as xe2
from tools.bringup.locators.firmware_image import FirmwareImage

FIRMWARE_ID = "xe2s-111"
FIRMWARE_SHA256 = "a34859b8e7ad2b915bcb77b337ddca4799cc29141a57de88909ee5746c62d424"
SHADOW = 0x01554178
SHADOW_BYTES = xe2.SHADOW_BYTES
DESCRIPTORS = 0x00B7D810

# Reset loads SHADOW in r0 and calls the wrapper. The wrapper retains r0 and
# calls the helper that loads DESCRIPTORS in r1 and the count (56) in r2.
_ROLE_WITNESSES = (
    (0x010F22B4, 0x140, "a12fd52e9aa39388d768eb3e8381e60f079d6fd4e2da1d09d04aeb8ca00c5ae2"),
    (0x00939234, 0x10, "22d7180997dd801b01523eb904aa058c4411654d038db81ee53b3744a1e4f5c7"),
    (0x009391FC, 0x1C, "7bb398b46ea39ba81fd923c96fd13e261c00bf554bdb0f7a377250bc7daab096"),
)


class VerifiedFilmStageDecoder(xe2.FilmStageDecoder):
    def __init__(self):
        image = FirmwareImage(FIRMWARE_ID)
        if image.entry["source"]["sha256"] != FIRMWARE_SHA256:
            raise ValueError("X-E2S firmware identity changed")
        for address, size, digest in _ROLE_WITNESSES:
            if sha256(image.read(address, size)).hexdigest() != digest:
                raise ValueError(f"X-E2S film shadow role witness changed at {address:#x}")
        register_to_shadow = xe2._parse_descriptors(image.read(DESCRIPTORS, xe2.DESCRIPTOR_BYTES))
        super().__init__(FIRMWARE_ID, register_to_shadow)
