"""The F-Log walkthrough uses the selected firmware's shooting-ready probes."""
import importlib.util
import json
from pathlib import Path
import sys
import types
import unittest
from types import SimpleNamespace
from unittest.mock import patch
import numpy as np
from tools.walkthroughs.target import selected
from tools.walkthroughs.films.observe import film_stage_decoder
from emulator import film_stage


HERE = Path(__file__).resolve().parent


def load_recording(firmware):
    package_name = f'_f_log_walkthroughs_readiness_test_{firmware.replace("-", "_")}'
    package = types.ModuleType(package_name)
    package.__path__ = [str(HERE)]
    sys.modules[package_name] = package
    spec = importlib.util.spec_from_file_location(package_name + '.recording', HERE / 'recording.py')
    module = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = module
    with selected(firmware):
        spec.loader.exec_module(module)
    return module


recording = load_recording('x70-110')
xe2_recording = load_recording('xe2-411')
xe2s_recording = load_recording('xe2s-111')


class Board:
    def __init__(self, memory):
        self.memory = memory
        self.reads = []

    def read_memory(self, address, size, cpu_id=0):
        self.reads.append((address, size, cpu_id))
        return self.memory.get(address, bytes(size))


class ShootingReadinessTests(unittest.TestCase):
    def camera(self, firmware_id, *, word_values, data, modes=None, plan=None, memory=None,
               cursor_offset=0x20):
        camera = SimpleNamespace()
        camera.catalog = SimpleNamespace(firmware_id=firmware_id, data=data,
                                         modes=modes or {'record': 3})
        camera.plan = plan or {}
        camera.symbols = {'menu_cursor': 0x100}
        camera.inventory = SimpleNamespace(menu={'cursor_active': cursor_offset})
        camera.word_reads = []

        def word(address):
            camera.word_reads.append(address)
            return word_values.get(address, 0)

        camera.word = word
        camera.board = Board(memory or {})
        return camera

    def test_xe2_uses_selected_catalog_mode_readiness_and_record_state(self):
        from emulator.viewer.camera_catalog import CameraCatalog

        catalog = CameraCatalog.load('xe2-411')
        plan = catalog.data['boot']['probe_plan']
        lifecycle = catalog.data['observation']['record_input']
        readiness = plan['ui_readiness']
        self.assertEqual(plan['ui_mode'], 0xcd46dc)
        self.assertEqual(plan['pending_ui_mode'], 0xcd46e8)
        self.assertEqual(lifecycle['state_address'], 0x1601f44)
        memory = {lifecycle['state_address']: (4).to_bytes(2, 'little')}
        camera = self.camera('xe2-411', word_values={
            0x120: 0,
            plan['ui_mode']: 3,
            plan['pending_ui_mode']: 0,
            catalog.data['observation']['system_mode']: 1,
        }, data=catalog.data, modes=catalog.modes, plan=plan, memory=memory)

        self.assertTrue(recording._shooting_ready(camera))
        self.assertIn((lifecycle['state_address'], 2, 0), camera.board.reads)
        self.assertIn((readiness['category_one'], 8, 0), camera.board.reads)
        self.assertIn(plan['ui_mode'], camera.word_reads)
        self.assertIn(plan['pending_ui_mode'], camera.word_reads)
        self.assertNotIn(0xcbd3e0, camera.word_reads)
        self.assertNotIn(0xcbd3ec, camera.word_reads)
        self.assertNotIn(0xcbf3a0, camera.word_reads)
        self.assertNotIn(0x15e4f48, camera.word_reads)

        memory[readiness['category_one']] = (1 << 9).to_bytes(8, 'little')
        self.assertFalse(recording._shooting_ready(camera))
        memory[readiness['category_one']] = bytes(8)
        memory[lifecycle['state_address']] = (3).to_bytes(2, 'little')
        self.assertFalse(recording._shooting_ready(camera))

    def test_x70_keeps_the_existing_stock_ram_gate(self):
        camera = self.camera('x70-110', word_values={
            0x120: 0,
            0xcbd3e0: 3,
            0xcbd3ec: 0,
            0xcbf3a0: 0,
            0x15e4f48: 4,
            0x204: 1,
        }, data={'observation': {'system_mode': 0x204}})
        with patch('emulator.viewer.x70_110.input_readiness.record_parameters_pending',
                   return_value=False):
            self.assertTrue(recording._shooting_ready(camera))
        self.assertIn(0xcbd3e0, camera.word_reads)
        self.assertIn(0xcbd3ec, camera.word_reads)
        self.assertIn(0xcbf3a0, camera.word_reads)
        self.assertIn(0x15e4f48, camera.word_reads)

    def test_film_bank_oracle_selects_and_reuses_xe2_decoder_per_camera(self):
        from emulator.firmwares.xe2_411 import film_stage as xe2_film_stage
        from tools import firmware_registry

        camera = self.camera('xe2-411', word_values={}, data={})
        camera.board.memory[xe2_film_stage.SHADOW] = bytes(xe2_film_stage.SHADOW_BYTES)
        other_camera = self.camera('xe2-411', word_values={}, data={})
        words = [0] * (0x900 // 4)
        camera.board.native = SimpleNamespace(device_states=lambda name: json.dumps([{'words': words}]))

        with patch.object(recording, '_fields', return_value=[(0x304, 0, 0)]), \
             patch.object(xe2_film_stage.firmware_registry, 'mapped_manifest',
                          wraps=firmware_registry.mapped_manifest) as verify_manifest:
            first_bank, first_expected = recording._bank_state(camera, False)
            second_bank, second_expected = recording._bank_state(camera, False)
            self.assertEqual(verify_manifest.call_count, 1)
            other_decoder, _, _ = film_stage_decoder(other_camera)
            self.assertEqual(verify_manifest.call_count, 2)

        self.assertEqual(first_bank, second_bank)
        self.assertEqual(first_expected, second_expected)
        self.assertEqual(first_expected, {0x304: 0})
        self.assertEqual(camera.board.reads, [
            (xe2_film_stage.SHADOW, xe2_film_stage.SHADOW_BYTES, 0),
            (xe2_film_stage.SHADOW, xe2_film_stage.SHADOW_BYTES, 0),
        ])
        self.assertIsInstance(camera._film_stage_decoder,
                              xe2_film_stage.VerifiedFilmStageDecoder)
        self.assertIsNot(other_decoder, camera._film_stage_decoder)
        self.assertEqual(verify_manifest.call_count, 2)

        x70 = self.camera('x70-110', word_values={}, data={})
        decoder, shadow_address, shadow_size = film_stage_decoder(x70)
        self.assertIs(decoder, film_stage)
        self.assertEqual((shadow_address, shadow_size),
                         (film_stage.SHADOW, film_stage.SHADOW_BYTES))

        unsupported = self.camera('xm1-150', word_values={}, data={})
        with self.assertRaisesRegex(ValueError, 'No checked film-shadow decoder'):
            film_stage_decoder(unsupported)


class ModeSettingsTests(unittest.TestCase):
    def test_movie_guides_do_not_assign_mode_switching_to_a_control(self):
        for module in (recording, xe2_recording, xe2s_recording):
            for guide, enabled in ((module.off_reference, None), (module.on_reference, True)):
                settings = json.loads(guide.walkthrough_card_files['FUJIMOD/SETTINGS.JSN'])
                self.assertNotIn('controls', settings)
                self.assertEqual(settings.get('f_log', {}).get('recording'), enabled)



class MovieSceneWaitTests(unittest.TestCase):
    def test_visible_scene_waits_past_osd_only_and_black_transition_frames(self):
        raster=np.zeros((2, 2, 3))
        frame=SimpleNamespace(png=lambda:b'qualified-scene')
        metadata=dict(source_kind='settled display scanout', quiet_frames=3,
                      scanout={'main':{'source':'0x1000','width':2,'height':2}})
        guide=SimpleNamespace(report={'captures':[{'output_metadata':metadata}]})
        camera=SimpleNamespace(capture=unittest.mock.Mock(return_value=frame))
        def wait(predicate, description):
            self.assertFalse(predicate())
            self.assertFalse(predicate())
            camera.capture.assert_not_called()
            self.assertTrue(predicate())
        camera.wait_until=wait
        displays=[SimpleNamespace(state=json.dumps({'main':None})),
                  SimpleNamespace(state=json.dumps({'main':{'source':'RAM'}}),png=lambda:b'black'),
                  SimpleNamespace(state=json.dumps({'main':{'source':'RAM'}}),png=lambda:b'visible')]
        with patch.object(recording,'capture_display',side_effect=displays), \
             patch.object(recording,'scene',side_effect=[AssertionError('black'),(raster,{}),(raster,{})]):
            self.assertIs(recording._visible_scene(camera,guide,1,'movie'),raster)
        camera.capture.assert_called_once_with()

    def test_scene_sources_require_the_native_main_plane_and_settled_scanout(self):
        main = {'source':'0x1000','width':2,'height':2}
        for kind in ('native display composition', 'settled display scanout'):
            metadata = dict(source_kind=kind, scanout={'main':main}, quiet_frames=3)
            self.assertEqual(recording._native_scene_source(metadata), kind)
        for metadata in (
                dict(source_kind='stock OSD memory', scanout={'main':main}),
                dict(source_kind='settled display scanout', scanout={'main':main}, quiet_frames=2),
                dict(source_kind='native display composition', scanout={'main':{'source':None,'width':2,'height':2}})):
            with self.assertRaises(AssertionError):
                recording._native_scene_source(metadata)

    def test_movie_frame_rejects_packed_rgb_with_sensor_film_diagnostic(self):
        class Native:
            def device_state_values(self, _device):
                return json.dumps([{'images': {'pixels': {'packed': 'frame-digest'}}}])

        camera = SimpleNamespace(
            board=SimpleNamespace(native=Native()),
            wait_until=lambda predicate, _description: predicate(),
        )
        raster = np.arange(48 * 32 * 3, dtype='uint8').reshape(32, 48, 3)
        display = SimpleNamespace(png=lambda: b'native-display')

        with patch.object(recording, '_current_recording_thumbnail', return_value=raster), \
             patch.object(recording, 'capture_display', return_value=display), \
             patch.object(recording, 'scene', return_value=(np.zeros((2, 2, 3)), {})):
            with self.assertRaisesRegex(
                    AssertionError,
                    'packed RGB and cannot provide required sensor-film evidence'):
                recording._movie_scene(camera, [0x12, 0x34], None)

    def test_movie_frame_readiness_uses_one_nonblocking_predicate_read_set(self):
        expected = [0x12, 0x34]
        raster = np.arange(64 * 48 * 3, dtype='uint8').reshape(64, 48, 3)
        main = SimpleNamespace(rgb=raster, state={'source': '0x1000', 'width': 48, 'height': 32})

        class Native:
            def __init__(self):
                self.read_set_active = False

            def read_set_begin(self):
                if self.read_set_active:
                    raise RuntimeError('A predicate read set is already active')
                self.read_set_active = True

            def read_set_end(self):
                if not self.read_set_active:
                    raise RuntimeError('No predicate read set is active')
                self.read_set_active = False

            def device_state_values(self, _device):
                return json.dumps([{'images': {'pixels': {'sensor': {'film': expected}}}}])

            def complete_state_json(self):
                return {'resources': {'images': {'live_image':
                    {'pixels': {'sensor': {'film': expected}}}}}}

        native = Native()
        camera = SimpleNamespace()
        camera.board = SimpleNamespace(native=native, instructions=0, virtual_ticks=0,
            complete_state_json=native.complete_state_json)
        camera.sampled_during_read_set = False

        def sample(_pixels):
            camera.sampled_during_read_set = native.read_set_active
            return object()

        camera.session = SimpleNamespace(sample=sample)
        camera.check = lambda value: value
        camera.wait_calls = []

        def wait_until(predicate, description, **_kwargs):
            camera.wait_calls.append(description)
            native.read_set_begin()
            try:
                value = predicate()
                if not value:
                    raise AssertionError('The checked movie frame was not ready')
                return value
            finally:
                native.read_set_end()

        camera.wait_until = wait_until
        display = SimpleNamespace(png=lambda: b'native-display')
        shown = np.zeros((2, 2, 3), dtype=float)

        with patch('tools.walkthroughs.framing.memory.main_image', return_value=main) as image, \
             patch.object(recording, 'capture_display', return_value=display), \
             patch.object(recording, 'scene', return_value=(shown, {})):
            frame = recording._movie_scene(camera, expected, None)

        self.assertEqual(frame.shape, (32, 48, 3))
        self.assertGreater(float(frame.std()), 8)
        self.assertTrue(camera.sampled_during_read_set)
        image.assert_called_once_with(camera)
        self.assertEqual(camera.wait_calls, ['visible movie scene carrying the selected film'])
        self.assertFalse(native.read_set_active)


if __name__ == '__main__':
    unittest.main()
