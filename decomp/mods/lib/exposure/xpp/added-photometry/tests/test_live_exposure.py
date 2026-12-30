"""Observe X-T20 live exposure commands on a scene with a bright window."""
import json
import struct

import pytest

from decomp.mods.lib.exposure.xpp.added_photometry.tests.test_raw_selection_graph import MOD, commit_popup, graph, quality
from tools.emulator.prepare import xpp
from fujimod.emulator.registers import R0, R1, R2, R5, R6, R10

WORKING_REQUEST = 0x1A20F4C
RING_TARGET = 0x1774118
PROGRAM_LIVE = 0x1774404
AE_RESULT = 0x1A20F48
REPORT_VALUE = 0x1ACCD1A
LIVE_TV = 0x16A337C
LIVE_GAIN_MMIO = 0xC3F4D4
FRAME_COUNT = 8
SCREEN_SETUP = 0xEB1C10
EXPOSURE_PREVIEW = 0xEAC4F0
PICTURE_EFFECT = 0xEAC6F8


def signed_half(value):
    return (value + 0x8000) % 0x10000 - 0x8000


def register_log(board):
    return json.loads(board.native.device_states('xpp-imaging-control'))[0]['write_log']


def observe(camera):
    board = camera.board
    point_set = [RING_TARGET, RING_TARGET + 4, PROGRAM_LIVE, PROGRAM_LIVE + 4,
                 LIVE_TV, LIVE_GAIN_MMIO]
    for core in (0, 1):
        board.native.instruction_points(core, point_set)
    jobs = []
    pending = {}
    register_words = []
    tv, gain = [], []
    previous = max((item['sequence'] for item in register_log(board)), default=0)

    def read(address, size):
        return bytes(board.read_physical(address, size))

    try:
        end = board.instructions + 75_000_000
        while board.instructions < end:
            camera.run(1_000_000)
            for item in register_log(board):
                if item['sequence'] > previous and item['select'] == 4 and item['write']:
                    register_words.append((item['tick'], item['register'], item['value']))
                previous = max(previous, item['sequence'])
            while event := board.native.instruction_event():
                core, pc = event
                cpu = board.cpus[core]
                if pc == LIVE_TV:
                    tv.append(struct.unpack('<h', read(cpu.reg_read(R0) + 2, 2))[0])
                elif pc == LIVE_GAIN_MMIO:
                    gain.append(cpu.reg_read(R1) & 0x1FFF)
                elif pc == RING_TARGET:
                    request = read(camera.word(WORKING_REQUEST), 0x9C)
                    pending[core] = dict(proposed=signed_half(cpu.reg_read(R6)),
                                         settled=cpu.reg_read(R5),
                                         normalized=signed_half(cpu.reg_read(R10)),
                                         report=struct.unpack('<h', read(REPORT_VALUE, 2))[0],
                                         shift=signed_half(camera.word(camera.symbols[
                                             'FM_metering_xpp_report_shift'])),
                                         mode=request[0x4A], locked=request[0x8C],
                                         compensation=100 if request[0x94] == 1 else 0)
                elif core in pending:
                    job = pending[core]
                    if pc == RING_TARGET + 4:
                        job.update(chosen=signed_half(cpu.reg_read(R6)), refreshed=cpu.reg_read(R5))
                    elif pc == PROGRAM_LIVE:
                        job.update(programmed=signed_half(cpu.reg_read(R0)),
                                   digital_gain_delta=struct.unpack('<h', read(cpu.reg_read(R2) + 6, 2))[0])
                    elif 'programmed' in job:
                        # Two native banks of per-frame sensitivity, shutter and gain slots.
                        result = camera.word(AE_RESULT)
                        job['frame_words'] = [
                            [struct.unpack('<8H', read(result + bank + offset, 2 * FRAME_COUNT))
                             for offset in (0x2C, 0x3C, 0x4C, 0x5C, 0x6C, 0x7C, 0x8C)]
                            for bank in (0, 0x82)
                        ]
                        jobs.append(pending.pop(core))
                board.native.instruction_resume(*event)
    finally:
        for core in (0, 1):
            board.native.instruction_points(core, [])
    sensor_word_1d = [
        low | high << 8
        for (_, first, low), (_, second, high) in zip(register_words, register_words[1:])
        if (first, second) == (0x1D, 0x1E)
    ]
    assert jobs
    # The native publisher can reuse a settled program for the whole window.
    # Keep the latched words alongside the writes observed during the window.
    state = json.loads(board.native.device_states('xpp-imaging-control'))[0]
    chip = {tuple(key): value for key, value in state['chip']}
    return dict(jobs=jobs, tv_ceV=tv, gain_q6=gain, sensor_word_1d=sensor_word_1d,
                register_words=register_words,
                latched_tv=struct.unpack('<h', read(0x1CBD9A6, 2))[0],
                staged_gain_q6=struct.unpack('<H', read(0x1C34DE6, 2))[0],
                latched_sensor_word_1d=chip.get((4, 0x1D), 0) | chip.get((4, 0x1E), 0) << 8)


