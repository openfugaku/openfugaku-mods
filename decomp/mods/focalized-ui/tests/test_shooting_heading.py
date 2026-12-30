"""Compare the production heading policy with the stock renderer's ARM bytes.

Only the pure selector is host-compiled. The stock renderer runs without a mod
payload, so this comparison needs no release or runtime image build.
"""
import ctypes
from pathlib import Path
import struct

from decomp.tools import build
from tools.ctest.ninja import HostBuilder, HostLink, HostObject
from tools.emulator.prepare.harness import FirmwareHarness


ROOT = Path(__file__).resolve().parents[4]


def test_exposure_heading_matches_stock_for_every_mode_and_menu_variant(tmp_path):
    library = HostBuilder(ROOT, build_root=tmp_path).build_library(HostLink(
        'shooting-heading', (HostObject(Path(__file__).with_name('shooting_heading.c'),
                                       flags=('-std=c99', '-fPIC')),)))
    policy = ctypes.CDLL(str(library)).heading_resource
    policy.argtypes = (ctypes.c_uint, ctypes.c_uint)
    policy.restype = ctypes.c_uint
    symbols = build.read_symbols('app')
    h = FirmwareHarness(firmware='x70-110', ram_fixture=(), sections=('kernel0', 'section4', 'section5', 'overlay48'))
    try:
        ui = h.alloc(4, data=bytes(4))
        parameters = h.alloc(0xe340, data=bytes(0xe340))
        h.write(symbols['ov48_ui'], struct.pack('<I', ui))
        h.write(symbols['ov48_parameters'], struct.pack('<I', parameters))
        resources = []
        for name, value in [('overlay_mode_has_panel_header', 0),
                            ('overlay_lookup_width', 0x38),
                            ('overlay_set_palette_components', 0)]:
            h.stub(symbols[name], value, label='Stock heading renderer presentation boundary: ' + name)
        h.stub(symbols['overlay_draw_grid_resource'], lambda c: resources.append(c.arg(2)) or 0,
               label='Observe stock 0x01a0968c resource, event 1 / setting 0x166')
        request = h.alloc(64, data=struct.pack('<16I', 1, 0x166, *([0] * 14)))
        for variant in (0, 4, 5, 6, 7):
            h.write(parameters + 0xe33c, struct.pack('<I', variant))
            for mode in range(65):
                h.write(ui, struct.pack('<I', mode))
                resources.clear()
                result = h.call(0x01a0968c, (request,), max_instructions=100_000)
                assert result['returned'] and result['return_value'] == 1, result
                assert len(resources) == 1
                assert policy(mode, variant) == resources[0], (mode, variant)
    finally:
        h.board.close()
