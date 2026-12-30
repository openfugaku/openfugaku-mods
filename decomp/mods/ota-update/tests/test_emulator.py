"""OTA updates from the shipped release SD image through stock Wi-Fi."""

import ctypes
import json
import re
from pathlib import Path
import shutil
import struct
import unittest

import pytest

HERE = Path(__file__).resolve().parent
MOD = HERE.parent

from decomp.mods.lib.tests import modtest, shared_builds
from fujimod.emulator.board import Board
from emulator.testbed.guest_calls import guest_call
from emulator.testbed.inputs import SCANNER, SCANNER_WORD
from tools.runtime_install.body_facts import X70_110
from tools import firmware_registry as registry
from tools import ota_server
from tools import sd_boot_v2_release
from tools.walkthroughs import boot_ninja
from tools.walkthroughs.inventory import Inventory


FIRMWARE = "x70-110"
BUILD = MOD / "out/tests/emulator"
FIRST_VERSION = "1.0.0"
SECOND_VERSION = "1.2.0"
THIRD_VERSION = "1.3.0"
NTP_SECONDS = ota_server.NTP_SECONDS
RECORD_BASE = 0x1d01ff00
# The boot patch's outcome record in the resident image
# (tools/boot_patch/format.py).
OUTCOME_ADDRESS = 0x1d040000 + 32
OUTCOME_MAGIC = 0x4354554F
A_STATE = "/FUJIMOD/SYSTEM/X70-110/A.JSN"
B_STATE = "/FUJIMOD/SYSTEM/X70-110/B.JSN"
STATE = "/FUJIMOD/SYSTEM/X70-110/STATE.JSN"

FM_SETUP_WIFI_JOINING = 2
FM_SETUP_WIFI_CONNECTED = 3
FM_SETUP_UPDATE_IDLE = 0
FM_SETUP_UPDATE_CHECKING = 1
FM_SETUP_UPDATE_AVAILABLE = 3
FM_SETUP_UPDATE_DOWNLOADING = 4
FM_SETUP_UPDATE_DOWNLOADED = 5
FM_SETUP_UPDATE_FAILED = 6

# The build's extensions, in the order struct FM_ExtensionState holds them.
EXTENSIONS = [name for name, _ in re.findall(r"^\s*(FM_EXTENSION_\w+) = (\d+),",
    (MOD.parent / "lib/extension/include/fm_extension_ids.generated.h").read_text(), re.M)]
FM_EXTENSION_UPDATES = EXTENSIONS.index("FM_EXTENSION_UPDATES")
FM_EXTENSION_LOADED = 2
FM_EXTENSION_FAILED = 4

# The runtime publishes the extension pack path before it confirms slot A
# (sd-boot-v2-runtime/runtime.c, FM_RUNTIME_CONFIRMED).
FM_RUNTIME_CONFIRMED = 8

# One HTTPS range request. `fm_https` asks for half the response buffer at a
# time. The release's stage 3 spans multiple chunks, so a cut can leave
# one completed chunk for the resume case.
DOWNLOAD_CHUNK = ota_server.DOWNLOAD_CHUNK


# The virtual access point's address for the release host.  The card's
# SETTINGS.JSN names it as an IP literal (no DNS question); tests that cover
# the DNS lookup replace it with the host name.
HOST_ADDRESS = ota_server.HOST_ADDRESS
HOST_NAME = ota_server.HOSTNAME
# struct x70_settings_file: eight pointer-sized fields, then io.state,
# io.status, io.handle, io.bytes, io.save_request and io.loads.
SETTINGS_LOADS_OFFSET = 8 * 4 + 5 * 4
PASSPHRASE = ota_server.PASSPHRASE
SSID = ota_server.SSID


class SetupVersion(ctypes.Structure):
    _fields_ = [("version", ctypes.c_char * 128),
                ("commit", ctypes.c_char * 41),
                ("date", ctypes.c_char * 11)]


class SetupNetwork(ctypes.Structure):
    _fields_ = [("ssid", ctypes.c_char * 33),
                ("signal", ctypes.c_int8),
                ("secured", ctypes.c_uint8),
                ("saved", ctypes.c_uint8)]