def set_preview_options(camera, enabled):
    for row, popup, choice in (
        (6, EXPOSURE_PREVIEW, 0 if enabled else 2),
        (7, PICTURE_EFFECT, 0 if enabled else 1),
    ):
        graph.step(camera, 'EXE_M')
        for _ in range(6):
            if camera.word(graph.NODE) == graph.TAB_BAR:
                break
            graph.step(camera, 'LEFT')
        graph.go_to(camera, graph.TAB_BAR, graph.SETUP_TAB)
        graph.step(camera, 'RIGHT')
        graph.go_to(camera, graph.SETUP_LIST, 2)
        graph.step(camera, 'RIGHT')
        assert camera.word(graph.NODE) == SCREEN_SETUP
        graph.go_to(camera, SCREEN_SETUP, row)
        graph.step(camera, 'RIGHT')
        assert camera.word(graph.NODE) == popup
        graph.move_to_row(camera, choice)
        commit_popup(camera, popup)
    camera.run(200_000_000)
    # The saved manual setting can change in P while its effective M-only
    # exposure-simulation flag stays clear.
    assert camera.board.read_physical(0x114C48E, 1)[0] == (0 if enabled else 3)
    assert camera.board.read_physical(0x1158E09, 1)[0] == enabled


@pytest.mark.timeout(900, method='thread')
@pytest.mark.parametrize('preview_enabled', [True, False], ids=['preview-on', 'preview-off'])
def test_highlight_policies_program_idle_exposure(tmp_path, monkeypatch, preview_enabled):
    if reason := graph.available():
        pytest.skip(reason)

    width, height = 64, 48
    picture = b''.join(bytes((230, 225, 220) if 5 <= x < 25 and 9 <= y < 25 else (35, 35, 35))
                       for y in range(height) for x in range(width))
    card_definition = xpp.card_definition

    def with_scene(*args, **kwargs):
        kwargs['sensor_image'] = (width, height, picture)
        definition, assets, options = card_definition(*args, **kwargs)
        next(node for node in definition.devices['nodes']
             if node['name'] == 'imaging')['model']['write_log'] = True
        return definition, assets, options

    monkeypatch.setattr(xpp, 'card_definition', with_scene)
    camera, _, _ = graph.make_camera(tmp_path, mods=[MOD], private=True)
    board = camera.board
    phases = {}

    def sample(name):
        result = observe(camera)
        phases[name] = result
        (tmp_path / 'live-exposure.json').write_text(json.dumps(phases, indent=2))
        return result['jobs']

    stock_jobs, policy_jobs, locked_jobs = [], [], []
    try:
        camera.run(300_000_000)
        quality(camera, 2)  # FINE+RAW exposes the production RAW HIGHLIGHT choice.
        set_preview_options(camera, preview_enabled)
        for name, row, selection, carrier in (
            ('multi', 0, 0, 0),
            ('average', 3, 0, 3),
            ('highlight', 4, 1, 0),
            ('raw-highlight', 5, 2, 0),
        ):
            graph.open_rec_photometry(camera, extra_keys=(5, 6))
            graph.move_to_row(camera, row)
            commit_popup(camera, graph.PHOTOMETRY_TABLE)
            camera.run(200_000_000)
            assert graph.selected(camera) == selection
            assert graph.carrier(camera) == carrier

            idle = sample(name + '-idle')
            assert all(job['locked'] == 0 for job in idle)
            if selection:
                policy_jobs.extend(idle)
                idle_brightness = idle[-1]['report']
                board.native.xpp_scene_light('statistics', 0.5)
                camera.run(100_000_000)
                changed = sample(name + '-idle-light-step')
                policy_jobs.extend(changed)
                assert changed[-1]['report'] != idle_brightness, name
                board.native.xpp_scene_light('statistics', 1.0)
                camera.run(200_000_000)
            else:
                stock_jobs.extend(idle)

            board.native.xpp_gpio_input('gpio', 0, 0, False)
            try:
                camera.run(100_000_000)
                held = sample(name + '-s1')
            finally:
                board.native.xpp_gpio_input('gpio', 0, 0, True)
                camera.run(100_000_000)
            assert all(job['locked'] == 1 for job in held)
            locked_jobs.extend(held)

        for job in stock_jobs + locked_jobs:
            assert (job['chosen'], job['refreshed']) == (job['proposed'], job['settled']), job
        for job in policy_jobs:
            assert job['mode'] == 1
            expected = job['proposed'] + job['report'] - job['shift'] - job['normalized']
            assert job['chosen'] == expected, job
            assert job['programmed'] == expected - job['compensation'], job
        assert any(job['chosen'] != job['proposed'] for job in policy_jobs)
    finally:
        board.close()
