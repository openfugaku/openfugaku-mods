"""X-T3 5.11 emulator measurement of the Q page's first open and rear-dial latency.

One cold boot of a production SD card with focalized-ui. Reads the warm-up record, then times the
first and second Q open and a rear command dial turn driven as hardware (the board's encoder),
sampling the mod's own records (key press record, GL open record, frame times, Q step times) every
few million instructions. Results go to $XT3_QDIAL_OUT/q_dial_latency.json (default out/xt3_q_dial).
Targeted measurement, not a regression gate: it asserts only that each phase reached its state.
"""
import json
import os
import struct
import tempfile
from pathlib import Path

import pytest

from emulator.viewer.adc_ladder import AdcLadder

INSTR_PER_MS = 1_296_000
ROOT = Path(__file__).resolve().parents[4]
OUT = Path(os.environ.get('XT3_QDIAL_OUT', ROOT / 'out' / 'xt3_q_dial'))
LABEL, TILES = 48, 16
ROOT_FIELDS = ('registered opens closes active error key_events last_key last_phase steps '
               'gl_state show_tries open_result shown').split()
OPEN_FIELDS = ('show_ms first_frame_ms request_calls run_calls deferred_runs deferred_requests holds '
               'frames_started output_retries frames flips').split()
FRAME_FIELDS = 'start rendered published copied shown'.split()
WARM_FIELDS = 'state start_ms end_ms aborts hidden_frames'.split()
CHUNK = int(os.environ.get('XT3_QDIAL_CHUNK', 4_000_000))

pytestmark = [pytest.mark.slow, pytest.mark.focalized_ui_cpu_seconds(3000), pytest.mark.timeout(3000)]


def words(camera, symbol, fields):
    data = camera.read(camera.mod_address(symbol), 4 * len(fields))
    return dict(zip(fields, struct.unpack(f'<{len(fields)}I', data)))


class Sampler:
    def __init__(self, camera):
        self.camera = camera
        self.log = []

    def sample(self):
        c = self.camera
        quick_at = c.mod_address('Focalized_xt3QuickState')
        quick = struct.unpack('<7I', c.read(quick_at, 28))
        step_at = quick_at + 28 + LABEL * (1 + 2 * TILES) + 4
        step = struct.unpack('<4I', c.read(step_at, 16))
        extra = struct.unpack('<3I', c.read(step_at + 16, 12))
        row = dict(instr=c.board.instructions, ticks=c.board.virtual_ticks,
                   root=words(c, 'Focalized_xt3RootProbe', ROOT_FIELDS),
                   press=words(c, 'FM_FocalHostXp4_keyPressRecord', ['ms', 'key']),
                   open=words(c, 'xpp_gl_open_record', OPEN_FIELDS),
                   frame=words(c, 'xpp_gl_frame_ms_record', FRAME_FIELDS),
                   focus=quick[0], apply_count=quick[5], step_ms=list(step[:3]), step_frames=step[3],
                   coalesced=extra[0], rereads=extra[1], reread_diff_mask=extra[2])
        self.log.append(row)
        return row

    def run_until(self, done, limit, chunk=CHUNK):
        start = self.camera.board.instructions
        while True:
            row = self.sample()
            if done(row):
                return row
            if self.camera.board.instructions - start > limit:
                raise TimeoutError(row)
            self.camera._run(chunk)


def press_q(camera):
    """Q down for the declared hold, then up, without `press`'s wait for a quiet screen."""
    ladder = AdcLadder(camera._adc)
    (channel, level), = ladder.presses('quick', camera.catalog.data['inputs']['bindings']).items()
    camera.board.set_adc_input(channel, level)
    camera.hold_input(ladder.hold_instructions)
    camera.board.set_adc_input(channel, ladder.baseline()[channel])


