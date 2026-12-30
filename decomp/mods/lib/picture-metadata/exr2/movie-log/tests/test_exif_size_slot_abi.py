"""Check the stock MakerNote count-slot ABI on XE2 firmware targets."""
import hashlib
from pathlib import Path
import struct
import unittest

ROOT = Path(__file__).resolve().parents[4]

from tools.bringup.locators.firmware_image import FirmwareImage


TARGETS = {
    "xe2-411": {
        "firmware_sha256": "d324e1475dd99d5ebace3bf689262df671829adb32262ba13cd9b0743ca99bb7",
        "state_root": 0x018FC46C,
        "callback_root_words": "6c340ce38f3140e3",
        "callback_sha256": "358868c5da24bf83074b9d66e54aedc34582eaf50b89facf67c898bf8aa1806b",
        "exif_ifd_writer_sha256": (
            "e2969a205244c4b6e113225d2fdb7d4f2b2bdcc0f2f890e3aed868422d8d87d0"
        ),
        "filtered_writer_sha256": (
            "559ab52c92854a94c7c0f17982d9c3e90e0f38ebc5927615dc63cc0e02c97cc0"
        ),
        "maker_note_writer_sha256": (
            "5374ccacef683f03720724f31f8e49b4e3f5336ce93c8cb8039a8538351092f9"
        ),
        "codec_handler_sha256": "be34fba0ad24aadd572b83d1f84e0adba2aeea7e81552b07496e646054251ab4",
        "table_sha256": "f3aa11a2bf3739e500c748d5ef69de7865007ffd99c582b93618e1cdfb30d15a",
        "row_sha256": "3939735887dd4133ec8878a2addbdaf056b0f492fa4dfe4f6324ccd711a0892b",
    },
    "xe2s-111": {
        "firmware_sha256": "a34859b8e7ad2b915bcb77b337ddca4799cc29141a57de88909ee5746c62d424",
        "state_root": 0x01910D7C,
        "callback_root_words": "7c3d00e3913140e3",
        "callback_sha256": "0d997d7422f6fa664ea1cd4d26ad32211fdcb48cdee2b820520fcc9418e435d3",
        "exif_ifd_writer_sha256": (
            "a8bcd3083bb34b486696a9da3b98244f109719ae4f8e152a1dd8556d1eb94f75"
        ),
        "filtered_writer_sha256": (
            "766c196afcc776d06fd7e04128a259a1e8d81d50b6b1aa473ee48f77c7177aa9"
        ),
        "maker_note_writer_sha256": (
            "7fdadf5382bb24c3785727f2591874ddf61f963f0c8f1cce17fb54db915570cd"
        ),
        "codec_handler_sha256": "be34fba0ad24aadd572b83d1f84e0adba2aeea7e81552b07496e646054251ab4",
        "table_sha256": "f3aa11a2bf3739e500c748d5ef69de7865007ffd99c582b93618e1cdfb30d15a",
        "row_sha256": "3939735887dd4133ec8878a2addbdaf056b0f492fa4dfe4f6324ccd711a0892b",
    },
}

EXIF_IFD_WRITER = 0x01CE17CC
FILTERED_DIRECTORY_WRITER = 0x01CECEAC
MAKER_NOTE_WRITER = 0x01CE19C8
CODEC_PROCESS_EXIF = 0x01CEAA94
KIND1_TABLE = 0x01CF8FA8
MAKER_NOTE_ROW = 0x01CF9208
POINTER_PAIR_CALLBACK = 0x01CEC2BC


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def body(image, address):
    ranges = image.function_ranges(address)
    return ranges, b"".join(image.read(start, end - start) for start, end in ranges)


def movw_movt_value(image, address):
    instructions = image.instructions(address, 8)
    if len(instructions) != 2 or [ins.mnemonic for ins in instructions] != ["movw", "movt"]:
        raise AssertionError(f"Expected a MOVW/MOVT pair at {address:#x}")
    low, high = instructions
    if low.operands[0].reg != high.operands[0].reg:
        raise AssertionError(f"MOVW/MOVT destinations differ at {address:#x}")
    return low.operands[1].imm | high.operands[1].imm << 16


