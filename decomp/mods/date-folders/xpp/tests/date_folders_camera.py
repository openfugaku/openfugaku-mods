"""Session camera for the date-folders X-T20 prototype tests.

The camera and key input are the aspect-ratio X-T20 tests' `Camera`
(`decomp/mods/lib/menu/xpp/tests/xt20_camera.py`), whose press timing is the
one the library's SAVE DATA SET-UP test uses. This module only adds what these
tests need: a card seeded before boot, memory helpers, the setting variable and
a card listing. Menu navigation helpers live in the test module.
"""
import json
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[5]
from tools import firmware_registry as registry  # noqa: E402

FIRMWARE = 'xt20-211'
MOD = Path(__file__).resolve().parents[1]
SETTINGS = {'setup': 'done', 'language': 'en'}
CARD = dict(label='CAMERA', partition_start=8192, sectors_per_cluster=64,
            sectors=0x1000000, max_dirty_sectors=131072)
POLL_COUNTER = 0xfdb034
JPEG = bytes.fromhex('ffd8ffe000104a46494600010100000100010000ffd9')


def available():
    try:
        from tools.sd_boot import xpp_test_inputs
        return xpp_test_inputs.missing()
    except Exception as error:   # noqa: BLE001 - any missing input skips
        return str(error)


from decomp.mods.lib.menu.xpp.tests.xt20_camera import Camera as BaseCamera  # noqa: E402
from tools import stock_facts


class Camera(BaseCamera):
    """The aspect-ratio Camera (keys and timing) with this task's helpers."""

    def __init__(self, board, options, symbols):
        facts = json.loads(stock_facts.firmware_file(registry.load(FIRMWARE), 'facts.json').read_text())['facts']
        super().__init__(board, facts, options['xpp_adc']['samples'])
        self.symbols = symbols

    # ---- memory ------------------------------------------------------------------------
    def bytes(self, address, length):
        return bytes(self.board.read_physical(address, length))

    def set_word(self, address, value):
        self.board.write_physical(address, (value & 0xffffffff).to_bytes(4, 'little'))

    @property
    def enabled(self):
        return self.word(self.symbols['save_data_date_folders'])

    def set_enabled(self, value):
        self.set_word(self.symbols['save_data_date_folders'], value)

    def wait_mode(self, name, limit=700_000_000):
        facts = json.loads(stock_facts.firmware_file(registry.load(FIRMWARE), 'facts.json').read_text())['facts']
        mode, modes = facts['ui_mode']['value'], facts['ui_modes']['value']
        start = self.board.instructions
        while self.board.read_memory(mode, 1, 0)[0] != modes[name]:
            if self.board.instructions - start > limit:
                return False
            self.run(10_000_000)
        return True

    # ---- card --------------------------------------------------------------------------
    def files(self):
        import json as _json
        from fujimod._native.emulator import NativeError
        try:
            tree = _json.loads(self.board.native.card_tree('sd'))
        except NativeError:
            return []
        def walk(rows):
            for row in rows:
                yield row['path']
                yield from walk(row.get('children', []))
        return sorted(walk(tree.get('entries', [])))

    def shoot(self):
        """BaseCamera.shoot returns the JPEG bytes; the tests compare card paths."""
        super().shoot()
        return [self.last_photo]


def build_card(root, files, *, stock=False):
    from decomp.tools import mod_ninja_xpp
    from tools.sd_boot import xpp_mods
    from fujimod.emulator.board import make_board
    from emulator.boards.boot_profile import resolve_boot
    from tools.emulator.prepare.xpp import card_definition
    from fujimod._native.emulator import normalize_card_files
    root = Path(root)
    if stock:
        from fujimod import recovery
        source = registry.source_path(registry.load(FIRMWARE)).read_bytes()
        ffboot = recovery.build(FIRMWARE, source)['ffboot.bin']
        manifest, symbols = None, {}
    else:
        build = mod_ninja_xpp.build(mod_ninja_xpp.Request((MOD,), target=FIRMWARE, region='located-0'))
        manifest = json.loads((build / 'manifest.json').read_text())
        xpp_mods.compose_card(FIRMWARE, build, root / 'card')
        ffboot = (root / 'card/ffboot.bin').read_bytes()
        symbols = {name: int(value, 16) for name, value in manifest['symbols'].items()}
    definition, assets, options = card_definition(
        resolve_boot(FIRMWARE), ffboot, storage_profile='profile', camera_settings=SETTINGS)
    board = make_board(definition, assets)
    board.set_execution_policy('exact')
    board.native.card_format('sd', json.dumps(CARD),
                             dict(normalize_card_files([(name, data) for name, data in files.items()])))
    return board, options, symbols, manifest
