"""Boot the patched X70 NAND through stage 2 and confirm at REC."""
import json
from pathlib import Path
import struct
import subprocess
import unittest
import pytest

from decomp.mods.lib.tests import modtest
from decomp.tools import mod
from fujimod.emulator.board import Board
from tools import firmware_registry as registry
from tools import firmware_update, sd_boot_v2_stage1_internal_flash


MOD = modtest.MODS / "sd-boot-v2-runtime"
OUT = MOD / "out/tests/emulator"
CARD_OPTIONS = dict(sectors=16777216, max_dirty_sectors=1 << 20,
                    partition_start=8192, sectors_per_cluster=64, label="CAMERA")
RECORD_BASE = 0x1d01ff00
RECORD_SIZE = 44
BOOTLOADER_BASE = 0x400
STAGE1_BLOCK = 0x40000
STAGE3_MARKER = 0x1d03ff00
STAGE3_MARKER_VALUE = 0x5a17c0de
STORE_PATH = "FUJIMOD/SYSTEM/STORE/AAAAAAAA.AAA"
STATE_PATH = "FUJIMOD/SYSTEM/X70-110/STATE.JSN"
MANIFEST_PATH = "FUJIMOD/SYSTEM/X70-110/A.JSN"


def build_stage3_outcome(output, *, state, groups):
    """Stage 3 that leaves a resident boot-patch outcome record behind.

    ``state`` groups applied out of ``groups``; the runtime mod confirms the
    release only when ``state`` reaches ``groups``."""
    output.mkdir(parents=True, exist_ok=True)
    source = Path(__file__).resolve().parent / "stage3_outcome.c"
    obj, elf, binary = (output / "stage3_outcome.o", output / "stage3_outcome.elf",
                        output / "stage3_outcome.bin")
    subprocess.run([str(mod.build.CC), "-std=gnu99", "-marm", "-mcpu=cortex-r4",
                    "-mfloat-abi=soft", "-Os", "-ffreestanding", "-fno-builtin",
                    "-fno-common", "-fno-stack-protector", "-fno-unwind-tables",
                    "-fno-asynchronous-unwind-tables", "-mlong-calls",
                    f"-DFM_TEST_OUTCOME_STATE={state}",
                    f"-DFM_TEST_OUTCOME_GROUPS={groups}",
                    "-c", str(source), "-o", str(obj)], check=True, capture_output=True)
    subprocess.run([str(mod.build.LD), "-Ttext", hex(0x1d020000),
                    "--entry=stage3_outcome_entry", "-o", str(elf), str(obj)],
                   check=True, capture_output=True)
    subprocess.run([str(mod.build.OBJCOPY), "-O", "binary", str(elf), str(binary)],
                   check=True, capture_output=True)
    return binary.read_bytes()


