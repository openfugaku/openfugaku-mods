"""lib/osd-raster on the X-T20 graph board (../raster.c), through FujiMod's live-view word: a
strict boot of the fujimod mod to REC with the overlay on from the start, and FujiMod's overlay
queues its RLE brand and glyphs. Its image paint is the first fill paint after boot, before any
write to the solid color register 0x185, which only solid paints read.
Each descriptor is decoded once into the arena; the decoded brand equals the PNG's A,B,G,R
pixels; the brand's opaque pixels are drawn white at fujimod_live_brand_at. Emulator evidence only.

Observed (2026-11-08, FujiMod 8070f857, host GPU renderer): ten descriptors decoded (4484 arena
words), the decoded brand equals the PNG, and all 880 of the brand's opaque pixels land on white
at (5, 14)."""
import json
import struct
from pathlib import Path

import pytest

from tools import firmware_registry as registry

HERE = Path(__file__).resolve().parent
MODS = HERE.parents[3]
from decomp.mods.lib.menu.xpp.tests.xt20_camera import Camera, FIRMWARE, available  # noqa: E402
from tools import stock_facts

SETTINGS = 'FUJIMOD/SETTINGS.JSN'
ON = json.dumps({'dev_tools': {'build_overlay': True, 'overlay_rendering': 'compositor'}}).encode()
DECODED = 16                            # struct decoded: raster, width, height, offset


def read(board, address, size):
    return bytes(board.read_physical(address, size))


def local_symbol(elf, name):
    """A static's address from the linked mods.elf (the manifest lists globals only)."""
    from elftools.elf.elffile import ELFFile
    with open(elf, 'rb') as handle:
        table = ELFFile(handle).get_section_by_name('.symtab')
        return next(symbol['st_value'] for symbol in table.iter_symbols() if symbol.name == name)


@pytest.mark.timeout(1800, method='thread')
def test_fujimods_rle_word_is_decoded_once_and_drawn(tmp_path):
    reason = available()
    if reason is not None:
        pytest.skip(reason)
    from decomp.tools.modassets import load_png
    from decomp.tools import mod_ninja_xpp
    from tools.sd_boot import xpp_mods
    build = mod_ninja_xpp.build(mod_ninja_xpp.Request((MODS / 'fujimod',), target=FIRMWARE, region='located-0'))
    manifest = json.loads((build / 'manifest.json').read_text())
    xpp_mods.compose_card(FIRMWARE, build, tmp_path / 'card')
    from decomp.mods.lib.menu.xpp.tests.xt20_camera import boot_seeded
    board, options = boot_seeded((tmp_path / 'card/ffboot.bin').read_bytes(), {SETTINGS: ON})
    try:
        facts = json.loads(stock_facts.firmware_file(registry.load(FIRMWARE), 'facts.json').read_text())['facts']
        cam = Camera(board, facts, options['xpp_adc']['samples'])
        symbols = {name: int(value, 16) for name, value in manifest['symbols'].items()}
        enabled = local_symbol(tmp_path / 'build' / 'mods.elf', 'build_overlay_enabled')
        cam.run(400_000_000)
        assert cam.word(enabled) == 1
        cam.fresh_frame(600_000_000)
        cam.fresh_frame(300_000_000)
        count = cam.word(symbols['x70_osd_raster_decoded_count'])
        entries = [struct.unpack('<4I', read(board, symbols['x70_osd_raster_decoded'] + DECODED * i, DECODED))
                   for i in range(count)]
        rasters = [entry[0] for entry in entries]
        assert count >= 2 and len(set(rasters)) == count, entries      # each descriptor once
        brand = next(entry for entry in entries if entry[0] == symbols['fujimod_brand_raster'])
        width, height, pixels = load_png(MODS / 'fujimod' / 'assets' / 'brand.png', (255, 255, 255, None))
        assert brand[1:3] == (width, height)
        assert read(board, symbols['x70_osd_raster_arena'] + 4 * brand[3], len(pixels)) == pixels
        used = cam.word(symbols['x70_osd_raster_arena_used'])
        assert used == sum(entry[1] * entry[2] for entry in entries)

        x, y = struct.unpack('<2h', read(board, symbols['fujimod_live_brand_at'], 4))
        opaque = [(i % width, i // width) for i in range(width * height) if pixels[4 * i] == 255]
        white = sum(1 for dx, dy in opaque if min(cam.pixel(x + dx, y + dy)) >= 240)
        cam.save(tmp_path / 'live.png')
        print('decoded', count, 'arena words', used, 'brand at', (x, y), 'white', white, '/', len(opaque))
        assert white == len(opaque), (white, len(opaque), tmp_path / 'live.png')
    finally:
        board.close()
