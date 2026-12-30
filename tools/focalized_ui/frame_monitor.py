"""Passive, publication-driven frame-budget checks for live Rust boards.

The observer reads one publication word after a run. It reads records only
when that word changes, never alters guest scheduling, and allocates miss
reports only for calibrated failures. Camera fitting supplies phase scales.
"""
from collections import deque
from dataclasses import dataclass
import hashlib
import json
import math
from pathlib import Path
import weakref

from tools.focalized_ui.frame_telemetry import (
    ABI, FRAME_OPENING, HEADER, RECORD, INPUT, PAIRS, PHASES, decode_record, decode_input,
    pair_ticks)

ROOT = Path(__file__).resolve().parents[2]
DEFAULT_BUDGET = ROOT / 'tools/focalized_ui/frame-budget.json'
PUBLISHED_OFFSET = 32
# A frame's own CPU and GPU cost. The gap from layout end to build start is
# the wait for a draw slot (the in-flight copy, output pacing), not its work.
WORK_PHASES = ('clay_layout', 'draw_list_build', 'gl_driver', 'gpu_finish_wait',
               'pixel_export')


class FrameBudgetMiss(AssertionError):
    pass


class FrameTelemetryLoss(AssertionError):
    pass


@dataclass(frozen=True)
class FrameBudget:
    refresh_ms: float
    work_ms: float
    scales: dict | None
    identity: str
    source: dict

    @classmethod
    def load(cls, path=DEFAULT_BUDGET):
        raw = Path(path).read_bytes()
        data = json.loads(raw)
        if data['schema'] != 'focalized-ui-frame-budget/1':
            raise ValueError('Unsupported frame budget schema')
        limits = data['limits']
        values = (limits['refresh_ms'], limits['work_ms'])
        if any(not math.isfinite(value) or value <= 0 for value in values):
            raise ValueError('Frame limits must be finite and positive')
        scales = data['phase_scales']
        if scales is not None:
            required = {*WORK_PHASES, 'input_to_model', 'model_to_layout', 'output_wait'}
            if set(scales) != required or any(not math.isfinite(value) or value < 0 for value in scales.values()):
                raise ValueError('Calibration must price every phase with a finite nonnegative scale')
        return cls(*values, scales, hashlib.sha256(raw).hexdigest(), data['source'])

    def evaluate(self, record, clock_hz):
        measured = {}
        for name, (start, end) in PAIRS.items():
            mask = (1 << start) | (1 << end)
            if record['valid'] & mask == mask:
                measured[name] = pair_ticks(name, record['stamps']) * 1000 / clock_hz
        result = dict(sequence=record['sequence'], tag=record['tag'], flags=record['flags'],
                      input_sequence=record['input_sequence'], phases_ms=measured,
                      budget_sha256=self.identity, calibration=self.source,
                      glyph_bytes=record['glyph_bytes'], texture_bytes=record['texture_bytes'],
                      draw_calls=record['draw_calls'], layer_passes=record['layer_passes'],
                      table_slots=record['table_slots'], held_frames=record['held_frames'],
                      missed=False, reasons=[], warnings=[])
        if self.scales is None:
            result['status'] = 'awaiting_camera_calibration'
            return result
        if record['flags'] & 4:
            result['status'] = 'prewarmed'
            return result
        if record['flags'] & FRAME_OPENING:
            result['status'] = 'opening'  # The cold-visit gate budgets it.
            return result
        required = {*WORK_PHASES, 'output_wait'}
        if record['valid'] & 1:
            required.update(('input_to_model', 'model_to_layout'))
        missing = required - set(measured)
        if missing:
            result['status'] = 'missing_phases'
            result['missing_phases'] = sorted(missing)
            result.update(missed=True, reasons=['incomplete_telemetry'],
                          modeled_work_ms=None, modeled_response_ms=None,
                          modeled_phases_ms={})
            return result
        costs = {name: value * self.scales[name] for name, value in measured.items() if name in self.scales}
        work = sum(costs[name] for name in WORK_PHASES)
        # A frame whose camera-priced work exceeds a refresh period cannot
        # keep one frame per boundary in motion: that is a miss. Work beyond
        # the work budget, and a frame answering input ready later than that
        # budget after its model changed (resampled touch changes the model
        # after the touch), are warnings: the frame still meets its boundary.
        # The board's missed_vblanks counts boundaries from submit, which the
        # copy after a late submit adds to, so it is not a drop signal.
        response = work
        if record['valid'] & 1:
            response += costs.get('model_to_layout', 0)
        if work > self.refresh_ms:
            result['reasons'].append('camera_refresh')
        if work > self.work_ms:
            result['warnings'].append('work_budget')
        if response > self.work_ms:
            result['warnings'].append('ready_deadline')
        result.update(status='measured', modeled_phases_ms=costs,
                      modeled_work_ms=work, modeled_response_ms=response,
                      work_limit_ms=self.work_ms, refresh_limit_ms=self.refresh_ms,
                      missed=bool(result['reasons']))
        return result