def build_nand_bootloader(config_words, firmware_id, output):
    """Relink the bootloader at 0x400 so the preload loader keeps 0x100."""
    output.mkdir(parents=True, exist_ok=True)
    source = registry.ROOT / "firmware/exr-processor/sd-boot-v2-stage1-internal-flash"
    for name in ("sd_boot_v2_stage1_internal_flash.c", "entry.S"):
        subprocess.run([str(mod.build.CC), "-std=gnu99", "-marm", "-mcpu=cortex-r4",
                        "-mfloat-abi=soft", "-Os", "-ffreestanding", "-fno-builtin",
                        "-fno-common", "-fno-stack-protector", "-fno-unwind-tables",
                        "-fno-asynchronous-unwind-tables", "-mlong-calls",
                        "-I", str(registry.ROOT / "decomp/mods/lib/sd-boot-v2-stage2-record/include"),
                        "-I", str(registry.ROOT / "decomp/mods/lib/sd-boot-v2-stage2-record/exr2/include"), "-c",
                        str(source / name), "-o", str(output / (name + ".o"))],
                       check=True, capture_output=True)
    (output / "loader.ld").write_text(f"""ENTRY(exr2_nand_entry)
SECTIONS {{
 .loader {BOOTLOADER_BASE:#x} : {{
  KEEP(*(.start))
  *(.text .text.*) *(.rodata .rodata.*) *(.data .data.*)
  . = ALIGN(4); exr2_nand_firmware_id = .;
  LONG(0); LONG(0); LONG(0); LONG(0);
  . = ALIGN(4); sd_boot_v2_autostart_config = .;
  LONG(0); LONG(0); LONG(0); LONG(0); LONG(0); LONG(0);
  LONG(0); LONG(0); LONG(0); LONG(0); LONG(0); LONG(0);
  . = ALIGN(4); exr2_nand_save = .;
  LONG(0); LONG(0);
  . = ALIGN(4);
 }}
 /DISCARD/ : {{ *(.comment) *(.note*) *(.ARM.attributes) *(.ARM.exidx*) *(.ARM.extab*) }}
}}
ASSERT(SIZEOF(.loader) <= 0xc00, "relocated bootloader exceeds stage-1 code space")
""")
    subprocess.run([str(mod.build.LD), "-T", "loader.ld", "--no-undefined",
                    "-o", "loader.elf", "entry.S.o", "sd_boot_v2_stage1_internal_flash.c.o"],
                   cwd=output, check=True, capture_output=True)
    elf = mod.read_elf((output / "loader.elf").read_bytes())
    image = bytearray(elf["sections"][".loader"]["data"])
    config = elf["symbols"]["sd_boot_v2_autostart_config"]["value"] - BOOTLOADER_BASE
    if config + 4 * len(config_words) > len(image):
        raise AssertionError("bootloader config lies outside its image")
    struct.pack_into(f"<{len(config_words)}I", image, config, *config_words)
    identity = elf["symbols"]["exr2_nand_firmware_id"]["value"] - BOOTLOADER_BASE
    if identity + len(firmware_id) + 1 > len(image):
        raise AssertionError("bootloader firmware id lies outside its image")
    image[identity:identity + len(firmware_id) + 1] = firmware_id.encode("ascii") + b"\0"
    return bytes(image)


def modded_flash(dat, bootloader):
    """Install the NAND bootloader above the image's flash preload loader.

    Block 2 of the stage-1 image holds the reset literal at 0x20 and the code
    space at 0x100. The mod image keeps its 260-byte preload loader at
    0x100, so this fixture relinks the bootloader at 0x400, points the
    literal at it, and leaves the preload loader in place."""
    inverted = registry.invert(dat)
    flash = bytearray(inverted[0x25c:])
    struct.pack_into("<I", flash, STAGE1_BLOCK + 0x20, BOOTLOADER_BASE)
    start = STAGE1_BLOCK + BOOTLOADER_BASE
    flash[start:start + len(bootloader)] = bootloader
    return bytes(flash)


def manifest(gen=1):
    return json.dumps({"gen": gen, "version": "0.1.0",
                       "fs": {"/boot/fujimod.bin": "A" * 64}}).encode()


def state_text(attempts=0):
    return json.dumps({
        "a": {"gen": 1, "attempts": attempts, "confirmed": False},
        "b": {"gen": -1, "attempts": 0, "confirmed": False},
        "stage2": {"attempts": 0, "confirmed": False},
    }).encode()


def card_files(stage2, stage3, new=None):
    files = {
        "FM_EXR2.BIN": stage2,
        STORE_PATH: stage3,
        MANIFEST_PATH: manifest(),
        STATE_PATH: state_text(),
    }
    if new is not None:
        files["FM_EXR2.NEW"] = new
    return files


