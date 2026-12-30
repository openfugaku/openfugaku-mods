"""Two private GLES bands travel through the stock X-T20 copy queue."""
from dataclasses import replace
import json
from pathlib import Path
import struct
from tempfile import TemporaryDirectory

import pytest

from decomp.tools import mod_ninja_xpp
from emulator.boards.boot_profile import resolve_boot
from fujimod.emulator.board import make_board
from tools.emulator.prepare.xpp import card_definition
from tools.firmware_registry import ROOT
from tools.sd_boot.xpp_mods import compose_card


BUILD = mod_ninja_xpp.Request((Path(__file__).parent / 'copy-engine-probe',), target='xt20-211')
SIMD_BUILD = replace(BUILD, defines=('FM_TILES_RESOLVE_SIMD',))
pytestmark = pytest.mark.timeout(150)
BAND_BYTES = 1024 * 8 * 4


@pytest.mark.parametrize('request_spec', [
    pytest.param(BUILD, marks=pytest.mark.ninja_build(BUILD), id='stock-copy'),
    pytest.param(SIMD_BUILD, marks=pytest.mark.ninja_build(SIMD_BUILD), id='simd-resolve'),
])
def test_stock_copy_engine_exports_only_the_selected_bands(request_spec):
    build = mod_ninja_xpp.build(request_spec)
    manifest = json.loads((build / 'manifest.json').read_text())
    address = int(manifest['symbols']['FM_copy_probe'], 0)
    output = ROOT / 'out/firmware/xpp-copy-engine'
    output.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=output) as directory:
        card = Path(directory) / 'sd-card'
        compose_card('xt20-211', build, card)
        definition, assets, _ = card_definition(
            resolve_boot('xt20-211'), (card / 'ffboot.bin').read_bytes(),
            storage_profile='profile', camera_settings={'setup': 'done', 'language': 'en'},
        )

    copy_base = 0xfff88c00
    with make_board(definition, assets) as board:
        board.set_execution_policy('exact')
        board.native.transaction_watch_begin([(copy_base, copy_base + 0x1c)], 10_000)
        for _ in range(40):
            board.run(10_000_000)
            board.native.take_frames()
            assert board.failure is None, board.failure
            state = struct.unpack('<14I', board.read_physical(address, 56))
            if state[0] >= 2:
                break
        transactions = json.loads(board.native.transaction_watch_end())['transactions']
        if request_spec == SIMD_BUILD:
            resolve_probe = int(manifest['symbols']['FM_resolve_probe'], 0)
            lcd_probe = int(manifest['symbols']['FM_resolve_lcd_probe'], 0)
            (resolved,) = struct.unpack('<I', board.read_physical(resolve_probe, 4))
            (lcd_resolved,) = struct.unpack('<I', board.read_physical(lcd_probe, 4))
            assert resolved == 256 * 256 + 1, resolved
            assert lcd_resolved == 2 * (1024 * 96 + 1), lcd_resolved

    assert state[0] == 2 and state[1] == state[11] == 0, state
    assert state[4] == state[6] == 0 and state[12] == 0xfffffff7, state
    assert state[9] == state[10] == 0xa5a5a5a5, state

    # Equal-shape readback keeps the A,B,G,R bytes of each selected row.
    assert state[5] == 0x3fbf7fff and state[7] == 0xbf7f3fff, state
    assert state[8] == state[13] == 0x7f3fbfff, state
    source, destination = state[2:4]
    words = {}
    copies = []
    for item in transactions:
        if item['operation'] != 'write':
            continue
        offset = item['address'] - copy_base
        words[offset] = item['value']
        if offset == 0x18 and item['value'] == 1:
            if destination <= words.get(0x04, 0) < destination + 4 * BAND_BYTES:
                copies.append((words[0x00], words[0x04], words[0x08], words[0x0c], words[0x10]))
    shape = (8 << 16) | 1024
    assert copies == [
        (source + 2 * BAND_BYTES, destination + BAND_BYTES, shape, shape, 1),
        (source + BAND_BYTES, destination + 2 * BAND_BYTES, shape, shape, 1),
    ]
