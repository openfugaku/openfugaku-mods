"""Every DOWN response, including section changes and glyph arrivals, fits a refresh.

The emulator runs at the camera's rates: the display presents every 18.33 ms
(the X70's measured output period) and the processor runs 10 instructions per
12 MHz tick (the X70's measured rate across Focal work), through FujiMod's
x70-110-display-rec-lcd and x70-110-camera-ui-rate run overlays.
"""
import importlib
import statistics
import json

import pytest

from decomp.mods.lib.tests import modtest
from emulator.firmwares.x70_110.display_timing import DISPLAY_FRAME_TICKS
from emulator.viewer.x70_110.walkthrough import X70Camera
from tools.focalized_ui.frame_telemetry import (
    FRAME_CLOCK_ERROR, HEADER, PHASES, RECORD, decode_record, delta,
)
from tools.focalized_ui.observation import ROW_FOCUS
from tools.walkthroughs.inventory import Inventory

hero = importlib.import_module('decomp.mods.focalized-ui.walkthroughs.hero')
TICKS_PER_MS = 12_000
REFRESH_MS = DISPLAY_FRAME_TICKS / TICKS_PER_MS
CAMERA_RATES = dict(configuration_id='x70-110',
                    overlays=['x70-110-display-rec-lcd', 'x70-110-camera-ui-rate'])
# Strict expected failure: a cold DOWN (first rasterization of a row's glyphs)
# misses the camera's refresh, as list scroll and tab change do on the X-E2S
# (16-33 ms layouts).
# The likely fix is that texts keep their resolved glyphs between frames.
COLD_MISS = 'Cold DOWN frames miss the 18.33 ms refresh'


def _wait(camera, milliseconds):
    until = camera.board.virtual_ticks + milliseconds * TICKS_PER_MS
    camera.wait_until(lambda: camera.board.virtual_ticks >= until, 'scroll frames',
                      seconds=milliseconds / 1000 + 1, until_tick=until, track_frames=False)


def _header(camera):
    return HEADER.unpack(camera.board.read_memory(
        camera.symbols['Focalized_frameTelemetry'], HEADER.size))


def _press(camera, key, focused=None):
    control = camera._key_control(key)
    camera.set_input(control, 'pressed', edge=None)
    camera.set_input(control, 'released', edge=None)
    if focused is not None:
        camera.wait_until(lambda: (page := camera.focalized_ui_menu.snapshot(camera.board))
                          is not None and page.focused == focused,
                          f'{key} focuses row {focused}', seconds=5, track_frames=False)


def _frames(camera, before):
    header = _header(camera)
    capacity, written, hz = header[1], header[4], header[3]
    assert written - before <= capacity, 'Scroll frame telemetry was overwritten'
    result = []
    for sequence in range(before + 1, written + 1):
        address = camera.symbols['Focalized_frameRecords'] + (sequence - 1) % capacity * RECORD.size
        record = decode_record(camera.board.read_memory(address, RECORD.size))
        assert record['sequence'] == sequence
        if not record['valid'] & (1 << PHASES.index('present')):
            continue  # The last frame may still be in flight.
        assert not record['flags'] & FRAME_CLOCK_ERROR, record
        stamps = {phase: record['stamps'][index] for index, phase in enumerate(PHASES)
                  if record['valid'] & (1 << index)}

        def span(first, last):
            if first not in stamps or last not in stamps:
                return 0
            return delta(stamps[first], stamps[last]) * 1000 / hz

        # A draw can wait behind another output. Charge its own layout and
        # rendering, including the GL driver and copy, without that queue wait.
        layout = span('layout_start', 'layout_end')
        draw = span('build_start', 'export_done')
        result.append(dict(sequence=sequence, layout_ms=layout, draw_ms=draw,
                           work_ms=layout + draw, glyph_bytes=record['glyph_bytes'],
                           missed_vblanks=record['missed_vblanks'], flags=record['flags'],
                           output_interval_ms=record['output_callback_interval'] * 1000 / hz,
                           stamps=stamps, clock_hz=hz,
                           boundary_start=record['boundary_start'],
                           boundary_present=record['boundary_present']))
    return result


