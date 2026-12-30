"""Format 2.0 writer, refusals, checks, packed residents and resident group order."""

import dataclasses
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import unittest
import zlib


COMPONENT = Path(__file__).resolve().parents[1]
WORD = COMPONENT.parent / "word-access"
ROOT = COMPONENT.parents[3]
BUILD = COMPONENT / "out" / "tests"
from tools.boot_patch import format as boot_format  # noqa: E402


DATA_BASE = 0x10000000
DATA_SIZE = 0x1000
RESIDENT_BASE = 0x1D000000
RESIDENT_SIZE = 0x20000

CHECK_ADDRESS = 0x10000100
IMMEDIATE_DATA = 0x10000200
IMMEDIATE_CODE = 0x10000210
GROUP0_DATA = 0x10000300
GROUP0_CODE = 0x10000310
GROUP1_DATA = 0x10000320


def sample_patch():
    return boot_format.Patch(
        firmware_id="x70-110",
        checks=(
            boot_format.Check(CHECK_ADDRESS, b"\x11\x22\x33\x44"),
            boot_format.Check(IMMEDIATE_DATA, b"ABCD"),
            boot_format.Check(IMMEDIATE_CODE, b"\0" * 8),
        ),
        immediate=(
            boot_format.Run(IMMEDIATE_DATA, b"ABCD", b"wxyz"),
            boot_format.Run(IMMEDIATE_CODE, b"\0" * 8, b"\x55" * 8, True),
        ),
        groups=(
            boot_format.Group(
                (
                    boot_format.Run(GROUP0_DATA, b"old0", b"NEW0"),
                    boot_format.Run(GROUP0_CODE, b"old1", b"NEW1", True),
                ),
                0x1D1D84,
            ),
            boot_format.Group(
                (boot_format.Run(GROUP1_DATA, b"old2", b"NEW2"),), 0x1D0000
            ),
        ),
        resident_address=RESIDENT_BASE,
        apply_code=b"\x04\xF0\x1F\xE5",
    )


def memory_image(patch, length=DATA_SIZE):
    memory = bytearray(length)
    for check in patch.checks:
        memory[check.address - DATA_BASE : check.address - DATA_BASE + len(check.data)] = check.data
    runs = list(patch.immediate)
    for group in patch.groups:
        runs.extend(group.runs)
    for run in runs:
        offset = run.address - DATA_BASE
        memory[offset : offset + len(run.old)] = run.old
    return bytes(memory)


OUTCOME_FIELDS = (
    "magic", "version", "size", "state", "group_count", "failure",
    "failed_group", "run_address", "trigger_site", "offset", "expected",
    "found", "length",
)
OUTCOME_GROUP_STATE = boot_format.OUTCOME_OFFSET + 4 * len(OUTCOME_FIELDS)


def outcome(image, prefix):
    """The resident outcome record from a driver output image."""
    resident = image[prefix + DATA_SIZE:]
    fields = struct.unpack_from("<%dI" % len(OUTCOME_FIELDS), resident,
                                boot_format.OUTCOME_OFFSET)
    record = dict(zip(OUTCOME_FIELDS, fields))
    record["group_state"] = list(
        resident[OUTCOME_GROUP_STATE:
                 OUTCOME_GROUP_STATE + boot_format.OUTCOME_GROUPS])
    return record


def compile_driver():
    BUILD.mkdir(parents=True, exist_ok=True)
    executable = BUILD / "boot-patch-host"
    subprocess.run(
        [
            os.environ.get("CC") or shutil.which("cc"),
            "-std=c99",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-O2",
            "-fsanitize=undefined",
            "-fno-sanitize-recover=all",
            "-DFM_BOOT_PATCH_HOST",
            "-I",
            str(COMPONENT / "include"),
            "-I",
            str(COMPONENT.parent / "caches/include"),
            "-I",
            str(COMPONENT.parent / "boot-patch-format/include"),
            "-I",
            str(COMPONENT.parent / "restart/include"),
            "-I",
            str(COMPONENT.parent / "boot-handoff/include"),
            "-I",
            str(WORD / "include"),
            str(COMPONENT.parent / "boot-patch-format/format.c"),
            str(COMPONENT / "camera/boot_patch.c"),
            str(COMPONENT / "camera/resident.c"),
            str(COMPONENT.parent / "caches/exr2/boot/cache_arm32.c"),
            str(WORD / "word_access.c"),
            str(COMPONENT / "tests/host.c"),
            "-o",
            str(executable),
        ],
        check=True,
    )
    return executable


class BootPatchTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.executable = compile_driver()

    def setUp(self):
        self.directory = tempfile.TemporaryDirectory(prefix="boot-patch-")
        self.path = Path(self.directory.name)

    def tearDown(self):
        self.directory.cleanup()

    def files(self, patch, memory=None):
        patch_path = self.path / "patch.bin"
        memory_path = self.path / "memory.bin"
        output_path = self.path / "output.bin"
        patch_path.write_bytes(boot_format.encode(patch))
        memory_path.write_bytes(memory if memory is not None else memory_image(patch))
        return patch_path, memory_path, output_path

    def run_driver(self, *arguments):
        result = subprocess.run(
            [str(self.executable), *[str(argument) for argument in arguments]],
            text=True,
            capture_output=True,
        )
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        return result.stdout.strip()

    def output(self, path):
        data = path.read_bytes()
        return data

    def test_host_layout_matches_the_writer(self):
        header, offset, size, groups = (
            int(value) for value in self.run_driver("layout").split()[1:]
        )
        self.assertEqual(header, boot_format.RESIDENT_HEADER_SIZE)
        self.assertEqual(offset, boot_format.OUTCOME_OFFSET)
        self.assertEqual(size, boot_format.OUTCOME_SIZE)
        self.assertEqual(groups, boot_format.OUTCOME_GROUPS)

    def test_writer_layout_and_crc(self):
        patch = sample_patch()
        first = boot_format.encode(patch)
        self.assertEqual(first, boot_format.encode(patch))
        self.assertEqual(first[:8], b"FMBPATCH")
        self.assertEqual(struct.unpack_from("<H", first, 0x08)[0], 2)
        self.assertEqual(struct.unpack_from("<I", first, 0x0C)[0], 128)
        self.assertEqual(struct.unpack_from("<I", first, 0x10)[0], len(first))
        self.assertEqual(struct.unpack_from("<I", first, 0x14)[0], zlib.crc32(first[128:]))
        self.assertEqual(struct.unpack_from("<I", first, 0x14)[0], boot_format.crc32(first[128:]))
        self.assertEqual(struct.unpack_from("<H", first, 0x18)[0], 1)
        self.assertEqual(first[0x1C:0x34], b"x70-110" + b"\0" * 17)
        self.assertEqual(first[0x58:0x80], b"\0" * 40)
        for offset in (0x34, 0x3C, 0x44, 0x50):
            self.assertEqual(struct.unpack_from("<I", first, offset)[0] % 4, 0)
        self.assertEqual(boot_format.reseal(first), first)

    def test_writer_refuses_inconsistent_runs(self):
        patch = sample_patch()
        with self.assertRaises(ValueError):
            boot_format.encode(
                boot_format.Patch(
                    patch.firmware_id,
                    (),
                    (boot_format.Run(0, b"a", b"bc"),),
                    (),
                    RESIDENT_BASE,
                    b"\0\0\0\0",
                )
            )
        with self.assertRaises(ValueError):
            boot_format.encode(
                boot_format.Patch("x" * 24, (), (), (), RESIDENT_BASE, b"\0\0\0\0")
            )
        with self.assertRaises(ValueError):
            boot_format.encode(
                boot_format.Patch(
                    "x70-110", (), (), (), RESIDENT_BASE, b"\0\0\0\0", 0x22
                )
            )

    def test_install_copies_resident_and_applies_immediate_runs(self):
        patch = sample_patch()
        patch_path, memory_path, output_path = self.files(patch)
        self.assertEqual(
            self.run_driver("install", patch_path, memory_path, output_path), "OK"
        )
        image = self.output(output_path)
        data = image[:DATA_SIZE]
        resident = image[DATA_SIZE:]
        self.assertEqual(data[IMMEDIATE_DATA - DATA_BASE : IMMEDIATE_DATA - DATA_BASE + 4], b"wxyz")
        self.assertEqual(
            data[IMMEDIATE_CODE - DATA_BASE : IMMEDIATE_CODE - DATA_BASE + 8],
            b"\x55" * 8,
        )
        self.assertEqual(
            data[CHECK_ADDRESS - DATA_BASE : CHECK_ADDRESS - DATA_BASE + 4],
            b"\x11\x22\x33\x44",
        )
        self.assertEqual(data[GROUP0_DATA - DATA_BASE : GROUP0_DATA - DATA_BASE + 4], b"old0")
        encoded = patch_path.read_bytes()
        resident_offset = struct.unpack_from("<I", encoded, 0x44)[0]
        resident_size = struct.unpack_from("<I", encoded, 0x48)[0]
        self.assertEqual(resident[:resident_size], encoded[resident_offset : resident_offset + resident_size])
        self.assertEqual(resident[0x1C:0x20], b"\0" * 4)

    def test_zero_fill_preserves_unaligned_run_neighbors(self):
        patch = sample_patch()
        size = 37
        address = DATA_BASE + 0x601
        zero_run = boot_format.Run(address, bytes(size), bytes(size), unchecked=True)
        patch = dataclasses.replace(patch, immediate=(*patch.immediate, zero_run))
        memory = bytearray(memory_image(patch))
        start = address - DATA_BASE
        memory[start - 1:start + size + 1] = b"\xa5" * (size + 2)
        patch_path, memory_path, output_path = self.files(patch, memory)
        self.assertEqual(self.run_driver("install", patch_path, memory_path, output_path), "OK")
        self.assertEqual(self.output(output_path)[start - 1:start + size + 1],
                         b"\xa5" + bytes(size) + b"\xa5")

    def test_checks_refuse_a_changed_word_or_unmapped_ram(self):
        patch = sample_patch()
        patch_path, memory_path, _ = self.files(patch)
        self.assertEqual(self.run_driver("verify", patch_path, memory_path), "VERIFY OK")
        memory = bytearray(memory_image(patch))
        memory[CHECK_ADDRESS - DATA_BASE] ^= 1
        memory_path.write_bytes(memory)
        self.assertEqual(self.run_driver("verify", patch_path, memory_path), "VERIFY CHECK")

        encoded = bytearray(boot_format.encode(patch))
        check_offset = struct.unpack_from("<I", encoded, 0x34)[0]
        struct.pack_into("<I", encoded, check_offset, 0x20000000)
        patch_path.write_bytes(boot_format.reseal(encoded))
        memory_path.write_bytes(memory_image(patch))
        self.assertEqual(self.run_driver("verify", patch_path, memory_path), "VERIFY MEMORY")

    def test_install_writes_nothing_when_a_check_fails(self):
        patch = sample_patch()
        memory = bytearray(memory_image(patch))
        memory[CHECK_ADDRESS - DATA_BASE] ^= 1
        patch_path, memory_path, output_path = self.files(patch, bytes(memory))
        self.assertEqual(
            self.run_driver("install", patch_path, memory_path, output_path), "CHECK"
        )
        image = self.output(output_path)
        self.assertEqual(image[:DATA_SIZE], bytes(memory))
        self.assertEqual(image[DATA_SIZE:], b"\0" * RESIDENT_SIZE)

    def test_parse_refusals(self):
        patch = sample_patch()
        encoded = boot_format.encode(patch)
        resident_offset = struct.unpack_from("<I", encoded, 0x44)[0]
        run_offset, run_count = struct.unpack_from("<II", encoded, resident_offset + 0x0C)
        cases = []

        changed = bytearray(encoded)
        changed[0] ^= 0xFF
        cases.append(("MAGIC", changed, False))

        changed = bytearray(encoded)
        struct.pack_into("<H", changed, 0x08, 1)
        cases.append(("VERSION", changed, False))

        changed = bytearray(encoded)
        changed[0x14] ^= 1
        cases.append(("CRC", changed, False))

        changed = bytearray(encoded)
        struct.pack_into("<I", changed, 0x10, len(encoded) + 1)
        cases.append(("SIZE", changed, False))

        changed = bytearray(encoded)
        struct.pack_into("<I", changed, 0x0C, 129)
        cases.append(("SIZE", changed, False))

        changed = bytearray(encoded)
        changed[0x1C:0x1C + 7] = b"x70-111"
        cases.append(("FIRMWARE", changed, False))

        changed = bytearray(encoded)
        struct.pack_into("<H", changed, 0x18, 2)
        cases.append(("ISA", changed, False))

        changed = bytearray(encoded)
        struct.pack_into("<H", changed, 0x1A, 2)
        cases.append(("FLAGS", changed, False))

        changed = bytearray(encoded)
        changed[0x64] = 1
        cases.append(("FLAGS", changed, False))

        changed = bytearray(encoded)
        struct.pack_into("<I", changed, 0x3C, 0x2000)
        cases.append(("TABLE", changed, True))

        changed = bytearray(encoded)
        changed[resident_offset] ^= 1
        cases.append(("RESIDENT", changed, True))

        changed = bytearray(encoded)
        changed[resident_offset + 0x1C] = 1
        cases.append(("RESIDENT", changed, True))

        changed = bytearray(encoded)
        changed[resident_offset + run_offset + run_count * 20] = 1
        cases.append(("RESIDENT", changed, True))

        changed = bytearray(encoded)
        changed[resident_offset + run_offset + 16] = 8  # zero-fill is immediate only
        cases.append(("RESIDENT", changed, True))

        changed = bytearray(encoded)
        struct.pack_into("<I", changed, resident_offset + run_offset + 8, 0xFFFFFFFF)
        cases.append(("RESIDENT", changed, True))

        for expected, changed, reseal in cases:
            with self.subTest(expected=expected):
                data = bytes(changed)
                if reseal:
                    data = boot_format.reseal(data)
                path = self.path / "refused.bin"
                path.write_bytes(data)
                self.assertEqual(self.run_driver("parse", path), f"PARSE {expected}")

    def test_crc_fed_in_parts_while_reading(self):
        encoded = boot_format.encode(sample_patch())
        changed = bytearray(encoded)
        changed[-1] ^= 1
        good = self.path / "fed.bin"
        good.write_bytes(encoded)
        bad = self.path / "fed-bad.bin"
        bad.write_bytes(bytes(changed))
        for part in (7, 100, 4096):
            with self.subTest(part=part):
                self.assertEqual(self.run_driver("parse-fed", good, part), "PARSE OK")
                self.assertEqual(self.run_driver("parse-fed", bad, part), "PARSE CRC")

    def test_minor_version_accepts_reserved_space_and_ignorable_flags(self):
        encoded = bytearray(boot_format.encode(sample_patch()))
        struct.pack_into("<H", encoded, 0x0A, 1)
        struct.pack_into("<H", encoded, 0x1A, 2)
        encoded[0x6C] = 1
        path = self.path / "minor.bin"
        path.write_bytes(bytes(encoded))
        self.assertEqual(self.run_driver("parse", path), "PARSE OK")

    def test_packed_resident_decodes_over_its_staged_file(self):
        blob = b"".join(struct.pack("<I", 0xE1A00000 | (index % 7)) for index in range(6000))
        blob += bytes(20000) + blob[:8000]
        patch = dataclasses.replace(sample_patch(), pack_resident=True, groups=(
            boot_format.Group((boot_format.Run(GROUP0_DATA, bytes(len(blob)), blob,
                                               unchecked=True),), 0x1D1D84),))
        encoded = boot_format.encode(patch)
        resident = boot_format.resident_image(encoded)
        self.assertLess(len(encoded), len(resident) // 2)
        patch_path, memory_path, output_path = self.files(patch, memory_image(sample_patch()))
        # Staged at the top, the part decodes in place; staged at the resident
        # address itself, the output would overtake the literals it reads.
        self.assertEqual(self.run_driver("install-staged", patch_path, memory_path,
                                         output_path, "top"), "OK")
        image = self.output(output_path)
        self.assertEqual(image[DATA_SIZE:DATA_SIZE + len(resident)], resident)
        self.assertEqual(self.run_driver("install-staged", patch_path, memory_path,
                                         output_path, "0"), "RESIDENT")

    def test_packed_resident_refusals(self):
        blob = bytes(range(256)) * 16 + bytes(8192)
        encoded = boot_format.encode(dataclasses.replace(sample_patch(), pack_resident=True, groups=(
            boot_format.Group((boot_format.Run(GROUP0_DATA, bytes(len(blob)), blob,
                                               unchecked=True),), 0x1D1D84),)))
        resident_offset = struct.unpack_from("<I", encoded, 0x44)[0]
        stored, literals = struct.unpack_from("<II", encoded, 0x64)
        cases = {}
        changed = bytearray(encoded)
        struct.pack_into("<I", changed, 0x68, stored)
        cases["literals past the stored part"] = (changed, "PARSE RESIDENT")
        changed = bytearray(encoded)
        struct.pack_into("<I", changed, 0x68, literals + 4)
        cases["literals into the control stream"] = (changed, "RESIDENT")
        changed = bytearray(encoded)
        struct.pack_into("<I", changed, 0x64, len(encoded))
        cases["stored past the file"] = (changed, "PARSE RESIDENT")
        changed = bytearray(encoded)
        changed[resident_offset + stored - 2] ^= 0xF0
        cases["control stream"] = (changed, "RESIDENT")
        changed = bytearray(encoded)
        struct.pack_into("<I", changed, 0x48, struct.unpack_from("<I", encoded, 0x48)[0] + 4)
        cases["decoded size"] = (changed, "RESIDENT")
        memory = self.path / "memory.bin"
        memory.write_bytes(memory_image(sample_patch()))
        for name, (data, expected) in cases.items():
            with self.subTest(name):
                path = self.path / "packed.bin"
                path.write_bytes(boot_format.reseal(bytes(data)))
                self.assertEqual(self.run_driver("install", path, memory, self.path / "out.bin"),
                                 expected)

    def test_boot_files_lie_above_the_resident_part(self):
        files = struct.pack("<4I", 0x46424D46, 0, 16, 0)
        top = RESIDENT_BASE + RESIDENT_SIZE - 16
        encoded = boot_format.encode(dataclasses.replace(
            sample_patch(), boot_files=files, boot_files_address=top))
        offset, size, address = struct.unpack_from("<3I", encoded, 0x58)
        self.assertEqual((encoded[offset:offset + size], address), (files, top))
        cases = {"above": (encoded, "OK"), "reserved": (bytearray(encoded), "FLAGS"),
                 "inside": (bytearray(encoded), "TABLE"), "beyond": (bytearray(encoded), "TABLE")}
        cases["reserved"][0][0x64] = 1
        struct.pack_into("<I", cases["inside"][0], 0x60, RESIDENT_BASE + 0x40)
        struct.pack_into("<I", cases["beyond"][0], 0x5C, size + 4)
        for name, (data, expected) in cases.items():
            with self.subTest(name):
                path = self.path / f"files-{name}.bin"
                path.write_bytes(bytes(data))
                self.assertEqual(self.run_driver("parse", path), f"PARSE {expected}")

    def test_resident_group_order_and_repeat(self):
        patch = sample_patch()
        patch_path, memory_path, output_path = self.files(patch)
        self.assertEqual(
            self.run_driver("groups", patch_path, memory_path, output_path, "0", "1"),
            "RET OK OK",
        )
        image = self.output(output_path)
        self.assertEqual(struct.unpack_from("<2i", image, 0), (0, 0))
        data = image[8 : 8 + DATA_SIZE]
        resident = image[8 + DATA_SIZE :]
        record = outcome(image, 8)
        self.assertEqual(record["magic"], boot_format.OUTCOME_MAGIC)
        self.assertEqual(record["version"], boot_format.OUTCOME_VERSION)
        self.assertEqual(record["size"], boot_format.OUTCOME_SIZE)
        self.assertEqual(record["state"], 2)
        self.assertEqual(record["group_count"], 2)
        self.assertEqual(record["failure"], boot_format.FAILURE_NONE)
        self.assertEqual(record["group_state"][:2],
                         [boot_format.GROUP_APPLIED, boot_format.GROUP_APPLIED])
        self.assertEqual(record["group_state"][2:],
                         [boot_format.GROUP_PENDING] * (boot_format.OUTCOME_GROUPS - 2))
        self.assertEqual(data[GROUP0_DATA - DATA_BASE : GROUP0_DATA - DATA_BASE + 4], b"NEW0")
        self.assertEqual(data[GROUP0_CODE - DATA_BASE : GROUP0_CODE - DATA_BASE + 4], b"NEW1")
        self.assertEqual(data[GROUP1_DATA - DATA_BASE : GROUP1_DATA - DATA_BASE + 4], b"NEW2")
        self.assertEqual(data[IMMEDIATE_DATA - DATA_BASE : IMMEDIATE_DATA - DATA_BASE + 4], b"ABCD")
        self.assertEqual(struct.unpack_from("<I", resident, 0x1C)[0], 2)

        self.assertEqual(
            self.run_driver("groups", patch_path, memory_path, output_path, "0", "0"),
            "RET OK SKIPPED",
        )
        image = self.output(output_path)
        self.assertEqual(struct.unpack_from("<2i", image, 0), (0, 1))
        self.assertEqual(struct.unpack_from("<I", image, 8 + DATA_SIZE + 0x1C)[0], 1)

        self.assertEqual(
            self.run_driver("groups", patch_path, memory_path, output_path, "1", "0", "1"),
            "RET SKIPPED OK OK",
        )
        image = self.output(output_path)
        self.assertEqual(struct.unpack_from("<3i", image, 0), (1, 0, 0))
        self.assertEqual(struct.unpack_from("<I", image, 12 + DATA_SIZE + 0x1C)[0], 2)

    def test_range_applies_each_run_once_and_waits_for_the_group(self):
        patch = sample_patch()
        patch_path, memory_path, output_path = self.files(patch)
        first = f"0:{GROUP0_CODE:#x}:4"
        second = f"0:{GROUP0_DATA:#x}:4"
        self.assertEqual(self.run_driver("groups", patch_path, memory_path, output_path,
                                        first, first, "1", second, "1"),
                         "RET OK OK SKIPPED OK OK")
        image = self.output(output_path)
        data = image[20:20 + DATA_SIZE]
        resident = image[20 + DATA_SIZE:]
        self.assertEqual(data[GROUP0_DATA-DATA_BASE:GROUP0_DATA-DATA_BASE+4], b"NEW0")
        self.assertEqual(data[GROUP0_CODE-DATA_BASE:GROUP0_CODE-DATA_BASE+4], b"NEW1")
        self.assertEqual(data[GROUP1_DATA-DATA_BASE:GROUP1_DATA-DATA_BASE+4], b"NEW2")
        self.assertEqual(struct.unpack_from("<I", resident, 0x1c)[0], 2)
        run_offset, count = struct.unpack_from("<II", resident, 0x0c)
        self.assertEqual(resident[run_offset + 20 * count], 7)

    def test_bitmap_tracks_runs_across_bytes(self):
        runs = tuple(boot_format.Run(DATA_BASE + 0x400 + i * 4, b"old!", b"new!")
                     for i in range(10))
        patch = boot_format.Patch("x70-110", (), (), (boot_format.Group(runs, 0x1000),),
                                  RESIDENT_BASE, b"\0\0\0\0")
        patch_path, memory_path, output_path = self.files(patch)
        self.assertEqual(self.run_driver("groups", patch_path, memory_path, output_path,
            f"0:{DATA_BASE+0x420:#x}:8", f"0:{DATA_BASE+0x400:#x}:32"), "RET OK OK")
        image = self.output(output_path)
        resident = image[8+DATA_SIZE:]
        run_offset, count = struct.unpack_from("<II", resident, 0x0c)
        bitmap = run_offset + 20 * count
        self.assertEqual(resident[bitmap:bitmap+2], b"\xff\x03")
        self.assertEqual(struct.unpack_from("<I", resident, 0x1c)[0], 1)

    def test_long_runs_check_and_copy_at_every_alignment(self):
        """Whole words where RAM and blob bytes align, bytes around them."""
        new = bytes(range(1, 72))
        runs = tuple(boot_format.Run(DATA_BASE + 0x400 + 0x80 * shift + shift, bytes(len(new)), new)
                     for shift in range(4))
        runs += tuple(boot_format.Run(DATA_BASE + 0x600 + 0x80 * shift + shift, bytes(len(new)), new[::-1],
                                      unchecked=True) for shift in range(4))
        patch = boot_format.Patch("x70-110", (), (), (boot_format.Group(runs, 0x1000),),
                                  RESIDENT_BASE, b"\0\0\0\0")
        memory = bytearray(memory_image(patch))
        for run in runs[4:]:
            memory[run.address - DATA_BASE:run.address - DATA_BASE + len(new)] = b"\xa5" * len(new)
        patch_path, memory_path, output_path = self.files(patch, bytes(memory))
        self.assertEqual(self.run_driver("groups", patch_path, memory_path, output_path, "0"),
                         "RET OK")
        data = self.output(output_path)[4:4 + DATA_SIZE]
        for run in runs:
            offset = run.address - DATA_BASE
            self.assertEqual(data[offset:offset + len(run.new)], run.new, hex(run.address))
            self.assertEqual(data[offset - 1], 0, hex(run.address))
            self.assertEqual(data[offset + len(run.new)], 0, hex(run.address))

        for shift, byte in ((0, 37), (1, 70), (2, 0), (3, 33)):
            changed = bytearray(memory)
            changed[runs[shift].address - DATA_BASE + byte] = 0x5a
            patch_path, memory_path, output_path = self.files(patch, bytes(changed))
            self.assertEqual(self.run_driver("groups", patch_path, memory_path, output_path,
                                             "0"), "RET RESTART")
            record = outcome(self.output(output_path), 4)
            self.assertEqual((record["failure"], record["run_address"], record["offset"]),
                             (boot_format.FAILURE_CHECK, runs[shift].address, byte))

    def test_partial_and_wrapping_ranges_do_not_apply_runs(self):
        patch = sample_patch()
        patch_path, memory_path, output_path = self.files(patch)
        self.assertEqual(self.run_driver("groups", patch_path, memory_path, output_path,
            f"0:{GROUP0_DATA:#x}:3", "0:0xfffffffe:16"), "RET OK OK")
        image = self.output(output_path)
        self.assertEqual(image[8 + GROUP0_DATA-DATA_BASE:8 + GROUP0_DATA-DATA_BASE+4], b"old0")
        self.assertEqual(struct.unpack_from("<I", image, 8 + DATA_SIZE + 0x1c)[0], 0)

    def test_later_range_mismatch_preserves_prior_applied_run_and_poisons_state(self):
        patch = sample_patch()
        memory = bytearray(memory_image(patch))
        memory[GROUP0_CODE-DATA_BASE] ^= 1
        patch_path, memory_path, output_path = self.files(patch, bytes(memory))
        self.assertEqual(self.run_driver("groups", patch_path, memory_path, output_path,
            f"0:{GROUP0_DATA:#x}:4", f"0:{GROUP0_CODE:#x}:4", "1"),
            "RET OK RESTART")
        image = self.output(output_path)
        data, resident = image[12:12+DATA_SIZE], image[12+DATA_SIZE:]
        self.assertEqual(data[GROUP0_DATA-DATA_BASE:GROUP0_DATA-DATA_BASE+4], b"NEW0")
        self.assertEqual(struct.unpack_from("<I", resident, 0x1c)[0], 0xffffffff)

    def test_failed_group_writes_nothing_and_restarts_before_later_groups(self):
        patch = sample_patch()
        memory = bytearray(memory_image(patch))
        memory[GROUP0_DATA - DATA_BASE] ^= 1
        patch_path, memory_path, output_path = self.files(patch, bytes(memory))
        self.assertEqual(
            self.run_driver("groups", patch_path, memory_path, output_path, "0", "1"),
            "RET RESTART",
        )
        image = self.output(output_path)
        data = image[8 : 8 + DATA_SIZE]
        resident = image[8 + DATA_SIZE :]
        self.assertEqual(data[GROUP0_DATA - DATA_BASE : GROUP0_DATA - DATA_BASE + 4], memory[GROUP0_DATA - DATA_BASE : GROUP0_DATA - DATA_BASE + 4])
        self.assertEqual(data[GROUP0_CODE - DATA_BASE : GROUP0_CODE - DATA_BASE + 4], b"old1")
        self.assertEqual(data[GROUP1_DATA - DATA_BASE : GROUP1_DATA - DATA_BASE + 4], b"old2")
        self.assertEqual(struct.unpack_from("<I", resident, 0x1C)[0], 0xFFFFFFFF)
        record = outcome(image, 8)
        self.assertEqual(record["state"], 0xFFFFFFFF)
        self.assertEqual(record["failure"], boot_format.FAILURE_CHECK)
        self.assertEqual(record["failed_group"], 0)
        self.assertEqual(record["run_address"], GROUP0_DATA)
        self.assertEqual(record["trigger_site"], 0x1D1D84)
        self.assertEqual(record["offset"], 0)
        self.assertEqual(record["length"], 4)
        self.assertEqual(record["expected"], int.from_bytes(b"old0", "little"))
        self.assertEqual(
            record["found"],
            int.from_bytes(memory[GROUP0_DATA - DATA_BASE : GROUP0_DATA - DATA_BASE + 4],
                           "little"),
        )
        self.assertEqual(record["group_state"][:2],
                         [boot_format.GROUP_FAILED, boot_format.GROUP_PENDING])
        self.assertEqual(record["group_state"][2:],
                         [boot_format.GROUP_PENDING] * (boot_format.OUTCOME_GROUPS - 2))


if __name__ == "__main__":
    unittest.main()