class SetupFile(ctypes.Structure):
    _fields_ = [("size", ctypes.c_uint32),
                ("done", ctypes.c_uint32),
                ("present", ctypes.c_uint8)]


class SetupError(ctypes.Structure):
    _fields_ = [("failure", ctypes.c_int),
                ("code", ctypes.c_int32),
                ("text", ctypes.c_char * 96)]


class SetupState(ctypes.Structure):
    """Prefix of struct FM_SetupState through backup_error (fm_setup.h)."""
    _fields_ = [
        ("revision", ctypes.c_uint32),
        ("now", ctypes.c_uint32),
        ("build", SetupVersion),
        ("body", ctypes.c_char * 128),
        ("firmware", ctypes.c_char * 128),
        ("mods", ctypes.c_uint32),
        ("mod_count", ctypes.c_uint16),
        ("mods_available", ctypes.c_uint16),
        ("build_days", ctypes.c_uint32),
        ("wifi", ctypes.c_int),
        ("ssid", ctypes.c_char * 33),
        ("networks", SetupNetwork * 12),
        ("network_count", ctypes.c_uint8),
        ("wifi_error", SetupError),
        ("wifi_password_refused", ctypes.c_uint8),
        ("update", ctypes.c_int),
        ("update_error", SetupError),
        ("last_checked", ctypes.c_uint32),
        ("release", SetupVersion),
        ("notes", (ctypes.c_char * 65) * 8),
        ("note_count", ctypes.c_uint8),
        ("files", SetupFile * 32),
        ("file_count", ctypes.c_uint8),
        ("slot", SetupVersion * 2),
        ("active", ctypes.c_int8),
        ("boot", ctypes.c_int),
        ("backup", ctypes.c_int),
        ("backup_name", ctypes.c_char * 13),
        ("backup_done", ctypes.c_uint32),
        ("backup_total", ctypes.c_uint32),
        ("backup_error", SetupError),
    ]


class ExtensionState(ctypes.Structure):
    """struct FM_ExtensionState (fm_extension.h)."""
    _fields_ = [("revision", ctypes.c_uint32),
                ("status", ctypes.c_uint8 * len(EXTENSIONS)),
                ("error", ctypes.c_int8 * len(EXTENSIONS))]


assert ctypes.sizeof(SetupState) == 2736


class GuestBoard:
    """The scanner-context calls modtest expects from the catalog board."""

    def __init__(self, board):
        self.board = board
        self.ram = range(1 << 29)
        self.tick_ratio = (24, 1)
        self.testbed_scanner_stub = None

    def __getattr__(self, name):
        return getattr(self.board, name)

    def record(self, *arguments, **keywords):
        pass


