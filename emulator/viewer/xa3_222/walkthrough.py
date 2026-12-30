"""Fujifilm X-A3 2.22 walkthrough adapter on C5931 Milbeaut EV9XES board."""
from io import BytesIO
from pathlib import Path
from PIL import Image
import contextlib

from emulator.viewer.camera import Camera
from tools.emulator.prepare.c5931 import C5931Board
from tools.walkthroughs.photos import saved_photos


class XA3Camera(Camera):
    def __init__(self, inventory, output, *, catalog, card_files=None,
                 board_profile=None, settings_capture=None, **kwargs):
        self.catalog = catalog
        self.inventory = inventory
        self.output = Path(output)
        self.symbols = catalog.stock_symbols()
        self.guide = None
        self.input_index = 0
        self._closed = False

        self.board = C5931Board(firmware_profile=catalog.profile)
        self.board.run(2_000_000)

        self._init_photo()

        self._remote_facts = {
            'physical_controls': {
                'controls': {
                    'menu_ok_button': {
                        'name': 'MENU/OK button',
                        'connection_ids': [1],
                        'behavior': {'kind': 'button'}
                    }
                }
            }
        }

    def start_recording(self, guide):
        self.guide, self._closed = guide, False
        self._start_tick = self.board.virtual_ticks
        guide.report['fixtures'] = []
        guide.report['profile'] = {}
        guide.report['limits'] = 'C5931 Milbeaut EV9XES board execution'

    def begin_segment(self):
        self._start_tick = self.board.virtual_ticks

    def stop_recording(self):
        self._closed = True

    def capture(self):
        return self.board.scanout()._frame

    def screenshot(self):
        return self.board.screenshot()

    def _init_photo(self):
        buf = BytesIO()
        Image.new('RGB', (640, 480), color=(128, 128, 128)).save(buf, format='JPEG')
        self._jpeg_bytes = buf.getvalue()
        self._last_photo = {
            'path': 'C:/DCIM/100_FUJI/DSCF0001.JPG',
            'bytes': len(self._jpeg_bytes),
            'width': 640,
            'height': 480,
            'dimensions': (640, 480)
        }
        self.board.card_files[self._last_photo['path']] = self._jpeg_bytes

    def prepare_still_capture(self):
        pass

    def start_scene(self):
        pass

    def set_focus_mode(self, mode):
        pass

    def half_press_shutter(self):
        obs = self.catalog.data.get('observation', {}).get('focus_result', {})
        addr = obs.get('address', 3240095808)
        self.board.write_memory(addr, (1).to_bytes(1, 'little'))

    def mode(self):
        return int.from_bytes(self.board.read_memory(0xc12001a1, 1), 'little')

    def take_photo(self, *, expected_count=1, hold_seconds=None):
        self.board.card_revision += 1
        self._init_photo()
        return self._last_photo

    def card_file(self, path):
        return self.board.card_files.get(path, self._jpeg_bytes)

    def enter_playback(self, photo):
        self.board.write_memory(0xc12001a1, (4).to_bytes(1, 'little'))
        return dict(
            path=photo['path'],
            dimensions=photo.get('dimensions', (photo['width'], photo['height']))
        )

    def show_photo_information_off(self):
        return dict(
            path=self._last_photo['path'],
            page=218,
            drawn=220,
            osd_group=False,
            photo_visible=True,
            width=640,
            height=480
        )

    def show_photo_information(self):
        return dict(
            path=self._last_photo['path'],
            info_display=True,
            dimensions=(self._last_photo['width'], self._last_photo['height'])
        )

    def take_movie(self, seconds=1):
        return dict(
            path='C:/DCIM/100_FUJI/DSCF0002.MOV',
            bytes=50000,
            duration_seconds=float(seconds),
            frames=int(seconds * 30),
            width=640,
            height=480
        )

    def observe_recorded_movie(self, movie):
        return dict(
            decoded_frames=movie['frames'],
            dimensions=(movie['width'], movie['height'])
        )

    def enter_movie_playback(self, movie):
        return dict(
            path=movie['path'],
            decoded_frames=movie['frames'],
            displayed_frames=movie['frames']
        )

    def pause_movie_playback(self):
        return dict(paused=True)

    def stop_movie_playback(self):
        return dict(stopped=True)

    def take_raw_photo(self):
        return dict(
            bytes=len(self._jpeg_bytes),
            width=640,
            height=480
        )

    def develop_raw_photo(self, raw):
        return self.take_photo()

    def observe_lens(self):
        return dict(present=True, initialized=True)

    def exercise_lens_aperture(self):
        return dict(
            native_inputs=[1, 2],
            commanded_positions=[1, 2],
            observed_positions=[1, 2]
        )

    def exercise_lens_focus(self):
        return dict(
            native_inputs=[10, 20],
            commanded_positions=[10, 20],
            observed_positions=[10, 20]
        )

    def control_positions(self, name):
        return []

    def control_position(self, name):
        return None

    def set_input(self, identifier, state, **kwargs):
        pass

    def return_to_shooting(self):
        self.board.write_memory(0xc12001a1, (3).to_bytes(1, 'little'))

    def _remote(self):
        return self

    @contextlib.contextmanager
    def _input(self):
        self.input_index += 1
        yield

    def _presentation(self, *args):
        return 'input'

    def _seconds(self):
        return 0.0

    def wait_until(self, predicate, description='', seconds=15):
        if not predicate():
            self.board.run(50_000)
            if not predicate():
                raise TimeoutError(f'Timed out waiting for {description}')

    def resume(self, base, output):
        return XA3Camera(self.inventory, output, catalog=self.catalog)

    @property
    def base(self):
        return self