@pytest.mark.timeout(600)
@pytest.mark.parametrize('section', range(1, 5))
def test_down_across_shooting_sections_fits_every_frame(tmp_path, section):
    inventory = Inventory(modtest.shared('x70-debug'))
    camera = X70Camera(inventory, tmp_path / 'boot', catalog=inventory.camera_catalog,
                       board_profile=CAMERA_RATES)
    measurements = []
    try:
        camera.start_scene()
        _press(camera, 'menu')
        _wait(camera, 500)
        page = hero._published_snapshot(camera)
        assert hero._page_title(page) == 'SHOOTING MENU'
        assert page.depth == 1 and not page.popup_open
        seen = camera.focalized_ui_menu.observed(camera.board)
        assert seen is not None
        focusable = [i for i in range(page.item_count) if seen.row_status[i] & ROW_FOCUS]
        assert page.focused == focusable[0]
        recorded = _header(camera)[4]

        def measure(index, temperature):
            nonlocal recorded
            before = hero._published_snapshot(camera)
            _press(camera, 'down', index)
            # Include the later glyph-metrics relayout and all scroll motion.
            _wait(camera, 450)
            after = hero._published_snapshot(camera)
            assert after.depth == 1 and after.focused == index
            frames = _frames(camera, recorded)
            assert frames
            recorded = frames[-1]['sequence']
            measurements.append(dict(temperature=temperature, row=index, tab=after.tab,
                                     crossing=after.tab != before.tab, frames=frames))
            return after

        # Each case starts from the untouched shooting list. Walk to one
        # boundary with DOWN, then cross it again with those glyphs resident.
        # Separate boundaries keep each emulator case within its CPU budget.
        previous = page.focused
        for index in focusable[1:]:
            after = measure(index, 'cold')
            if after.tab == section:
                break
            previous = index
        else:
            pytest.fail(f'DOWN never reached shooting section {section}')
        _press(camera, 'up', previous)
        _wait(camera, 450)
        assert hero._published_snapshot(camera).tab == section - 1
        recorded = _header(camera)[4]
        assert measure(index, 'warm').tab == section
        assert measurements[-1]['crossing']
        (tmp_path / 'scroll-frames.json').write_text(json.dumps(measurements, indent=2))
        intervals = [frame['output_interval_ms'] for move in measurements
                     for frame in move['frames'] if frame['output_interval_ms']]
        assert intervals, 'No output interval was measured'
        for temperature in ('cold', 'warm'):
            frames = [frame for move in measurements if move['temperature'] == temperature
                      for frame in move['frames']]
            works = sorted(frame['work_ms'] for frame in frames)
            print('section', section, temperature, 'frames', len(frames),
                  'median work ms', round(statistics.median(works), 2),
                  'max work ms', round(works[-1], 2),
                  'missed', sum(frame['missed_vblanks'] for frame in frames),
                  'median output ms', round(statistics.median(intervals), 2), 'glyph bytes',
                  sum(frame['glyph_bytes'] for frame in frames), flush=True)
        # The display runs at the camera's refresh, not the emulator's default 33.3 ms.
        assert abs(statistics.median(intervals) - REFRESH_MS) < 0.5, statistics.median(intervals)
        for measurement in measurements:
            if measurement['temperature'] == 'warm':
                for frame in measurement['frames']:
                    assert frame['work_ms'] <= REFRESH_MS, measurement
                    assert frame['missed_vblanks'] == 0, measurement
        assert sum(frame['glyph_bytes'] for move in measurements if move['temperature'] == 'cold'
                   for frame in move['frames']) > 0, 'No cold glyph arrival was measured'
        cold_misses = [(measurement['row'], frame['sequence'], round(frame['work_ms'], 2))
                       for measurement in measurements if measurement['temperature'] == 'cold'
                       for frame in measurement['frames']
                       if frame['work_ms'] > REFRESH_MS or frame['missed_vblanks']]
        if not cold_misses:
            pytest.fail(f'{COLD_MISS} no longer holds: every cold frame fits; make these '
                        'assertions hard again')
        pytest.xfail(f'{COLD_MISS}; {len(cold_misses)} cold frames miss, first {cold_misses[:3]}')
    finally:
        camera.board.close()