def new_board(flash, *, card=None, medium=None):
    entry = registry.load("x70-110")
    board = Board.from_inputs(
        configuration_id=entry["configuration_id"],
        overlays=("x70-110-browser-camera",),
        update=registry.source_path(entry), boot_rom=registry.boot_rom_path(entry),
        camera=registry.ROOT / "fujimod/catalog/bodies/x70/cameras/reference",
        clock_seconds_2000=845000000,
        # The boot ROM's SD card routines execute Thumb instructions.
        cpu_backend="unicorn")
    nand = board.native.nand_medium("nand")
    board.native.nand_retain("nand", nand.with_inputs([(0, flash)], []))
    if medium is not None:
        board.native.card_retain("sd", medium, True, False)
    elif card is not None:
        board.native.card_format("sd", json.dumps(CARD_OPTIONS), card)
    else:
        board.native.card_contacts("sd", False, False)
    return board


def boot_and_confirm(board):
    report = board.boot_to_rec()
    state = None
    for _ in range(100):
        board.run(2_000_000)
        try:
            state = json.loads(board.native.card_read("sd", "/" + STATE_PATH))
        except Exception:               # the camera may be writing the card
            continue
        if state["a"]["confirmed"]:
            break
    return report, state


def read_record(board):
    data = board.read_physical(RECORD_BASE, RECORD_SIZE)
    magic, version, size, gen, slot, chained = struct.unpack_from("<6I", data, 0)
    check = struct.unpack_from("<I", data, 40)[0]
    value = 2166136261
    for word in struct.unpack_from("<6I", data, 0):
        value = ((value ^ word) * 16777619) & 0xffffffff
    for byte in data[24:40]:
        value = ((value ^ byte) * 16777619) & 0xffffffff
    return dict(magic=magic, version=version, size=size, gen=gen, slot=slot,
                chained=chained, firmware=data[24:40].split(b"\0", 1)[0],
                check=check, expected=value)


class Confirmation(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.mods = modtest.shared("x70-release")
        dat, _ = firmware_update.build("x70-110", cls.mods)
        patch = OUT / "patch"
        patch.mkdir(parents=True, exist_ok=True)
        receipt = sd_boot_v2_stage1_internal_flash.build("x70-110", patch)
        bootloader = build_nand_bootloader(receipt["bootloader"]["config_words"],
                                           receipt["bootloader"]["firmware_id"],
                                           OUT / "loader")
        cls.flash = modded_flash(dat, bootloader)
        from tools.sd_v2_build import STAGE2_IMAGE
        cls.stage2 = STAGE2_IMAGE.read_bytes()
        cls.stage3 = build_stage3_outcome(OUT / "stage3", state=2, groups=2)
        cls.stage3_incomplete = build_stage3_outcome(
            OUT / "stage3-incomplete", state=1, groups=2)

    def test_an_incomplete_patch_restarts_without_confirming(self):
        """The runtime confirms a release only when its patch applied fully.

        A record that reports fewer applied groups than the patch declares
        means the release booted unpatched: the runtime records the failure
        and restarts the camera instead of confirming."""
        board = new_board(self.flash,
                          card=card_files(self.stage2, self.stage3_incomplete))
        try:
            report = board.boot_to_rec()
            self.assertIsNone(report["failure"])
            state = None
            watched = False
            for _ in range(1000):
                stopped_on_spi = board.run(2_000_000, device_watches=["serial_spi1"])
                watched = watched or stopped_on_spi
                try:
                    state = json.loads(board.native.card_read("sd", "/" + STATE_PATH))
                except Exception:  # The camera may be replacing the state file.
                    if stopped_on_spi:
                        board.run(100_000)
                    continue
                if watched and state.get("last_boot", {}).get("result") == "patch-incomplete":
                    break
                if board.failure:
                    break
                if stopped_on_spi:
                    board.run(100_000)
        finally:
            board.close()
        self.assertIsNotNone(state)
        self.assertTrue(watched)
        self.assertEqual((state["a"]["attempts"], state["a"]["confirmed"]), (1, False))
        self.assertEqual(state["last_boot"]["result"], "patch-incomplete")
        self.assertIn("patch incomplete: 1 of 2 groups applied", state["last_boot"]["error"])

if __name__ == "__main__":
    unittest.main()
