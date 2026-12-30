"""The guide's chroma oracle follows stock's serialized coefficient order."""
import importlib.util
from pathlib import Path
import struct
from types import SimpleNamespace
import unittest

from tools.emulator.prepare.harness import FirmwareHarness
from tools.firmware_registry import firmware_for_source
from tools.film_sim_recipes import fixture_cfg
from tools.bringup.film_observation_inputs import layout
from tools.emulator.prepare.firmware_profile import resolve as resolve_profile
from tools.bringup.emulator_target import RECIPES


from tools.walkthroughs.films import observe


class WalkthroughRecipeTests(unittest.TestCase):
    def test_custom_film_cannot_satisfy_oracle_with_a_stock_monochrome_context(self):
        def camera(selected, processing, filter_value):
            native=layout('x70-110')
            fields = {0xca6d7c: selected,
                **{native.options + offset: value for offset, value in
                   ((0x104, 1), (0xe8, 0), (0xec, 0), (0x108, processing), (0x114, filter_value))}}
            return SimpleNamespace(word=fields.__getitem__,symbols={'film_picker':1},
                catalog=SimpleNamespace(firmware_id='x70-110'),
                inventory=SimpleNamespace(native_settings={1:dict(value_address=0xca6d7c)}))
        self.assertEqual(observe.processing_film(camera(7, 2, 0)), 2)
        self.assertEqual(observe.processing_film(camera(9, 2, 1)), 2)
        self.assertEqual(observe.processing_film(camera(200, 0, 200)), 0)
        with self.assertRaisesRegex(AssertionError, 'processing context'):
            observe.processing_film(camera(200, 2, 0))

    def test_stock_monochrome_disables_bands_but_copied_recipe_keeps_its_gains(self):
        harness = FirmwareHarness(firmware=firmware_for_source(__file__), sections=('kernel0', 'section4', 'section5'), ram_fixture=())
        options, output = harness.alloc(0x400), harness.alloc(0x100)
        harness.write(options + 0x108, struct.pack('<I', 2))
        result = harness.call(0x1098f4c, (options, output), max_instructions=10_000)
        self.assertTrue(result['returned'], result)
        native = struct.unpack('<6I', harness.read(output + 0x5c, 24))
        expected = dict(matrix=[1024, 0, 0, 0, 1024, 0, 0, 0, 1024],
            segments=[0]*9, points=[0]*28, chroma=[0]*4,
            bounds=[0]*4, corrections=[0]*5, gains=[254]*5)
        stock = observe.recipe_words(expected, monochrome=True)
        self.assertEqual(tuple(stock[offset] for offset in range(0x640, 0x658, 4)), native)
        copied = observe.recipe_words(expected)
        self.assertEqual(copied[0x644], 254 << 16)

    def test_live_oracle_includes_default_gain_signed_rounding_and_clamping(self):
        options = bytearray(0x400)
        for offset, value in ((0xe4, 1), (0xf4, 2), (0x104, 1), (0x118, 2), (0x144, 1)):
            struct.pack_into('<I', options, offset, value)
        for firmware in ('x70-110','xe2-411'):
            native=layout(firmware)
            cfg = fixture_cfg().ljust(native.cfg_bytes,b'\0')
            spans = {native.options: options, 0x42068000: cfg}
            selected=RECIPES[firmware]
            profile=resolve_profile(firmware,configuration_id=selected.configuration_id,overlays=selected.overlays)
            _ = profile.rom_file    # The stock routines need it: without one the test skips here, not in each subtest.
            camera = SimpleNamespace(
                word=lambda address: 0x42068000,
                catalog=SimpleNamespace(firmware_id=firmware,stock_routine_profile=profile),
                board=SimpleNamespace(read_memory=lambda address, size, cpu: spans[address][:size]),
                guide=SimpleNamespace(report={'fixtures': []}))
            # Explicit isolated calibration fixture shared by both native routines;
            # this is arithmetic/ABI coverage, not target-camera calibration.
            for chroma in ([320, 0, 0, 320], [1024, -153, 71, 768], [4095, -4096, 1, -1]):
                with self.subTest(firmware=firmware,chroma=chroma):
                    expected = [max(-4096, min(4095, chroma[index]*141//128))
                                for index in (0, 1, 3, 2)]
                    matrix = [1024, 0, 0, 0, 1024, 0, 0, 0, 1024]
                    actual_matrix, actual_chroma, _ = observe.recording_coefficients(
                        camera, {'matrix': matrix, 'chroma': chroma})
                    self.assertEqual(actual_matrix, matrix)
                    self.assertEqual(actual_chroma, expected)
            self.assertEqual(len(camera.guide.report['fixtures']), 3)

    def test_chroma_words_match_stock_serialization_including_cross_terms(self):
        harness = FirmwareHarness(firmware=firmware_for_source(__file__), sections=('kernel0', 'section4', 'section5'), ram_fixture=())
        source = harness.alloc(12)
        output = harness.alloc(0x100)
        for chroma in ([320, 0, 0, 320], [1024, -153, 71, 768]):
            with self.subTest(chroma=chroma):
                # Builder 0x109b1f4's output order, before serialization.
                harness.write(source, struct.pack('<BB4h', 1, 0,
                    *(chroma[index] for index in (0, 3, 1, 2))))
                result = harness.call(0x109b75c, (source, output), max_instructions=10_000)
                self.assertTrue(result['returned'], result)
                serialized = struct.unpack('<4H', harness.read(output + 0xdc, 8))
                # The hardware stores signed 13-bit fields in two word pairs.
                packed = tuple((serialized[index] & 0x1fff) |
                               (serialized[index+1] & 0x1fff) << 16 for index in (0, 2))
                expected = dict(matrix=[1024, 0, 0, 0, 1024, 0, 0, 0, 1024],
                    segments=[0]*9, points=[0]*28, chroma=chroma,
                    bounds=[0]*4, corrections=[0]*5, gains=[0]*5)
                words = observe.recipe_words(expected)
                self.assertEqual((words[0x604], words[0x608]), packed)
