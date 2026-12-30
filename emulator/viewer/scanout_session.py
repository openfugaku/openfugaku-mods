"""Firmware-neutral scanout session with an explicitly selected state reader."""
from __future__ import annotations

import copy
from pathlib import Path
from time import perf_counter

from emulator.testbed.display import guest_boundary as _guest_boundary

MAX_CONTINUATION = 15_000_000


class ScanoutFrames:
    def __init__(self, board):
        self.board = board

    def capture(self, instance, **options):
        return self.board.scanout(instance, **options)

    @staticmethod
    def select(frames):
        return min(frames) if frames else None


class WarmScanoutSession:
    """Small make_server-compatible adapter; also usable on an existing board."""
    def __init__(self, board, output, *, viewer, options=None, frame_format='png', frame_source=None,
                 state_reader=None):
        if frame_format not in ('png', 'rgb'):
            raise ValueError('Frame format must be png or rgb')
        self.board, self.output, self.viewer = board, None if output is None else Path(output), viewer
        self.frame_format = frame_format
        self.frame_source = frame_source if frame_source is not None else ScanoutFrames(board)
        self.state_reader = state_reader if state_reader is not None else viewer.compact_board_state
        if self.output is not None:
            self.output.mkdir(parents=True, exist_ok=False)
        from emulator.boards.profile import construction_state
        self.options = construction_state(options or {})
        self.state = None
        self.raw = self.png = b''
        self.checkpoint = None
        self.checkpoint_metadata = None
        self.execution_error = None

    def sample(self, pixels=True, *, diagnostics=True):
        """Sample both display planes; pixels=False keeps only plane metadata.

        A metadata sample (used between settle continuations) skips
        composition, PNG encoding and frame files; session.png is then empty
        until compose_frames() renders the same boundary.
        diagnostics=False is a presentation read: it does not update display
        capture counters, metadata or event records.
        """
        from emulator.scanout import UnsupportedScanout
        before = _guest_boundary(self.board)
        frames, samples = {}, []
        for instance in (0, 1):
            try:
                frame = self.frame_source.capture(instance,pixels=pixels,diagnostics=diagnostics,
                                           png=self.frame_format == 'png')
                frame = self._present_frame(instance, frame)
            except UnsupportedScanout as error:
                samples.append({'instance': instance, 'render_error': str(error), 'last_frame': None,
                                'frame_count': None})
                continue
            samples.append({'instance': instance, 'last_frame': None if frame is None else frame.state,
                            'frame_count': None, 'render_error': None})
            if frame is not None:
                frames[instance] = frame
        if before != _guest_boundary(self.board):
            raise RuntimeError('Host scanout sampling changed the CPU/tick/IRQ boundary')
        # Clear old pixels even if all planes are now disabled/unsupported.
        # This prevents the viewer from presenting an earlier frame as current.
        self.raw = self.png = b''
        selected = self._select_frame(frames)
        self._pixels_pending = not pixels
        self._diagnostic_sample = diagnostics
        if pixels:
            self._write_frames(frames)
        elif selected is not None and self.frame_format == 'png':
            self.raw = frames[selected].raw
        dimensions = (0, 0)
        if selected is not None:
            layout = frames[selected].state
            dimensions = layout.get('canvas', (layout['width'], layout['height']))
        self.state = self.state_reader(self.board)
        self.state.update(
            display={'selected_instance': selected,
                     'pixel_format': 'rgb24' if self.frame_format == 'rgb' else 'camera-plane',
                     'width': dimensions[0],
                     'height': dimensions[1],
                     'frame_count': None,
                     'last_frame': None if selected is None else frames[selected].state,
                     'instances': samples},
            profiles=self.options, storage_profile=copy.deepcopy(getattr(self.board, 'storage_profile', None)),
            execution_backend={'name': 'rust-unicorn'}, artifact_directory=None if self.output is None else str(self.output.resolve()),
            resume_checkpoint={'present': self.checkpoint is not None},
            execution_error=copy.deepcopy(self.execution_error),
            sampling={'cpu_tick_irq_boundary_unchanged': True,
                      'limits': ('Diagnostic sampling still records frame counters and capture events without changing modeled state.'
                                 if diagnostics else 'Presentation is observational; no frame counters or capture log records.')})
        if self.execution_error is not None and self.state['failure'] is None:
            self.state['failure'] = {'message': 'Strict continuation stopped outside CPU dispatch',
                                     **self.execution_error}
        if self.checkpoint is not None:
            self.state['resume_checkpoint']['metadata'] = self.checkpoint_metadata
        return self.state

    def _present_frame(self, instance, frame):
        """Selected viewer's output-side interpretation, after engine composition."""
        return frame

    def _select_frame(self, frames):
        """Choose the viewer output while retaining metadata for both engines."""
        return self.frame_source.select(frames)

    def _write_frames(self, frames):
        selected = self._select_frame(frames)
        if self.output is not None:
            self._save_frames(frames)
        if selected is not None:
            frame = frames[selected]
            self.raw = frame.rgb.tobytes() if self.frame_format == 'rgb' else frame.raw
            self.png = frame.png or b''

    def _save_frames(self, frames):
        for instance in (0, 1):
            for suffix in ('bin', 'png'):
                target = self.output / f'frame-{instance}.{suffix}'
                if instance not in frames:
                    target.unlink(missing_ok=True)
                    continue
                frame = frames[instance]
                data = (frame.rgb.tobytes() if self.frame_format == 'rgb' else frame.raw) if suffix == 'bin' else frame.png
                if data is None:
                    target.unlink(missing_ok=True)
                    continue
                temporary = target.with_suffix(target.suffix + '.tmp')
                temporary.write_bytes(data)
                temporary.replace(target)

    def compose_frames(self):
        """Render pixels for the boundary of the last metadata-only sample.

        Leaves frame counters and the event log as a pixel sample would have.
        """
        from emulator.scanout import UnsupportedScanout
        if not getattr(self, '_pixels_pending', False) or self.state is None:
            return self.state
        before = _guest_boundary(self.board)
        frames = {}
        for item in self.state['display']['instances']:
            instance = item['instance']
            if item['render_error'] is not None or item['last_frame'] is None:
                continue
            try:
                frame = self.frame_source.capture(instance,diagnostics=self._diagnostic_sample,
                                           png=self.frame_format == 'png')
                frame = self._present_frame(instance, frame)
            except UnsupportedScanout as error:
                item['render_error'] = str(error)
                continue
            if frame is not None:
                frames[instance] = frame
                item['last_frame'] = frame.state
        if before != _guest_boundary(self.board):
            raise RuntimeError('Host scanout composition changed the CPU/tick/IRQ boundary')
        self._pixels_pending = False
        self.raw = self.png = b''
        self._write_frames(frames)
        selected = self._select_frame(frames)
        self.state['display']['selected_instance'] = selected
        self.state['display']['last_frame'] = None if selected is None else frames[selected].state
        self.state['display']['width'] = 0 if selected is None else frames[selected].rgb.shape[1]
        self.state['display']['height'] = 0 if selected is None else frames[selected].rgb.shape[0]
        return self.state

    def run(self, options):
        if not isinstance(options, dict) or set(options) - {'limit', 'restore', 'reset', 'pixels', 'pause_at_tick'}:
            raise ValueError('Only limit, restore, reset=false, pixels and pause_at_tick are supported')
        if type(options.get('pixels', True)) is not bool:
            raise ValueError('Pixels must be a boolean')
        limit = options.get('limit', 0)
        if type(limit) is not int or not 0 <= limit <= MAX_CONTINUATION:
            raise ValueError('Continuation limit must be 0..15000000; zero samples without execution')
        if type(options.get('reset', False)) is not bool or options.get('reset', False):
            raise ValueError('Start a new process to reset and cold boot')
        if type(options.get('restore', False)) is not bool:
            raise ValueError('Restore must be a boolean')
        if options.get('restore', False):
            if self.checkpoint is None:
                raise ValueError('No process-local checkpoint saved')
            self.board.restore_checkpoint(self.checkpoint)
            self.execution_error = None
        if limit and self.execution_error is not None:
            raise ValueError('Restore the saved checkpoint or start a new process after the strict stop')
        started, previous = perf_counter(), self.board.instructions
        if limit:
            self._advance(limit, pause_at_tick=options.get('pause_at_tick'))
        self.sample(pixels=options.get('pixels', True))
        seconds = perf_counter() - started
        executed = self.board.instructions - previous
        self.state['performance'] = {'execution_and_frame_sampling_seconds': seconds,
                                     'instructions_this_run': executed,
                                     'instructions_per_second': executed / seconds if seconds else None}
        return self.state

    def _advance(self, limit, *, pause_at_tick=None):
        """Execute a bounded Rust continuation; sampling is a separate operation.

        Input debounce waits use this to observe the stock byte between runs
        without copying every device ledger and LCD plane on each poll.
        """
        if self.execution_error is not None:
            raise ValueError('Restore the saved checkpoint or start a new process after the strict stop')
        try:
            self.board.run(limit + 2 * self.board.quantum,
                           pause_after=self.board.instructions + limit, pause_at_tick=pause_at_tick)
        except Exception as error:
            # Strict tick errors can escape before board.failure is assigned.
            from emulator.hardware import exception_details
            self.execution_error = exception_details(error, self.board)

    def save_checkpoint(self):
        self.checkpoint = self.board.checkpoint(self.checkpoint)
        self.checkpoint_metadata = dict(instructions=self.board.instructions, virtual_ticks=self.board.virtual_ticks)
        return self.checkpoint_metadata
