"""Checked X100T 1.11 shadow and descriptor map for the live film bank.

The X100T image keeps the same 56 film-bank descriptor bytes as X70/X-E2/X-E2S
(identical SHA-256, so the checked X-E2 parser is reused), at 0x00b5f080. The
reset path ``image_pipeline_reset_configurations`` loads the snapshot at
0x01532734 in r0 and calls the ``hw_image_warp_read`` wrapper, which loads the
descriptor table through ``hw_image_warp_read_copies``. Film decoding itself is
shared with :mod:`emulator.film_stage`.
"""
from hashlib import sha256

from emulator.firmwares.xe2_411 import film_stage as xe2
from tools.bringup.locators.firmware_image import FirmwareImage

FIRMWARE_ID = "x100t-111"
FIRMWARE_SHA256 = "8c84b29e3b9b4b7385653e66c7027707995826ddf29a7e80232302de60f3dd3d"
SHADOW = 0x01532734
SHADOW_BYTES = xe2.SHADOW_BYTES
DESCRIPTORS = 0x00B5F080

# Reset (tst #0x1000; r0=SHADOW; bl wrapper), wrapper, and copy helper
# (r1=DESCRIPTORS, r2=56): complete bodies.
_ROLE_WITNESSES = (
    (0x010CAD7C, 0x140,
     "ca52a73ec05a0d95f75179123b34209fabc67e2d6abb0fc1dc50f8c03d6fd5d4"),
    (0x0093CB7C, 0x10,
     "22d7180997dd801b01523eb904aa058c4411654d038db81ee53b3744a1e4f5c7"),
    (0x0093CB44, 0x1C,
     "d890d9ef54b4cd792712d043a91917fa4d22935413d96eba8c270afe8ff0b955"),
)


class VerifiedFilmStageDecoder(xe2.FilmStageDecoder):
    def __init__(self):
        image = FirmwareImage(FIRMWARE_ID)
        if image.entry["source"]["sha256"] != FIRMWARE_SHA256:
            raise ValueError("X100T firmware identity changed")
        for address, size, digest in _ROLE_WITNESSES:
            if sha256(image.read(address, size)).hexdigest() != digest:
                raise ValueError(f"X100T film shadow role witness changed at {address:#x}")
        register_to_shadow = xe2._parse_descriptors(image.read(DESCRIPTORS, xe2.DESCRIPTOR_BYTES))
        super().__init__(FIRMWARE_ID, register_to_shadow)