class MakerNoteSizeSlotABI(unittest.TestCase):
    def test_exififd_makernote_count_slot_on_xe2_targets(self):
        for firmware_id, expected in TARGETS.items():
            with self.subTest(firmware=firmware_id):
                self.check_target(firmware_id, expected)

    def check_target(self, firmware_id, expected):
        image = FirmwareImage(firmware_id, unit="overlay4a")
        self.assertEqual(image.entry["id"], firmware_id)
        self.assertEqual(image.entry["source"]["sha256"], expected["firmware_sha256"])
        root = expected["state_root"]

        # The ExifIFD path passes kind 1 to the filtered writer. Its selector
        # maps kind 1 to this exact 44-row table on both target builds.
        exif_ranges, exif_bytes = body(image, EXIF_IFD_WRITER)
        self.assertEqual(exif_ranges, ((EXIF_IFD_WRITER, EXIF_IFD_WRITER + 224),))
        self.assertEqual(sha256(exif_bytes), expected["exif_ifd_writer_sha256"])
        self.assertEqual(
            sha256(image.read(0x01CE184C, 20)),
            "323046dcd5bf3ab8ea3c672f838e5bae9b9214afe25ebb3086d616b769f25c3e",
        )

        self.assertEqual(image.read(0x01CECD7C, 4).hex(), "00f19f97")
        selector_targets = image.words(0x01CECD84, 9)
        self.assertEqual(selector_targets[1], 0x01CECE10)
        self.assertEqual(selector_targets.count(0x01CECE10), 1)
        self.assertEqual(image.read(0x01CECE10, 8).hex(), "a80f08e3cf0140e3")
        count_targets = image.words(0x01CECE38, 9)
        self.assertEqual(count_targets[1], 0x01CECE9C)
        self.assertEqual(count_targets.count(0x01CECE9C), 1)
        self.assertEqual(image.read(0x01CECE9C, 4).hex(), "2c00a0e3")

        table = image.read(KIND1_TABLE, 44 * 32)
        self.assertEqual(sha256(table), expected["table_sha256"])
        parsed_rows = []
        for index in range(44):
            row = table[index * 32:(index + 1) * 32]
            tag, flags, value_type, limit, callback, count = struct.unpack_from("<HHHHII", row)
            parsed_rows.append((index, tag, flags, value_type, limit, callback, count, row))
        tag_rows = [row for row in parsed_rows if row[1] == 0x927C]
        callback_rows = [row for row in parsed_rows if row[5] == POINTER_PAIR_CALLBACK]
        self.assertEqual(len(tag_rows), 1)
        self.assertEqual(len(callback_rows), 1)
        self.assertEqual(tag_rows, callback_rows)
        index, tag, flags, value_type, limit, callback, count, row_bytes = tag_rows[0]
        self.assertEqual((index, tag, flags, value_type, limit, callback, count),
                         (19, 0x927C, 0xB, 7, 1, POINTER_PAIR_CALLBACK, 0xFFFFFFFF))
        self.assertEqual(MAKER_NOTE_ROW, KIND1_TABLE + index * 32)
        self.assertEqual(sha256(row_bytes), expected["row_sha256"])

        # The registered callback saves entry+4 (count) at state+0x14 and
        # entry+8 (offset) at state+0x18, then marks the pair as active.
        callback = image.read(callback, 64)
        self.assertEqual(sha256(callback), expected["callback_sha256"])
        self.assertEqual(callback[8:16].hex(), expected["callback_root_words"])
        self.assertEqual(movw_movt_value(image, POINTER_PAIR_CALLBACK + 8), root)
        self.assertEqual(sha256(callback[16:40]),
                         "7ae704bf939a0d769e6d72907d4bd469aad1d23552b820eb50e5a09a917a8cd9")
        instructions = image.instructions(POINTER_PAIR_CALLBACK, 64)
        self.assertEqual(len(instructions), 16)
        self.assertEqual(instructions[-1].mnemonic, "bx")
        self.assertEqual(instructions[-1].op_str, "lr")
        self.assertFalse(any(ins.mnemonic in {"b", "bl", "blx", "bx"}
                             for ins in instructions[:-1]))
        self.assertEqual(image.read(POINTER_PAIR_CALLBACK + 64, 4).hex(), "04b02de5")

        # The complete MakerNote writer stores its accumulated result through
        # the four-byte pointer loaded from state+0x14, then returns that size.
        writer_ranges, writer_bytes = body(image, MAKER_NOTE_WRITER)
        self.assertEqual(writer_ranges, ((MAKER_NOTE_WRITER, MAKER_NOTE_WRITER + 360),))
        self.assertEqual(sha256(writer_bytes), expected["maker_note_writer_sha256"])
        self.assertEqual(
            image.read(0x01CE1B10, 20).hex(),
            expected["callback_root_words"] + "140093e50420a0e3cdaeb3eb",
        )
        self.assertEqual(movw_movt_value(image, 0x01CE1B10), root)
        self.assertEqual(image.read(0x01CE1B24, 4).hex(), "0600a0e1")

        filtered_ranges, filtered_bytes = body(image, FILTERED_DIRECTORY_WRITER)
        self.assertEqual(
            filtered_ranges,
            ((FILTERED_DIRECTORY_WRITER, FILTERED_DIRECTORY_WRITER + 968),),
        )
        self.assertEqual(sha256(filtered_bytes), expected["filtered_writer_sha256"])
        handler_ranges, handler_bytes = body(image, CODEC_PROCESS_EXIF)
        self.assertEqual(handler_ranges, ((CODEC_PROCESS_EXIF, CODEC_PROCESS_EXIF + 1108),))
        self.assertEqual(sha256(handler_bytes), expected["codec_handler_sha256"])
        self.assertEqual(sha256(image.read(0x01CEAB50, 20)),
                         "0b638b08185d88eb51a2706a9e4193670ba613015e8d5d61e79cd0092ab78e3a")


if __name__ == "__main__":
    unittest.main()
