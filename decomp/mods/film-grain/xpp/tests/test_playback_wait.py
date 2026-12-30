"""The X-T20 displays the native clock mark while PLAY waits for still effects."""
import json
from dataclasses import replace

import pytest
from PIL import Image

from decomp.tools import mod_ninja
from emulator.viewer.xpp.walkthrough import LCD, STEP, XppCamera
from tools.emulator.prepare.card import CardFiles
from tools.walkthroughs.inventory import Inventory

from decomp.mods.film_grain.xpp.tests.effects_board import available_reason
from decomp.mods.film_grain.xpp.tests.test_combined_still import REQUEST


BUILD = replace(REQUEST, options=(('fujimod', (('FM_BUILD_OVERLAY_DEFAULT', 1),)),))
SETTINGS = {
    'color-chrome': {'effect': 'weak'},
    'halation': {'strength': 'weak'},
    'mist': {'grade': '1/8'},
    'dev_tools': {'build_overlay': True},
}
STILL_EFFECTS = ('color_chrome_effect', 'halation_strength', 'mist_grade')
EFFECT_SHOTS = ('color_chrome_shots', 'halation_shots', 'mist_shots')

# The eight solid 7x7 cells and eight grays observed in stock LCD scanout
# while its clock mark is visible. Animation rotates the colors around the center.
CLOCK_MARK_ORIGINS = [(x, y) for y in (226, 237, 248) for x in (346, 357, 368)
                      if (x, y) != (357, 237)]
CLOCK_MARK_LEVELS = {25, 55, 60, 80, 100, 140, 160, 170}


def scanout(camera, tick):
    camera.board.run_until(tick)
    assert camera.board.failure is None
    for output, sequence, width, height, rgba in camera.board.native.take_frames():
        camera._frames[output] = (sequence, width, height, bytes(rgba), camera.board.virtual_ticks)
    return camera._frames[LCD]


def mark_phase(frame):
    _, width, _, rgba, _ = frame
    levels = []
    for x, y in CLOCK_MARK_ORIGINS:
        start = (y * width + x) * 4
        level = rgba[start]
        expected = bytes((level,) * 3)
        for row in range(7):
            offset = start + row * width * 4
            if any(rgba[p:p + 3] != expected for p in range(offset, offset + 28, 4)):
                return None
        levels.append(level)
    return tuple(levels) if set(levels) == CLOCK_MARK_LEVELS else None


def logo_pixels(frame):
    _, width, _, rgba, _ = frame
    return sum(rgba[i:i + 3] == b'\xff\xff\xff' for y in range(5, 40)
               for i in range(y * width * 4, (y * width + 260) * 4, 4))


@pytest.mark.skipif(available_reason() is not None, reason='needs X-T20 inputs and toolchain')
@pytest.mark.ninja_build(BUILD)
@pytest.mark.timeout(240, method='thread')
@pytest.mark.slow
def test_playback_shows_native_clock_mark_during_still_effects(tmp_path):
    build = mod_ninja.build(BUILD)
    inventory = Inventory(build)
    assert all(row['available'] for row in inventory.manifest['availability'])
    symbols = {name: int(address, 16) for name, address in inventory.manifest['symbols'].items()}
    camera = XppCamera(inventory, tmp_path, catalog=inventory.camera_catalog,
                       card_files={'FUJIMOD/SETTINGS.JSN': json.dumps(SETTINGS).encode()})
    board = camera.board
    card = CardFiles.for_board(board)
    try:
        start = board.virtual_ticks
        hertz = camera.ticks_per_second
        for elapsed in range(1, 21):
            scanout(camera, start + elapsed * hertz)
            if all(camera.word(symbols[name]) for name in STILL_EFFECTS):
                break
        else:
            pytest.fail('Still effects did not load from the SD card')

        camera._run(100 * STEP)
        assert logo_pixels(camera._frames[LCD])
        camera._gpio(camera._lines['shutter_half'], False)
        camera._run(25 * STEP)
        camera._gpio(camera._lines['shutter_full'], False)
        camera._run(30 * STEP)
        camera._gpio(camera._lines['shutter_full'], True)
        camera._gpio(camera._lines['shutter_half'], True)
        assert mark_phase(camera._frames[LCD]) is None
        initial_revision = card.state()['revision']
        started = board.virtual_ticks
        camera._gpio(camera._lines['playback'], False)

        phases = set()
        record, playback = (camera.catalog.modes[name] for name in ('record', 'play'))
        for step in range(1, 401):
            frame = scanout(camera, started + step * hertz // 20)
            if step == 5:
                camera._gpio(camera._lines['playback'], True)
            if (camera.mode() == record and card.state()['revision'] == initial_revision
                    and (phase := mark_phase(frame)) is not None):
                assert not logo_pixels(frame)
                if not phases:
                    _, width, height, rgba, _ = frame
                    Image.frombytes('RGBA', (width, height), rgba).save(tmp_path / 'clock-mark.png')
                phases.add(phase)
            if camera.mode() == playback and camera._decoder()['runs']:
                break
            if step == 40:
                assert len(phases) >= 2, 'PLAY has no animated clock mark while effects are running'
        else:
            pytest.fail('PLAY never decoded the saved photograph')

        assert len(phases) >= 2
        assert [camera.word(symbols[name]) for name in EFFECT_SHOTS] == [1] * len(EFFECT_SHOTS)
        assert camera._decoder()['status'] == 0
        photo, = camera._photos().values()
        assert (photo['width'], photo['height']) == (6000, 4000)

        play_start = camera.catalog.data['observation']['playback']['info_off_screen']
        decoded_at = board.virtual_ticks
        for step in range(1, 31):
            frame = scanout(camera, decoded_at + step * hertz // 10)
            if camera.stock_screens.read(board, 'page') == play_start and mark_phase(frame) is None:
                break
        else:
            pytest.fail('The clock mark did not yield to the native playback screen')
        assert camera.mode() == playback
    finally:
        board.close()
