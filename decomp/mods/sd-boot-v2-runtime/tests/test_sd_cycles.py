"""Verify stage-cycle counters across the universal SD-card boot path."""
import json
from importlib import import_module
from pathlib import Path
import subprocess
import tempfile
import unittest

import pytest

from tools import catalog_records, firmware_registry as registry, firmware_update

# Reuse the built modded NAND, stage-2 image, and stage-3 outcome stand-in.
runtime = import_module('decomp.mods.sd-boot-v2-runtime.tests.test_emulator')


PROGRESS_ADDRESS = 0x1d01ff40
REC_UI_ADDRESS = 0xcbd3e0
REC_SYSTEM_ADDRESS = 0xca84e4
STAGE2_PROGRESS = 8


class SDCardCycles(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        runtime.Confirmation.setUpClass()
        modded_update, _ = firmware_update.build("x70-110", runtime.Confirmation.mods)
        cls.flash = registry.invert(modded_update)[0x25C:]
        cls.stage2 = runtime.Confirmation.stage2
        cls.stage3 = runtime.Confirmation.stage3

    @pytest.mark.timeout(300)
    def test_sd_card_boot_cycles_reach_rec(self):
        from fujimod.emulator import Board
        from tools.emulator.prepare.catalog_board import Preparation, RuntimeBoard

        entry = registry.load("x70-110")
        root = registry.ROOT
        card_builder = root / "fujimod/target/debug/fujimod-sd-card"
        if not card_builder.is_file():
            subprocess.run(
                ["cargo", "build", "--offline", "--quiet", "--manifest-path",
                 str(root / "fujimod/Cargo.toml"), "-p", "fujimod-recovery",
                 "--bin", "fujimod-sd-card"],
                check=True,
                capture_output=True,
            )
        with tempfile.TemporaryDirectory(prefix="sd-boot-cycles-") as temporary:
            card_dir = Path(temporary) / "card"
            subprocess.run(
                [str(card_builder), "sd-boot-v2-stage1", "x70-110",
                 str(registry.source_path(entry)), str(card_dir)],
                check=True,
                capture_output=True,
            )
            files = {path.name: path.read_bytes() for path in card_dir.iterdir()}
            files["FM_EXR2.BIN"] = self.stage2
            files[runtime.MANIFEST_PATH] = runtime.manifest(1)
            files[runtime.STORE_PATH] = self.stage3
            for name, data in files.items():
                (card_dir / name).parent.mkdir(parents=True, exist_ok=True)
                (card_dir / name).write_bytes(data)

            overlays = ["x70-110-browser-camera"]
            profile = Preparation.resolve(configuration_id=entry["configuration_id"],
                                          overlays=overlays)
            owner = Board.from_inputs(
                configuration_id=entry["configuration_id"], overlays=overlays,
                update=registry.source_path(entry),
                boot_rom=registry.boot_rom_path(entry),
                camera=catalog_records.body_directory("x70") / "cameras/reference",
                card_files={name: card_dir/name for name in files},
                quantum=1000, discovery=False,
                # The boot ROM's SD card routines execute Thumb instructions.
                cpu_backend="unicorn")
            board = RuntimeBoard.adopt(owner, profile=profile)
            for pin in (10, 11):
                board.session.gpio_input("serial_gpio", 0, pin, False)
            nand = board.native.nand_medium("nand")
            board.native.nand_retain("nand", nand.with_inputs([(0, self.flash)], []))
            from tools.emulator.prepare.card import CardFiles
            card = CardFiles.for_board(board)
            try:
                stage2_started = False
                for _ in range(250):
                    board.run(5_000_000)
                    progress = int.from_bytes(
                        board.read_memory(PROGRESS_ADDRESS, 4), "little")
                    if (progress >> 24) & 0xF >= STAGE2_PROGRESS:
                        stage2_started = True
                        for pin in (10, 11):
                            board.session.gpio_input("serial_gpio", 0, pin, True)
                        break
                    self.assertIsNone(board.failure, board.failure)
                self.assertTrue(stage2_started, "stage 2 did not start from the SD card")

                state = None
                for _ in range(1000):
                    board.run(2_000_000)
                    if (int.from_bytes(board.read_memory(REC_UI_ADDRESS, 4), "little"),
                            int.from_bytes(board.read_memory(REC_SYSTEM_ADDRESS, 4), "little")) == (3, 1):
                        try:
                            state = json.loads(card.read("/" + runtime.STATE_PATH))
                        except Exception:
                            continue
                        if state.get("a", {}).get("confirmed"):
                            break
                    self.assertIsNone(board.failure, board.failure)
            finally:
                board.close()

        self.assertIsNotNone(state, "STATE.JSN was not confirmed at REC")
        self.assertEqual(state["last_boot"]["stage1"], "sd-card")
        cycles = state["last_boot"]["cycles_since_stage1"]
        self.assertGreater(cycles["stage2"], 0)
        self.assertGreaterEqual(cycles["rec"], cycles["stage2"])


if __name__ == "__main__":
    unittest.main()
