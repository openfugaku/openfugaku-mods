"""X-T20 native captures with the same developed plane feeding all three JPEGs."""
import io
import json
import re

import numpy as np
import pytest
from PIL import Image

from decomp.tools import mod_ninja
from decomp.mods.film_grain.xpp.tests.effects_board import available_reason, boot_camera, mod_word
from decomp.mods.lib.encoder.tests.jpeg_parts import preview, segments, thumbnail
from decomp.mods.film_grain.xpp.tests.test_combined_still import StillWitness
from decomp.mods.film_grain.xpp.tests.test_film_effects_still import shoot
from tools.sd_boot import xpp_availability, xpp_mods

SPECS = (
    'color-chrome', 'clarity', 'halation', 'light-leaks', 'film-borders',
    'date-stamp', 'jpeg-max',
)
REQUEST = mod_ninja.Request(tuple(str(xpp_availability.build_directory(name, 'xt20-211'))
                                  for name in SPECS), target='xt20-211', mode='image')
SETTINGS = {
    'color-chrome': {'effect': 'strong'},
    'clarity': {'state': 'on', 'strength': 5},
    'halation': {'strength': 'ultra'},
    'light-leaks': {'leaks': 'high', 'random': 'off', 'expired': 'on'},
    'film-borders': {'borders': 'on', 'style': 'thin'},
    'date-stamp': {'on': 'on'},
    'stock_choices': {'current': {'values': [{'setting': 'image_quality', 'value': 'ultra_fine'}]}},
}
EFFECT_COUNTERS = ('color_chrome_shots', 'clarity_shots', 'halation_shots',
                   'light_leaks_shots', 'borders_shots', 'date_stamp_shots')
# The stock 3:2 picture is letterboxed in 320x240, then the thumbnail is
# resized from that canvas. Round the 6.5-row thumbnail inset to seven rows.
PICTURE_WINDOWS = ((0, 13, 320, 226), (0, 7, 160, 114))


def without_capture_time(data):
    exif, = [(offset, size) for marker, offset, size in segments(data)
             if marker == 0xe1 and data[offset:offset + 6] == b'Exif\0\0']
    offset, size = exif
    end = offset + size
    app1, count = re.subn(rb'\d{4}:\d{2}:\d{2} \d{2}:\d{2}:\d{2}', b'0' * 19, data[offset:end])
    assert count > 0
    return data[:offset] + app1 + data[end:]


def capture(tmp_path_factory, tag, ffboot, symbols, settings=None):
    card_files = {'FUJIMOD/SETTINGS.JSN': json.dumps(settings).encode()} if settings else None
    camera = boot_camera(tmp_path_factory, tag, ffboot=ffboot, card_files=card_files)
    camera.symbols.update(symbols)
    try:
        camera.run(400_000_000)
        if settings:
            with StillWitness(camera) as witness:
                data = shoot(camera, tag)
            event, = witness.events
            assert event['resize'] and event['reserved'] == [mod_word(camera, 'xpp_still_arena_bytes')]
            assert event['allocated'] == [] and event['released'] == []
            assert event['arena'] == camera.symbols['xpp_still_cached_arena']
            print(f"Effects: {event['instructions']} guest instructions, {event['virtual_ms']} virtual ms, "
                  f"{mod_word(camera, 'xpp_still_arena_bytes')} arena bytes")
        else:
            data = shoot(camera, tag)
        counters = {name: mod_word(camera, name) for name in (
            *EFFECT_COUNTERS, 'FM_XppStill_sharedRuns', 'FM_XppStill_sharedEncodes',
            'xpp_still_mains', 'xpp_still_begins', 'xpp_still_walks', 'jpeg_max_encodes',
        ) if name in symbols}
        return data, counters
    finally:
        camera.board.close()


def pixels(image):
    return np.asarray(image, dtype=np.int16)


@pytest.mark.skipif(available_reason() is not None, reason='needs X-T20 inputs and toolchain')
@pytest.mark.ninja_build(REQUEST)
@pytest.mark.timeout(400, method='thread')
@pytest.mark.slow
def test_graph_still_preview_and_exif_thumbnail(tmp_path_factory):
    build = mod_ninja.build(REQUEST)
    manifest = json.loads((build / 'manifest.json').read_text())
    assert all(item['available'] for item in manifest['availability'])
    symbols = {name: int(value, 16) for name, value in manifest['symbols'].items()}
    root = tmp_path_factory.mktemp('xt20-secondary-card')
    xpp_mods.compose_card('xt20-211', build, root / 'card')
    card = (root / 'card' / 'ffboot.bin').read_bytes()
    stock, _ = capture(tmp_path_factory, 'secondary-stock', xpp_mods.stock_image('xt20-211'), {})
    off, off_counters = capture(tmp_path_factory, 'secondary-off', card, symbols)
    assert without_capture_time(off) == without_capture_time(stock)
    assert off_counters == dict.fromkeys(off_counters, 0) | {'xpp_still_mains': 1, 'xpp_still_begins': 3}

    on, counters = capture(tmp_path_factory, 'secondary-on', card, symbols, SETTINGS)
    assert all(counters[name] == 1 for name in (
        *EFFECT_COUNTERS, 'FM_XppStill_sharedRuns', 'FM_XppStill_sharedEncodes',
        'xpp_still_mains', 'jpeg_max_encodes',
    )), counters
    assert counters['xpp_still_begins'] == counters['xpp_still_walks'] == 3
    with Image.open(io.BytesIO(on)) as main_on, Image.open(io.BytesIO(off)) as main_off:
        assert main_on.size == main_off.size == (6000, 4000)
        assert all(set(table) == {1} for table in main_on.quantization.values())
        for extract, window, size in zip((preview, thumbnail), PICTURE_WINDOWS, ((320, 240), (160, 120))):
            with Image.open(io.BytesIO(extract(on))) as image_on, Image.open(io.BytesIO(extract(off))) as image_off:
                assert image_on.size == image_off.size == size
                assert any(set(table) != {1} for table in image_on.quantization.values())
                actual_on, actual_off = (image.convert('RGB').crop(window) for image in (image_on, image_off))
                expected_on, expected_off = (image.convert('RGB').resize(actual_on.size, Image.Resampling.BOX)
                                              for image in (main_on, main_off))
                pixels_on, pixels_off = pixels(actual_on), pixels(actual_off)
                expected = pixels(expected_on)
                mae = np.abs(pixels_on - expected).mean()
                effect_delta_mae = np.abs((pixels_on - pixels_off) - (expected - pixels(expected_off))).mean()
                print(f'{size}: RGB MAE {mae:.3f}, effect delta MAE {effect_delta_mae:.3f}')
                assert mae < 12
                assert effect_delta_mae < 10
                # The modified small picture must explain the processed main
                # better than leaving the stock preview or thumbnail in place.
                assert mae < np.abs(pixels_off - expected).mean()
