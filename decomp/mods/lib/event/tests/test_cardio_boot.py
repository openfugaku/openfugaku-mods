"""A booted X70 storage task completes a real cardio read and dispatches once."""
from pathlib import Path
import unittest
import inspect

import pytest

HERE = Path(__file__).resolve().parent
EVENT = HERE.parent
ROOT = EVENT.parents[3]
from decomp.mods.lib.tests import modtest


class CardioBootEvent(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime(str(HERE / 'cardio-a'))

    @pytest.mark.timeout(120)
    def test_card_read_emits_one_completion_after_final_job_state(self):
        from emulator.browser_factory import make_board
        from emulator.testbed.guest_calls import guest_call
        from tools.continue_rec_scanout import load_profile

        adapter = lambda **factory_options: factory_options
        parameters = list(inspect.signature(make_board).parameters.values())
        parameters.append(inspect.Parameter('lens_continuation_profile', inspect.Parameter.KEYWORD_ONLY))
        adapter.__signature__ = inspect.Signature(parameters)
        options = load_profile(
            ROOT / 'tools/bringup/configurations/emulator/x70-110-rec/overlays/x70-110-recorded-rec.json',
            adapter)
        card_file = b'{"boot_test":true}'
        options.update(
            sd_card_profile='declared-blank-sdhc-default-speed-unmeasured',
            sd_card_present=True,
            sd_card_sectors=16_777_216,
            sd_card_format=dict(filesystem='fat32', label='CAMERA', partition_start=8192,
                                sectors_per_cluster=64, sectors=16_777_216),
            sd_card_files=(('FUJIMOD/SETTINGS.JSN', card_file),),
        )
        board = make_board(**options)
        try:
            board.run(65_002_000, pause_after=65_000_000)
            self.assertIsNone(board.failure)
            symbols = modtest.install_runtime(board, self.build)
            read_entry = int.from_bytes(
                board.read_memory(symbols['FM_Test_entries'] | 0x40000000, 4), 'little')
            self.assertEqual(guest_call(board, read_entry), 0)

            def word(name):
                return int.from_bytes(board.read_memory(symbols[name] | 0x40000000, 4), 'little')

            for _ in range(120):
                board.run(board.instructions + 1_050_000,
                          pause_after=board.instructions + 1_000_000)
                self.assertIsNone(board.failure)
                count = word('FM_Test_completionCount')
                if count:
                    break
            self.assertEqual(count, 1)
            final_state = word('FM_Test_finalJobState')
            self.assertEqual(final_state, 2)
            self.assertEqual(word('FM_Test_completionState'), final_state)
            self.assertEqual(word('FM_Test_completionStatus'), word('FM_Test_finalJobStatus'))
            self.assertEqual(word('FM_Test_finalJobStatus'), 0)
            self.assertGreater(word('FM_Test_finalJobLength'), 0)
            self.assertEqual(word('FM_Test_completionJob'), symbols['FM_Test_cardJob'])
            buffer = board.read_memory(symbols['FM_Test_cardBuffer'] | 0x40000000,
                                       len(card_file) + 1)
            self.assertEqual(buffer, card_file + b'\0')
            for _ in range(3):
                board.run(board.instructions + 1_050_000,
                          pause_after=board.instructions + 1_000_000)
                self.assertIsNone(board.failure)
            self.assertEqual(word('FM_Test_completionCount'), 1)
        finally:
            board.close()