# Release checks hash the complete firmware patch and extension pack on the
# guest, including both checks in the same-session update test. The first test
# also builds three release trees: 470 to 550 s on a machine at load 30.
@pytest.mark.timeout(900)
@pytest.mark.cpu_slots(1)
@pytest.mark.ninja_build(boot_ninja.CardRequest(FIRMWARE, modtest.shared("x70-release")))
class OtaEmulatorTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        shutil.rmtree(BUILD, ignore_errors=True)
        BUILD.mkdir(parents=True)
        cls.entry = registry.load("x70-110")

        cls.image = modtest.shared("x70-release")
        cls.symbols = Inventory(cls.image).symbols
        manifest = modtest.load_manifest(cls.image)
        assert manifest["mode"] == "image"
        assert manifest["build_mode"] == "release"
        assert set(shared_builds._shipped()) <= {mod["name"] for mod in manifest["mods"]}

        # Use the walkthrough's release SD card, including FFBOOT/FFSYS,
        # the real stage 3 and the boot patch containing every shipped mod.
        release_card = boot_ninja.card_files(boot_ninja.CardRequest(FIRMWARE, cls.image))
        first = json.loads(release_card[A_STATE.lstrip("/")])
        stage3_name = sd_boot_v2_release.store_name(first["fs"]["/boot/fujimod.bin"])
        stage3 = release_card[f"FUJIMOD/SYSTEM/STORE/{stage3_name}"]
        cls.stage3_previous = BUILD / "stage3-first.bin"
        cls.stage3_previous.write_bytes(stage3)
        # Distinct, executable stage-3 files keep both updates and the
        # interrupted range download meaningful without a marker program.
        cls.stage3_release = BUILD / "stage3-release.bin"
        cls.stage3_release.write_bytes(stage3.ljust(DOWNLOAD_CHUNK, b"\0") + b"\0")
        cls.stage3_third = BUILD / "stage3-third.bin"
        cls.stage3_third.write_bytes(cls.stage3_release.read_bytes() + b"\0")
        cls.inputs = ota_server.release_inputs(BUILD, addresses=("127.0.0.1", HOST_ADDRESS))
        cls.card_first = BUILD / "card-first"
        for version, directory, card, program in (
            (FIRST_VERSION, "release-first", cls.card_first, cls.stage3_previous),
            (SECOND_VERSION, "release", None, cls.stage3_release),
            (THIRD_VERSION, "release-third", None, cls.stage3_third),
        ):
            sd_boot_v2_release.build(FIRMWARE, version, BUILD / directory, card,
                stage3=program, mod_image=cls.image, inputs_path=cls.inputs.document,
                cache_dir=cls.inputs.cache_dir, opener=cls.inputs.opener)
        cls.first_files = {**release_card, **ota_server.card_files(cls.card_first)}
        cls.first_files["FUJIMOD/SETTINGS.JSN"] = json.dumps(
            {"updates": {"host": HOST_ADDRESS}}).encode()
        cls.first_files["FUJIMOD/NETWORKS.JSN"] = ota_server.network_document()
        cls.second_release = BUILD / "release"
        cls.server = ota_server.ReleaseServer(cls.second_release, cls.inputs.root,
            cls.inputs.server_chain, cls.inputs.server_key)

        cls.access_point = ota_server.access_point(cls.server.port)

    @classmethod
    def tearDownClass(cls):
        if getattr(cls, "server", None) is not None:
            cls.server.close()

    def setUp(self):
        # Each test boots its own camera. The virtual Wi-Fi module keeps its
        # association at the access point, which a RAM snapshot cannot undo.
        self.server.serve(self.__class__.second_release)
        self.board = self.__class__.new_board(self.__class__.first_files)
        self.addCleanup(self.board.close)
        report = self.boot(self.board)
        self.assertEqual(report["status"], "rec", report)
        self.symbols, self.scratch = self.start(self.board)

    @classmethod
    def new_board(cls, card, medium=None):
        board = Board.from_inputs(
            configuration_id=cls.entry["configuration_id"],
            overlays=("x70-110-browser-camera",),
            # Dynarmic refuses the mods' first Thumb LDREX on this Cortex-R5F:
            # it checks exclusives against an ARMv7-A page table, which the
            # processor does not have. Use its default again once that is fixed.
            cpu_backend="unicorn",
            update=registry.source_path(cls.entry),
            boot_rom=registry.boot_rom_path(cls.entry),
            clock_seconds_2000=845000000,
            camera=registry.ROOT / "fujimod/catalog/bodies/x70/cameras/reference",
            access_point=cls.access_point,
            capability_reply=[0] * 20)
        if medium is None:
            board.native.card_format("sd", json.dumps(dict(
                sectors=16777216, max_dirty_sectors=1 << 20,
                partition_start=8192, sectors_per_cluster=64, label="CAMERA")), card)
        else:
            board.native.card_retain("sd", medium, True, False)
        for pin in (10, 11):
            board.native.gpio_input("serial_gpio", 0, pin, False)
        return board

    @staticmethod
    def boot(board):
        # Hold the same physical SD-boot buttons as the walkthrough camera,
        # then release them before entering REC.
        while board.virtual_ticks < 3_600_000:  # 0.3 seconds at 12 MHz
            board.run(1_000_000)
            if board.failure is not None:
                raise AssertionError(board.failure)
        for pin in (10, 11):
            board.native.gpio_input("serial_gpio", 0, pin, True)
        report = board.boot_to_rec()
        if report["status"] != "rec":
            raise AssertionError(report)
        # REC is visible before the remaining resident boot-patch groups and
        # the stock scanner callback are installed. Let stock finish both.
        for _ in range(200):
            outcome = struct.unpack("<13I12B", board.read_physical(OUTCOME_ADDRESS, 64))
            scanner = int.from_bytes(board.read_physical(SCANNER_WORD, 4), "little")
            if (outcome[:3] == (OUTCOME_MAGIC, 1, 64)
                    and 0 < outcome[4] <= 12 and outcome[3] == outcome[4]
                    and scanner == SCANNER):
                return report
            board.run(1_000_000)
            if board.failure is not None:
                raise AssertionError(board.failure)
        raise AssertionError(f"Release boot did not finish: {outcome}, scanner {scanner:#x}")

    @classmethod
    def start(cls, board):
        """Read the SD-booted image's symbols; boot already ran its inits."""
        scratch = guest_call(GuestBoard(board), X70_110.malloc, 512)
        if not scratch:
            raise RuntimeError("the test scratch allocation failed")
        return cls.symbols, scratch

    @staticmethod
    def state_address(board, symbols):
        pointer = guest_call(GuestBoard(board), symbols["FM_Setup_state"])
        if not pointer:
            raise AssertionError("FM_Setup_state returned null")
        return pointer | 0x40000000

    @staticmethod
    def read_state(board, address):
        return SetupState.from_buffer_copy(
            board.read_memory(address, ctypes.sizeof(SetupState)))

    @staticmethod
    def extension_state(board, symbols, scratch):
        address = scratch | 0x40000000
        guest_call(GuestBoard(board), symbols["FM_extensionState"], address)
        return ExtensionState.from_buffer_copy(
            board.read_memory(address, ctypes.sizeof(ExtensionState)))

    def assert_settings_host(self, board, symbols):
        address = symbols["x70_ota_update_host"] | 0x40000000
        text = board.read_memory(address, 64).split(b"\0", 1)[0]
        self.assertEqual(text, HOST_ADDRESS.encode())

    def step(self, board):
        board.run(1_000_000 + 2 * board.quantum,
                  pause_after=board.instructions + 1_000_000)
        self.assertIsNone(board.failure)

    def run_update(self, board, symbols, scratch, limit=2000, host=None):
        """Join the saved network, check, and download one release.

        The resident jobs acquire the updates extension; the state they
        publish is the page's FM_SetupState, not the old progress record."""
        address = symbols["x70_ota_update_host"] | 0x40000000
        loads = (symbols["x70_ota_update_settings"] | 0x40000000) + SETTINGS_LOADS_OFFSET
        for _ in range(200):
            if struct.unpack("<i", board.read_memory(loads, 4))[0] > 0:
                break
            self.step(board)
        else:
            self.fail("SETTINGS.JSN did not load")
        if host is not None:
            board.write_memory(address, host.encode() + b"\0")
        setup = self.state_address(board, symbols)
        state = self.read_state(board, setup)
        if state.wifi != FM_SETUP_WIFI_CONNECTED:
            self.wait_for_pack(board, symbols, limit)
            ssid = scratch | 0x40000000
            board.write_memory(ssid, SSID.encode() + bytes(1))
            result = guest_call(GuestBoard(board), symbols["FM_Setup_join"], ssid, 0)
            self.assertEqual(result, 0, result)
            state, steps = self.wait_for_state(
                board, symbols, setup, scratch,
                lambda value: value.wifi != FM_SETUP_WIFI_JOINING,
                limit, "Wi-Fi join")
            if state.wifi != FM_SETUP_WIFI_CONNECTED:
                extension = self.extension_state(board, symbols, scratch)
                self.fail(f"Wi-Fi join ended in {state.wifi}: extension status "
                          f"{extension.status[FM_EXTENSION_UPDATES]}, error "
                          f"{extension.error[FM_EXTENSION_UPDATES]}, job error "
                          f"{state.update_error.text}, steps {steps}")

        result = guest_call(GuestBoard(board), symbols["FM_Setup_check"])
        self.assertEqual(result, 0, result)
        state, steps = self.wait_for_state(
            board, symbols, setup, scratch,
            lambda value: value.update != FM_SETUP_UPDATE_CHECKING,
            limit, "update check")
        if state.update != FM_SETUP_UPDATE_AVAILABLE:
            extension = self.extension_state(board, symbols, scratch)
            self.fail(f"update check ended in {state.update} with error "
                      f"{state.update_error.text}: extension status "
                      f"{extension.status[FM_EXTENSION_UPDATES]}, error "
                      f"{extension.error[FM_EXTENSION_UPDATES]}, steps {steps}, "
                      f"requests {self.server.requests}")

        result = guest_call(GuestBoard(board), symbols["FM_Setup_download"])
        self.assertEqual(result, 0, result)
        state, steps = self.wait_for_state(
            board, symbols, setup, scratch,
            lambda value: value.update != FM_SETUP_UPDATE_DOWNLOADING,
            limit, "download")
        return state, self.extension_state(board, symbols, scratch), steps

    def wait_for_pack(self, board, symbols, limit):
        status = symbols.get("fm_sd_boot_runtime_status")
        if status is None:
            return
        step = (status | 0x40000000) + 4
        for _ in range(limit):
            if int.from_bytes(board.read_memory(step, 4), "little") >= FM_RUNTIME_CONFIRMED:
                return
            self.step(board)
        self.fail(f"the release did not publish its extension pack: step "
                  f"{int.from_bytes(board.read_memory(step, 4), 'little')}")

    def wait_for_state(self, board, symbols, address, scratch, done, limit, what):
        for steps in range(limit):
            self.step(board)
            state = self.read_state(board, address)
            if done(state):
                return state, steps
        extension = self.extension_state(board, symbols, scratch)
        self.fail(f"{what} did not finish: status "
                  f"{extension.status[FM_EXTENSION_UPDATES]}, error "
                  f"{extension.error[FM_EXTENSION_UPDATES]}, requests "
                  f"{self.server.requests}")

    def test_release_updates_and_confirms_after_reboot(self):
        board, symbols = self.board, self.symbols
        state, extension, steps = self.run_update(
            board, symbols, self.scratch, host=HOST_NAME)
        self.assertEqual(state.update, FM_SETUP_UPDATE_DOWNLOADED,
                         (state.update, state.update_error, steps,
                          self.server.requests))
        self.assertEqual(extension.status[FM_EXTENSION_UPDATES], FM_EXTENSION_LOADED)
        # The updater borrows a main-JPEG recording slot, never the spare
        # memory the linked mods fill (0x390000..0x2568000).
        exports = guest_call(GuestBoard(board), symbols["FM_Extension_exports"],
                             FM_EXTENSION_UPDATES)
        self.assertGreaterEqual(exports & 0x3fffffff, 0x08000000, hex(exports))
        self.assertEqual(bytes(state.release.version).split(bytes(1), 1)[0],
                         SECOND_VERSION.encode())
        self.assertGreaterEqual(state.now, NTP_SECONDS)
        self.assertLess(state.now - NTP_SECONDS, 300)
        endpoint = json.loads(board.native.device_state_values("exr2-sdio"))[0]["module"]["endpoint"]
        self.assertGreater(endpoint["network"]["dns_questions"], 0)
        self.assertGreater(endpoint["network"]["ntp_requests"], 0)
        self.assertEqual(endpoint["network"]["lease"]["address"], [192, 168, 4, 100])

        manifest = json.loads(board.native.card_read("sd", B_STATE, max_bytes=4096))
        self.assertEqual(manifest["gen"], 2)
        self.assertEqual(manifest["version"], SECOND_VERSION)
        # Confirmation is the booted release's job: the update only writes the
        # manifest, and stage 2 counts the attempt when it boots slot B.
        state = json.loads(board.native.card_read("sd", STATE, max_bytes=4096))
        self.assertEqual(state["b"]["gen"], -1)
        self.assertFalse(state["b"]["confirmed"])
        medium = board.native.card_medium("sd")

        reboot = self.new_board(None, medium=medium)
        self.addCleanup(reboot.close)
        self.assertEqual(self.boot(reboot)["status"], "rec")
        record = reboot.read_physical(RECORD_BASE, 44)
        magic, version, size, gen, slot, chained = struct.unpack_from("<6I", record, 0)
        self.assertEqual((magic, version, size, gen, slot, chained),
                         (0x53433242, 1, 44, 2, 1, 0))
        # The real stage 3 applied the shipped image's boot patch.
        outcome = struct.unpack("<13I12B", reboot.read_physical(OUTCOME_ADDRESS, 64))
        self.assertEqual(outcome[:3], (OUTCOME_MAGIC, 1, 64))
        self.assertGreater(outcome[4], 0)
        self.assertEqual(outcome[3], outcome[4])
        self.assertEqual(outcome[13:13 + outcome[4]], (1,) * outcome[4])
        state = None
        # Confirmation runs on the booted release's worker: it reads the state,
        # records the boot attempt and rewrites the manifest through the card.
        # That path is dominated by modeled card I/O, so give it a wide budget
        # instead of a fixed number of windows.
        budget = 200_000_000
        while budget > 0:
            reboot.run(2_000_000)
            budget -= 2_000_000
            try:
                state = json.loads(reboot.native.card_read("sd", STATE, max_bytes=4096))
            except Exception:
                # The worker rewrites STATE.JSN through a temporary file, so a
                # read can land while the card is busy or the file is absent.
                continue
            if state["b"]["confirmed"]:
                break
        self.assertIsNotNone(state)
        self.assertTrue(state["b"]["confirmed"], state)
        self.assertEqual(state["b"]["attempts"], 1)
        self.assertTrue(state["a"]["confirmed"])
        self.assertFalse(state["stage2"]["confirmed"])

    def test_a_second_update_restarts_wifi_and_time(self):
        """Two updates without a reboot: the second powers the Wi-Fi module up
        again (firmware download, WPA2 join, lease) and syncs time again."""
        board, symbols = self.board, self.symbols
        self.addCleanup(self.server.serve, self.second_release)
        state, _, steps = self.run_update(
            board, symbols, self.scratch, host=HOST_NAME)
        self.assertEqual(state.update, FM_SETUP_UPDATE_DOWNLOADED,
                         (state.update, state.update_error, steps,
                          self.server.requests))
        self.server.serve(BUILD / "release-third")
        state, _, steps = self.run_update(
            board, symbols, self.scratch, host=HOST_NAME)
        self.assertEqual(state.update, FM_SETUP_UPDATE_DOWNLOADED,
                         (state.update, state.update_error, steps,
                          self.server.requests))
        self.assertEqual(bytes(state.release.version).split(bytes(1), 1)[0],
                         THIRD_VERSION.encode())

    def test_interrupted_download_resumes(self):
        board, symbols = self.board, self.symbols
        # Stage 3 is the one release file the first-install card does not
        # already hold, so it is the file the update downloads.
        name = sd_boot_v2_release.store_name(ota_server.sha256_file(self.stage3_release))
        self.server.cut_download(f"/ota/store/{name}", DOWNLOAD_CHUNK + 1)
        self.addCleanup(self.server.clear_cut)
        state, extension, steps = self.run_update(
            board, symbols, self.scratch, limit=4000)
        self.assert_settings_host(board, symbols)
        self.assertEqual(state.update, FM_SETUP_UPDATE_AVAILABLE,
                         (state.update, state.update_error, steps,
                          self.server.requests))
        self.assertLess(state.update_error.code, 0)
        self.assertTrue(self.server.cut_done,
                        (state.update, state.update_error, self.server.requests))

        partial = name[:11] + "~"
        length = len(board.native.card_read("sd", f"/FUJIMOD/SYSTEM/STORE/{partial}",
                                            max_bytes=4096))
        self.assertTrue(0 < length <= 4096, length)
        medium = board.native.card_medium("sd")

        # The camera reboots between attempts: the partial store file on the
        # retained card is what the next run resumes from.
        reboot = self.new_board(None, medium=medium)
        self.addCleanup(reboot.close)
        self.assertEqual(self.boot(reboot)["status"], "rec")
        symbols, scratch = self.start(reboot)
        self.server.clear_cut()
        before = len(self.server.requests)
        state, extension, steps = self.run_update(
            reboot, symbols, scratch, limit=4000)
        self.assert_settings_host(reboot, symbols)
        self.assertEqual(state.update, FM_SETUP_UPDATE_DOWNLOADED,
                         (state.update, state.update_error, steps,
                          self.server.requests[before:]))
        ranges = [range_header for _, range_header in self.server.requests[before:]]
        self.assertTrue(any(range_header and range_header.startswith(f"bytes={length}-")
                            for range_header in ranges), ranges)
        manifest = json.loads(reboot.native.card_read("sd", B_STATE, max_bytes=4096))
        self.assertEqual(manifest["version"], SECOND_VERSION)


if __name__ == "__main__":
    unittest.main()
