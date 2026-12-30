"""X-T20 Focal IMAGE SIZE choices without the aspect-ratio mod.

The stock page presents nine combined size and aspect choices.
"""
import json
import struct
import sys
from contextlib import contextmanager
import pytest

from decomp.tools import mod_ninja_xpp
from tools import firmware_registry as registry
from tools.focalized_ui.observation import Observation, read_observation
from tools.sd_boot import xpp_availability, xpp_mods
from tools import stock_facts


FIRMWARE = 'xt20-211'
MODEL_PROBE_TABS = 7                 # XT20_MENU_TABS: six REC tabs + MY MENU
FOCAL_HIDDEN = 42                    # FM_XppFocalProbe.hidden
# The stock size/aspect input cells the aspect-ratio tests read: the size byte,
# then the aspect byte four bytes later (lib/menu/xpp/tests/xt20_camera.py
# and lib/menu/xpp/tests/test_image_size_aspect.py).
INPUT_PIXEL = 0x1158d9d
# Stock settings bank and its saved size/aspect bytes (target audit evidence
# `image_size_apply_row`: bank 0 +0x11b and +0x11c).
SETTINGS_BANK = 0x114c36c


def _request(*mods):
    directories = tuple(xpp_availability.build_directory(name, FIRMWARE) for name in mods)
    # Thumb, as the camera card builds: the fast binding and the camera image are Thumb, and the
    # ARM-mode link of the split bundle no longer reaches every stock call without veneers.
    return mod_ninja_xpp.Request(directories, target=FIRMWARE, mode='image',
                                 thumb=True, arm_size_policy=True)


STOCK = _request('focalized-ui')
pytestmark = [pytest.mark.slow, pytest.mark.timeout(2400),
              pytest.mark.focalized_ui_cpu_seconds(1800)]


class Camera:
    """The aspect-ratio suite's native input helper, plus Focal's probes."""

    def __init__(self, board, facts, samples, symbols):
        from decomp.mods.lib.menu.xpp.tests.xt20_camera import Camera as NativeCamera
        self.native = NativeCamera(board, facts, samples)
        self.board = board
        self.symbols = symbols

    def run(self, instructions):
        self.native.run(instructions)

    def press(self, key, **kwargs):
        self.native.press(key, **kwargs)

    def word(self, symbol):
        return struct.unpack('<I', bytes(self.board.read_physical(self.symbols[symbol], 4)))[0]

    def byte(self, symbol):
        return bytes(self.board.read_physical(self.symbols[symbol], 1))[0]

    def probe(self):
        raw = bytes(self.board.read_physical(self.symbols['FM_XppFocal_probe'], 4 * 60))
        return struct.unpack('<60I', raw)

    def menu(self):
        return read_observation(self.board, self.symbols, complete=False) or Observation()

    def menu_node(self):
        raw = bytes(self.board.read_physical(self.symbols['menu_node'], 12))
        return dict(table=struct.unpack_from('<I', raw, 0)[0],
                    key=struct.unpack_from('<H', raw, 4)[0],
                    row=struct.unpack_from('<I', raw, 8)[0])

    def stored(self):
        return dict(pixel=(bytes(self.board.read_physical(INPUT_PIXEL, 1))[0],
                           bytes(self.board.read_physical(INPUT_PIXEL + 4, 1))[0]),
                    bank=tuple(bytes(self.board.read_physical(SETTINGS_BANK + 0x11b, 2))))

    def pixel(self):
        """`FM_XppFocalPixelSizeProbe`: the rows last formatted for the list."""
        raw = bytes(self.board.read_physical(
            self.symbols['FM_XppFocal_pixelSizeProbe'], 28 + 3 * 24))
        head = struct.unpack_from('<7I', raw, 0)
        labels = [raw[28 + 24 * i:28 + 24 * (i + 1)].split(b'\0')[0].decode('utf-8', 'replace')
                  for i in range(3)]
        return dict(ready=head[0], count=head[1], ratio=(head[2], head[3]),
                    icons=tuple(head[4:7]), labels=labels)

    def model(self):
        head_size = 4 * (3 + 2 * MODEL_PROBE_TABS)
        text_size = 48 * MODEL_PROBE_TABS + 40 * 32 * 2
        raw = bytes(self.board.read_physical(self.symbols['FM_XppFocal_menuModelProbe'],
                                             head_size + text_size + 4 * 32))
        head = struct.unpack_from(f'<{3 + 2 * MODEL_PROBE_TABS}I', raw, 0)
        text = raw[head_size:]
        labels = [text[48 * MODEL_PROBE_TABS + i * 40:48 * MODEL_PROBE_TABS + (i + 1) * 40]
                  .split(b'\0')[0].decode('utf-8', 'replace') for i in range(32)]
        values = [text[48 * MODEL_PROBE_TABS + 40 * 32 + i * 40:
                       48 * MODEL_PROBE_TABS + 40 * 32 + (i + 1) * 40]
                  .split(b'\0')[0].decode('utf-8', 'replace') for i in range(32)]
        vectors = struct.unpack_from('<32I', raw, head_size + text_size)
        return dict(ready=head[0], error=head[1], rows=list(head[3:3 + MODEL_PROBE_TABS]),
                    labels=labels[:head[3]], values=values[:head[3]],
                    value_vectors=list(vectors)[:head[3]])

    def until(self, predicate, label, limit=120, step=10_000_000):
        for _ in range(limit):
            assert self.board.failure is None, (label, self.board.failure)
            if predicate():
                return
            self.run(step)
        raise AssertionError((label, self.menu_node(), self.menu().focused_index))


