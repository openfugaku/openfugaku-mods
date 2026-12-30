"""Develop a native FINE+RAW exposure with the X-T20 still effects."""
from contextlib import nullcontext
from io import BytesIO
import json
import re

import numpy as np
from PIL import Image
import pytest

from decomp.tools import mod_ninja
from emulator.viewer.xpp.walkthrough import XppCamera
from tools.sd_boot import xpp_mods
from tools.walkthroughs.inventory import Inventory
from tools.walkthroughs.stock.inventory import StockInventory

from decomp.mods.film_grain.xpp.tests.effects_board import available_reason
from decomp.mods.lib.encoder.tests.jpeg_parts import preview, segments

FIRMWARE = 'xt20-211'
REQUEST = mod_ninja.Request(
    ('decomp/mods/clarity', 'decomp/mods/film-borders/xpp'),
    target=FIRMWARE, mode='image',
)
SETTINGS = {
    'clarity': {'state': 'on', 'strength': 5},
    'film-borders': {'borders': 'on', 'style': 'thin'},
}
EFFECTS = ('clarity', 'borders')


class Recording:
    def __init__(self):
        self.report = {}

    def action(self):
        return nullcontext()

    def input(self, *_):
        pass

    def frame(self, *_):
        pass


def without_capture_time(data):
    (offset, length), = [(offset, length) for marker, offset, length in segments(data)
                         if marker == 0xe1 and data[offset:offset + 6] == b'Exif\0\0']
    end = offset + length
    app1, count = re.subn(rb'\d{4}:\d{2}:\d{2} \d{2}:\d{2}:\d{2}', b'0' * 19, data[offset:end])
    assert count
    return data[:offset] + app1 + data[end:]


def shoot_and_develop(inventory, output, *, settings=None, ffboot=None):
    files = {'FUJIMOD/SETTINGS.JSN': json.dumps(settings).encode()} if settings else None
    camera = XppCamera(inventory, output, catalog=inventory.camera_catalog, card_files=files, ffboot=ffboot)

    def word(symbol):
        return camera.word(camera.symbols[symbol])

    try:
        if settings:
            camera.wait_until(lambda: all(word(name) for name in (
                'clarity_value', 'borders_enabled')),
                'the still settings from the SD card')
        camera.guide = Recording()
        raw = camera.take_raw_photo()
        assert raw['dimensions'] == raw['jpeg']['dimensions'] == (6000, 4000)
        rec = camera.photo_store.get(raw['jpeg']['path']).payload
        if settings:
            assert [word(f'{effect}_shots') for effect in EFFECTS] == [1, 1]
        instructions, ticks = camera.board.instructions, camera.board.virtual_ticks
        photo = camera.develop_raw_photo(raw=raw)
        print(f'Native conversion workflow: {camera.board.instructions - instructions} instructions, '
              f'{(camera.board.virtual_ticks - ticks) / camera.ticks_per_second:.3f} virtual seconds')
        assert photo['path'] != raw['jpeg']['path']
        assert photo['dimensions'] == (6000, 4000)
        requests = photo['compression_requests']
        assert {(row['width'], row['height']) for row in requests} >= {(160, 120), (320, 240), (6000, 4000)}
        assert all(row['mode'] == camera.catalog.modes['play'] for row in requests)
        if inventory.manifest['mode'] == 'image':
            assert word('xpp_still_mains') == 1
            assert word('xpp_still_arena_failed') == 0
            assert word('xpp_still_aborted') == 0
            assert word('xpp_effect_arena') == 0
            if settings:
                # RAW CONVERSION runs in PLAY: its arena is a stock graphics-pool lease
                # (decomp/mods/lib/spare-memory/xpp/README.md, pool 0x03e4d000..0x0484d000),
                # never the REC cached block that stock's PLAY decoder range covers.
                arena = word('xpp_still_arena_last')
                assert arena != camera.symbols['xpp_still_cached_arena'], hex(arena)
                assert 0x03e4d000 <= arena < 0x0484d000, hex(arena)
            assert [word(f'{effect}_shots') for effect in EFFECTS] == [2 if settings else 0] * 2
            if settings:
                assert [word(f'{effect}_last_status') for effect in EFFECTS] == [0, 0]
                # One walk is one provider begin (lib/still-passes picture.c): per encode,
                # CLARITY settle+rows stage (2) + BORDERS
                # settle+two stages (3) = 5. The counter holds the last encode's count.
                assert word('xpp_still_walks') == 5
        converted = camera.photo_store.get(photo['path']).payload
        thumbnail, = [row for row in photo['previews'] if row['kind'] == 'exif-thumbnail']
        start = thumbnail['offset']
        return rec, converted, converted[start:start + thumbnail['bytes']]
    finally:
        camera.board.close()