class FrameMonitor:
    def __init__(self, board, ring, records, inputs, *, fail_on_miss=False, budget=None):
        self.board = weakref.ref(board)
        self.ring, self.records, self.inputs = ring, records, inputs
        self.fail_on_miss = fail_on_miss
        self.default_budget = budget is None
        self.budget = budget or FrameBudget.load()
        self.reset()

    def reset(self):
        if self.default_budget:
            self.budget = FrameBudget.load()
        self.baselined = False
        self.publication = self.last_sequence = 0
        self.frames = self.total_misses = 0
        self.lost_publications = 0
        self.last_loss = None
        self.misses = deque(maxlen=256)
        self.last_frame = None
        self.ready = False
        self.replay_checkpoint = False

    def restored(self):
        # The native restore can take effect at the next run, so the counter is
        # read at the next poll: retained checkpoint history is replayed, and
        # only publications after the restore can be unread.
        self.reset()
        self.replay_checkpoint = True

    def summary(self):
        return dict(frames=self.frames, misses=self.total_misses,
                    lost_publications=self.lost_publications, last_loss=self.last_loss,
                    calibrated=self.budget.scales is not None,
                    budget_sha256=self.budget.identity, calibration=self.budget.source,
                    last_frame=self.last_frame, recent_misses=list(self.misses))

    def poll(self):
        board = self.board()
        if board is None:
            return
        if getattr(board, 'failure', None) is not None:
            return
        published = int.from_bytes(board.read_memory(self.ring + PUBLISHED_OFFSET, 4, 0), 'little')
        if not self.baselined:
            # Publications before this observer attached were never its to read:
            # start from the board's current count and replay what the ring keeps.
            self.baselined = True
            self.publication = published
            self.replay_checkpoint = True
        if published == self.publication and not self.replay_checkpoint:
            return
        self.replay_checkpoint = False
        raw = board.read_memory(self.ring, HEADER.size, 0)
        abi, capacity, size, hz, written, _boundaries, _frozen, _overwritten, checked, _records = HEADER.unpack(raw)
        if abi == 0 or not capacity:
            self.publication = published
            self.last_sequence = 0
            return  # Image boot/installation has not initialized the recorder.
        if abi != ABI or size != RECORD.size or not hz:
            raise ValueError('Frame telemetry ABI changed; rebuild its reader')
        if checked != published:
            raise ValueError('Publication changed while the board was paused')
        self.ready = True
        advanced = published - self.publication
        if (advanced < 0 or written < self.last_sequence or
                advanced > written - self.last_sequence):
            # A restored checkpoint or a new capture: its earlier publications
            # were never this observer's to read, so none of them is a loss.
            self.last_sequence = advanced = 0
        self.publication = published
        first = max(self.last_sequence + 1, written - capacity + 1, 1)
        failures = []
        completed = 0
        for sequence in range(first, written + 1):
            address = self.records + (sequence - 1) % capacity * size
            record = decode_record(board.read_memory(address, size, 0))
            if record['sequence'] != sequence or not record['valid'] & (1 << 9):
                continue
            self.last_sequence = sequence
            completed += 1
            self.frames += 1
            result = self.budget.evaluate(record, hz)
            self.last_frame = result
            if not result['missed']:
                continue
            input_sequence = record['input_sequence']
            if input_sequence:
                offset = 16 + (input_sequence - 1) % 256 * INPUT.size
                sample = decode_input(board.read_memory(self.inputs + offset, INPUT.size, 0))
                result['input'] = (sample if sample['sequence'] == input_sequence else
                                   dict(sequence=input_sequence, unavailable='overwritten'))
            else:
                result['input'] = None
            self.total_misses += 1
            self.misses.append(result)
            if hasattr(board, 'record'):
                board.record('Focalized UI frame miss', **result)
            failures.append(result)
        lost = max(0, advanced - completed)
        if lost:
            self.lost_publications += lost
            self.last_loss = dict(published=published, written=written,
                                  advanced=advanced, observed=completed, lost=lost)
            if hasattr(board, 'record'):
                board.record('Focalized UI frame telemetry loss', **self.last_loss)
            if self.fail_on_miss:
                raise FrameTelemetryLoss(
                    f'Focalized UI lost {lost} unread frame publications; '
                    'their phase costs and deadline verdicts are unavailable')
        if failures and self.fail_on_miss:
            miss = failures[0]
            raise FrameBudgetMiss(f"Focalized UI frame {miss['sequence']} missed {', '.join(miss['reasons'])}: "
                                  f"work={miss['modeled_work_ms']} ms, response={miss['modeled_response_ms']} ms; "
                                  f"input={miss['input']}; phases={miss['modeled_phases_ms']}; "
                                  f"glyph_bytes={miss['glyph_bytes']}, texture_bytes={miss['texture_bytes']}")


def observe_frames(board, symbols, *, fail_on_miss=False, budget=None):
    if not symbols or 'Focalized_frameTelemetry' not in symbols:
        return None
    ring = int(symbols['Focalized_frameTelemetry']) | 0x40000000
    records = int(symbols['Focalized_frameRecords']) | 0x40000000
    inputs = int(symbols['Focalized_inputTelemetry']) | 0x40000000
    existing = getattr(board, 'focalized_ui_frame_monitor', None)
    if existing is not None and existing.ring == ring:
        existing.fail_on_miss |= fail_on_miss
        return existing
    monitor = FrameMonitor(board, ring, records, inputs, fail_on_miss=fail_on_miss, budget=budget)
    if any(not hasattr(board, name) for name in
           ('_run_observers', '_restore_observers', '_run_observer_store_watches')):
        raise TypeError('The live board must expose watched run and checkpoint restore observers')
    if existing is not None:
        board._run_observers.remove(existing.poll)
        del board._run_observer_store_watches[existing.poll]
        board._restore_observers.remove(existing.restored)
    board._run_observers.append(monitor.poll)
    physical = (ring & 0x3fffffff) + PUBLISHED_OFFSET
    board._run_observer_store_watches[monitor.poll] = ((physical, physical + 4),)
    board._restore_observers.append(monitor.restored)
    board.focalized_ui_frame_monitor = monitor
    return monitor