def _card(request, tmp_path, name):
    build = mod_ninja_xpp.build(request)
    manifest = json.loads((build / 'manifest.json').read_text())
    assert not [row for row in manifest.get('availability', []) if not row['available']], manifest
    symbols = {symbol: int(value, 0) for symbol, value in
               (xpp_mods.load_target(FIRMWARE)['symbols'] | manifest['symbols']).items()}
    card = tmp_path / name
    xpp_mods.compose_card(FIRMWARE, build, card)
    return (card / 'ffboot.bin').read_bytes(), symbols


@contextmanager
def _camera(ffboot, symbols):
    from emulator.boards.boot_profile import resolve_boot
    from fujimod.emulator.board import make_board
    from tools.emulator.prepare.xpp import card_definition
    from decomp.mods.lib.menu.xpp.tests.xt20_camera import Camera as NativeCamera

    definition, assets, options = card_definition(
        resolve_boot(FIRMWARE), ffboot, storage_profile='profile',
        camera_settings={'setup': 'done', 'language': 'en'})
    with make_board(definition, assets) as board:
        board.set_execution_policy('exact')
        facts = json.loads(stock_facts.firmware_file(registry.load(FIRMWARE), 'facts.json').read_text())['facts']
        camera = Camera(board, facts, options['xpp_adc']['samples'], symbols)
        # REC (ui_mode 3) before any key: a press before it is dropped.
        for _ in range(90):
            if camera.byte('ui_mode') == 3:
                break
            camera.run(20_000_000)
        assert camera.byte('ui_mode') == 3, 'REC not reached'
        camera.run(200_000_000)
        camera.native.focus_manual()
        camera.run(50_000_000)
        yield camera


def _open_menu(camera):
    camera.press('EXE_M', after=40_000_000)
    camera.until(lambda: camera.menu().depth == 1 and camera.menu().row_count > 0,
                 'Focal page')
    camera.until(lambda: camera.model()['ready'] == 1, 'menu model')
    # The page's first layout publishes the focused row's anchor, which the
    # option popover attaches to.
    camera.run(400_000_000)


def _focus_row(camera, row):
    for _ in range(24):
        current = camera.menu().focused_index
        if current == row:
            return
        camera.press('DOWN' if current < row else 'UP', after=60_000_000)
        camera.run(60_000_000)
    raise AssertionError(('focus', row, camera.menu()))


@pytest.mark.ninja_build(STOCK)
def test_image_size_stock_picker_runs_in_focal(tmp_path):
    ffboot, symbols = _card(STOCK, tmp_path, 'stock-card')
    with _camera(ffboot, symbols) as camera:
        _open_menu(camera)
        model = camera.model()
        assert model['labels'][0] == 'IMAGE SIZE', model['labels'][:3]
        assert model['values'][0], model['values'][:3]
        assert camera.stored() == dict(pixel=(0, 1), bank=(0, 1)), camera.stored()

        # Stock's size table has text captions, so Focal runs its own nine-row
        # list, focused on the stored L 3:2 combination.
        _focus_row(camera, 0)
        camera.press('EXE_M', after=40_000_000)
        camera.run(330_000_000)
        state = camera.menu()
        assert camera.probe()[FOCAL_HIDDEN] == 0, 'Focal runs the stock size list'
        assert state.picker and list(state.option_keys[:state.options_listed]) == [1, 2, 3, 5, 6, 7, 9, 10, 11]
        assert state.option_index == 0, 'focus on the stored L 3:2 combination'

        # The next combination (L 16:9) applies to stock's property and bank.
        camera.press('DOWN', after=40_000_000)
        camera.run(100_000_000)
        camera.press('EXE_M', after=40_000_000)
        camera.run(400_000_000)
        assert camera.stored() == dict(pixel=(0, 2), bank=(0, 2)), camera.stored()