def statistics(data):
    with Image.open(BytesIO(data)) as image:
        luma = np.asarray(image.convert('L'), dtype=np.float32)
    # RAW development shifts the bars horizontally. Locate the yellow/cyan
    # boundary in each encode before comparing the nearby luma levels.
    transition = luma[330:600, 1450:1770].mean(axis=0)
    edge = int(np.abs(np.diff(transition)).argmax())
    contrast = transition[edge - 45:edge - 15].mean() - transition[edge + 16:edge + 46].mean()
    edges = np.concatenate((luma[:8].ravel(), luma[-8:].ravel(),
                            luma[:, :8].ravel(), luma[:, -8:].ravel()))
    return np.array([contrast, edges.mean()])


def right_edge(data, size):
    with Image.open(BytesIO(data)) as image:
        assert image.size == size
        luma = np.asarray(image.convert('L'))
    return luma[size[1] * 2 // 3:size[1] * 3 // 4, -1].mean()


@pytest.mark.skipif(available_reason() is not None, reason='needs X-T20 inputs and toolchain')
@pytest.mark.ninja_build(REQUEST)
@pytest.mark.timeout(650, method='thread')
@pytest.mark.slow
def test_graph_raw_conversion_runs_still_effects(tmp_path):
    inventory = Inventory(mod_ninja.build(REQUEST))
    stock = StockInventory(FIRMWARE)
    stock_rec, stock_converted, _ = shoot_and_develop(
        stock, tmp_path / 'stock', ffboot=xpp_mods.stock_image(FIRMWARE))
    off_rec, off_converted, off_thumb = shoot_and_develop(inventory, tmp_path / 'off')
    assert without_capture_time(off_rec) == without_capture_time(stock_rec)
    assert without_capture_time(off_converted) == without_capture_time(stock_converted)
    print('Full byte parity with stock', off_rec == stock_rec, off_converted == stock_converted)
    on_rec, on_converted, on_thumb = shoot_and_develop(inventory, tmp_path / 'on', settings=SETTINGS)
    for name, data in (('off-rec', off_rec), ('off-converted', off_converted),
                       ('on-rec', on_rec), ('on-converted', on_converted)):
        (tmp_path / f'{name}.jpg').write_bytes(data)
    deltas = []
    for label, off, on in (('REC', off_rec, on_rec), ('RAW CONVERSION', off_converted, on_converted)):
        before, after = statistics(off), statistics(on)
        print(label, 'local contrast, edge levels', before, '→', after)
        assert after[0] > before[0] + 2
        assert after[1] < 16 < before[1]
        deltas.append(after - before)
    # Both full-resolution encodes carry the same look on the same scene.
    np.testing.assert_allclose(deltas[1], deltas[0], rtol=0.25, atol=0.3)
    for size, off, on in (((320, 240), preview(off_converted), preview(on_converted)),
                          ((160, 120), off_thumb, on_thumb)):
        off_edge, on_edge = right_edge(off, size), right_edge(on, size)
        print(size, 'right edge luma', off_edge, '→', on_edge)
        assert on_edge < off_edge - 30
