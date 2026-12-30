"""Native allocator and shared lifetime API; no installer rollback or camera IO."""
import hashlib
import importlib.util
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

import pytest

from tools import firmware_registry as registry
from tools import stock_facts


@pytest.mark.parametrize('enabled', [False, True], ids=['no-provider', 'native-provider'])
@pytest.mark.requires_mod_image
def test_native_heap_lifetime(enabled):
    from emulator.boards.boot_profile import resolve_boot
    from fujimod.emulator.board import make_board
    from tools.emulator.prepare.xpp import card_definition
    from tools.sd_boot.xpp_mods import compose_card

    root = registry.ROOT
    parent = root / 'decomp/mods/lib/lifetime/out/tests'
    parent.mkdir(parents=True, exist_ok=True)
    output = Path(tempfile.mkdtemp(prefix='native-heap-', dir=parent))
    build = output / 'build'
    probe = Path(__file__).parent / ('enabled' if enabled else 'disabled')
    subprocess.run([sys.executable, str(root / 'decomp/tools/mod.py'), 'build',
        '--target', 'xt20-211', '--mod', str(probe), '--mode', 'image',
        '--out', str(build)], cwd=root, check=True, timeout=45)
    compose_card('xt20-211', build, output / 'sd-card')
    manifest = json.loads((build / 'manifest.json').read_text())
    address = int(manifest['symbols']['FM_heapProbe'], 0)
    ffboot = (output / 'sd-card/ffboot.bin').read_bytes()
    definition, assets, options = card_definition(resolve_boot('xt20-211'), ffboot,
        storage_profile='profile', camera_settings={'setup': 'done', 'language': 'en'})
    with make_board(definition, assets) as board:
        board.set_execution_policy('exact')
        for _ in range(15):
            board.run(10_000_000)
            board.native.take_frames()
            assert board.failure is None, board.failure
        helper_path = root / 'decomp/mods/lib/menu/xpp/tests/xt20_camera.py'
        spec = importlib.util.spec_from_file_location('heap_xt20_camera', helper_path)
        helper = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(helper)
        facts = json.loads(stock_facts.firmware_file(registry.load('xt20-211'), 'facts.json').read_text())['facts']
        camera = helper.Camera(board, facts, options['xpp_adc']['samples'])
        camera.press('DOWN', after=30_000_000)
        state = struct.unpack('<20I', board.read_physical(address, 80))
        report = dict(scope='single native UI-task heap/lifetime API', enabled=enabled,
            state=state, instructions=board.instructions, ffboot_sha256=hashlib.sha256(ffboot).hexdigest(),
            firmware_sha256=manifest['firmware_sha256'], installer_rollback='UNCHECKED')
        (output / 'receipt.json').write_text(json.dumps(report, indent=2) + '\n')
        assert state[0] == 1 and state[1] == enabled and state[2] == 0, report
        if not enabled:
            assert state[3] == state[16] == 0 and state[18] == 1, report
        else:
            assert state[3:9] == (1, 1, 0, 1, 1, 1), report
            assert state[9:18] == (1, 2, 1, 0, 1, 1, 0, 0, 1), report
        assert state[19] == 532732, report
        board.run(10_000_000)
        board.native.take_frames()
        assert board.failure is None, board.failure