@pytest.fixture
def camera():
    from emulator.viewer.camera_catalog import CameraCatalog
    from emulator.viewer.xt3_511.card import CardBuild
    from tools.sd_boot import xp4_mods
    OUT.mkdir(parents=True, exist_ok=True)
    work = tempfile.mkdtemp(prefix='xt3-qdial-', dir=OUT)
    mods, card = Path(work) / 'mods', Path(work) / 'card'
    xp4_mods.request_build('xt3-511', ['fujimod', 'focalized-ui'], mods)
    xp4_mods.compose_sd_card('xt3-511', mods, card, packing='packed', variant='production', sd_card_read='rom')
    catalog = CameraCatalog.load('xt3-511')
    inventory = CardBuild.load(card, mods, firmware_id=catalog.data['firmware_id'],
                               firmware_sha256=catalog.data['firmware_sha256'])
    return catalog.implementation('camera')(inventory, Path(work) / 'run', catalog=catalog)


def test_q_dial_latency(camera):
    results = {}
    sampler = Sampler(camera)
    assert camera.mode() == 3, camera.state()
    results['boot'] = dict(instr=camera.board.instructions, warm=words(camera, 'Focalized_xt3WarmRecord', WARM_FIELDS))

    # Warm-up: idle in REC until it ends (state 3 DONE, 5 GAVE_UP).
    warm_log = []

    def warm_done(row):
        warm = words(camera, 'Focalized_xt3WarmRecord', WARM_FIELDS)
        if not warm_log or warm_log[-1][1] != warm['state']:
            warm_log.append((row['instr'], warm['state'], warm))
        return warm['state'] in (3, 5)
    try:
        sampler.run_until(warm_done, 16_000_000_000, chunk=500_000_000)
    except TimeoutError:
        pass
    warm = words(camera, 'Focalized_xt3WarmRecord', WARM_FIELDS)
    diag = {}
    for name in ('xt3_boundaries', 'xt3_last_key_ms', 'xt3_open', 'xt3_warm', 'FM_FocalHostXp4_stockOwnsDisplay', 'xpp_gl_state_record',
                 'xpp_gl_hidden_frames_record', 'MemoryCheck_bootScanned'):
        try:
            diag[name] = camera.mod_value(name)
        except KeyError:
            diag[name] = None
    diag['root'] = words(camera, 'Focalized_xt3RootProbe', ROOT_FIELDS)
    results['warm_diag'] = diag
    results['warm'] = dict(final=warm, transitions=[(i, s, w) for i, s, w in warm_log],
                           instr=camera.board.instructions)
    sampler.log.clear()

    def open_q(name):
        base = sampler.sample()
        mark = len(sampler.log)
        before_opens = base['root']['opens']
        press_q(camera)
        row = sampler.run_until(lambda r: r['root']['shown'] == 1 and r['root']['opens'] > before_opens,
                                20_000_000_000)
        end = sampler.run_until(lambda r: r['frame']['shown'] >= row['frame']['shown'] and
                                r['instr'] - row['instr'] > 400_000_000, 20_000_000_000)
        results[name] = dict(start_instr=base['instr'], shown_instr=row['instr'], end_instr=end['instr'],
                             base=base, shown=row, end=end, samples=sampler.log[mark:])
        camera.settle(300_000_000)

    open_q('open1')
    camera.press('back', until=lambda: words(camera, 'Focalized_xt3RootProbe', ROOT_FIELDS)['active'] == 0)
    camera.settle(1_000_000_000)
    open_q('open2')

    # Rear command dial turned as hardware, one detent, on the focused tile (AF MODE after one RIGHT? use tile 3).
    camera.press('right', until=lambda: sampler.sample()['focus'] == 1)
    ticks = []
    for step in (1, 1, -1, -1, 2, 4, -4, 'burst3'):
        base = sampler.sample()
        mark = len(sampler.log)
        if step == 'burst3':
            for _ in range(3):
                camera.board.turn_dial('rear_command_dial', 1)
                camera._run(30_000_000)
        else:
            camera.board.turn_dial('rear_command_dial', step)
        row = sampler.run_until(lambda r: r['apply_count'] > base['apply_count'], 20_000_000_000, chunk=1_000_000)
        end = sampler.run_until(lambda r: r['frame']['shown'] > base['frame']['shown'] and
                                r['open']['frames_started'] > base['open']['frames_started'] and
                                r['instr'] - row['instr'] > 1_500_000_000, 20_000_000_000)
        ticks.append(dict(step=step, base=base, applied=row, end=end, samples=sampler.log[mark:]))
        camera.settle(300_000_000)
    results['dial'] = ticks
    (OUT / 'q_dial_latency.json').write_text(json.dumps(results, indent=1, default=str))


def open_q(camera, sampler):
    before_opens = sampler.sample()['root']['opens']
    press_q(camera)
    sampler.run_until(lambda r: r['root']['shown'] == 1 and r['root']['opens'] > before_opens, 20_000_000_000)
    camera.settle(1_500_000_000)


def run_for(sampler, ms):
    """Samples for `ms` of camera time."""
    end = sampler.camera.board.instructions + ms * INSTR_PER_MS
    while sampler.camera.board.instructions < end:
        sampler.sample()
        sampler.camera._run(CHUNK // 4)
    return sampler.sample()


def scenario(camera, sampler, name, actions, quiet_ms=2500):
    """actions: (wait_ms_before, 'dial', n) or (wait_ms_before, 'key', name)."""
    base = sampler.sample()
    mark = len(sampler.log)
    last_turn = base
    for wait, kind, arg in actions:
        run_for(sampler, wait)
        last_turn = sampler.sample()
        if kind == 'dial':
            camera.board.turn_dial('rear_command_dial', arg)
        else:
            focus = sampler.sample()['focus']
            camera.press(arg, until=lambda: sampler.sample()['focus'] != focus)
    end = run_for(sampler, quiet_ms)
    log = sampler.log[mark:]
    last_shown = base['frame']['shown']
    shown_instr = base['instr']
    for row in log:
        if row['frame']['shown'] != last_shown:
            last_shown, shown_instr = row['frame']['shown'], row['instr']
    return dict(name=name, frames=end['open']['frames_started'] - base['open']['frames_started'],
                applies=end['apply_count'] - base['apply_count'],
                coalesced=end['coalesced'] - base['coalesced'], rereads=end['rereads'] - base['rereads'],
                reread_diff_mask=end['reread_diff_mask'],
                holds=end['open']['holds'] - base['open']['holds'],
                output_retries=end['open']['output_retries'] - base['open']['output_retries'],
                request_calls=end['open']['request_calls'] - base['open']['request_calls'],
                last_turn_to_shown_ms=(shown_instr - last_turn['instr']) / INSTR_PER_MS,
                first_turn_to_shown_ms=(shown_instr - base['instr']) / INSTR_PER_MS, end=end)


def test_q_dial_tick_frames(camera):
    """A single tick costs one frame; a burst of ticks one frame in flight plus one final frame."""
    sampler = Sampler(camera)
    assert camera.mode() == 3, camera.state()
    open_q(camera, sampler)
    camera.press('right', until=lambda: sampler.sample()['focus'] == 1)
    camera.settle(1_500_000_000)
    results = []
    for name, actions in (
            ('single', [(0, 'dial', 1)]),
            ('single_back', [(0, 'dial', -1)]),
            ('burst5_200ms', [(0, 'dial', 1)] + [(200, 'dial', 1)] * 4),
            ('after_dpad', [(0, 'key', 'right'), (0, 'dial', 1)])):
        results.append(scenario(camera, sampler, name, actions))
        out = [{k: v for k, v in r.items() if k != 'end'} for r in results]
        (OUT / 'q_dial_ticks.json').write_text(json.dumps(out, indent=1, default=str))
    by = {r['name']: r for r in results}
    # Measurement: the frame counts are in the JSON; the asserts only check the ticks applied.
    assert by['single']['applies'] == 1 and by['burst5_200ms']['applies'] == 5, out
    assert by['single_back']['frames'] == 1, out
