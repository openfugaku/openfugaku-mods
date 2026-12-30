"""Display outputs for the testbed: LCD/HDMI screenshots, PNG sequences and wait predicates.

Capture reads the display engine's registers and the RAM they point at through
`board.scanout` (the native session observation). It is host sampling only:
the CPU/PC/SP/CPSR/tick/IRQ boundary is compared before and after every capture
and a change raises `BoundaryChanged`. Sampling leaves device state and the event log unchanged. Recording uses
virtual display frames (see `record`); an engine frame counter is unavailable.

Outputs: `'lcd'` is the image instance the stock LCD route selects (`1 - LCD
selector`, instance 1 in idle REC); `'hdmi'` is instance 0 (the instance the
AV-output flag selects); `0`/`1` name an instance
directly. The PNG is the engine's declared interpretation (YYCbCr 4:2:2 BT.601 plus
mode-1 BGRA graphics), not a measured panel or capture-card image.
"""
from dataclasses import dataclass, field
from pathlib import Path

import numpy as np

from . import events
from .predicates import Pred

AV_OUTPUT = 0xc64338        # nonzero: image API addresses instance 0 (HDMI)
LCD_SELECTOR = 0xc6431c     # LCD selector; LCD instance = 1 - selector


class BoundaryChanged(RuntimeError):
    """A host sample altered CPU, tick, IRQ or scheduler state (must not happen)."""


class NoFrame(RuntimeError):
    """The selected output has no frame: plane disabled, or unsupported composition."""


@dataclass
class Screenshot:
    output: str
    instance: int
    png: bytes
    rgb: np.ndarray = field(repr=False)
    raw: bytes = field(repr=False)
    width: int = 0
    height: int = 0
    frame_count: int | None = None  # No host read increments a modeled counter.
    instructions: int = 0
    ticks: int = 0
    state: dict = field(default_factory=dict, repr=False)

    @property
    def metadata(self):
        source = self.state.get('source')
        if source is None:
            source = (self.state.get('main') or {}).get('source')
        return {'output': self.output, 'instance': self.instance,
                'width': self.width, 'height': self.height, 'frame_count': self.frame_count,
                'instructions': self.instructions, 'ticks': self.ticks,
                'source': source}


def guest_boundary(board):
    """Observe the selected native client's CPU, IRQ and scheduler boundary."""
    return board.execution_boundary()


@dataclass
class Recording:
    directory: Path
    output: str
    frames: list = field(default_factory=list)     # one metadata dict per written PNG
    stopped: str = ''                              # max_frames | timeout | failure | until
    skipped: int = 0                               # sample points with no frame for the output

    @property
    def count(self):
        return len(self.frames)


class DisplayRecorder:
    def __init__(self, testbed):
        self.tb, self.board = testbed, testbed.board
        self.last_error = {0: None, 1: None}

    # Output selection
    def instance(self, output='lcd'):
        if output in (0, 1) and not isinstance(output, bool):
            return int(output)
        if output == 'hdmi':
            return 0
        if output == 'lcd':
            selector = self.tb.read(LCD_SELECTOR)
            return 1 - selector if selector in (0, 1) else 0
        raise ValueError("output must be 'lcd', 'hdmi', 0 or 1")

    def _label(self, output):
        return output if isinstance(output, str) else f'instance{output}'

    # Capture
    def capture(self, output='lcd'):
        """Screenshot of an output, or None when its plane is disabled/unsupported
        (the reason is kept in `last_error[instance]`)."""
        from emulator.scanout import UnsupportedScanout
        instance, board = self.instance(output), self.board
        before = guest_boundary(board)
        try:
            frame = board.scanout(instance,diagnostics=True,png=True)
            error = None if frame is not None else 'plane disabled (no main video or graphics layer enabled)'
        except UnsupportedScanout as exc:
            frame, error = None, str(exc)
        if guest_boundary(board) != before:
            raise BoundaryChanged('Host display sampling changed the CPU/tick/IRQ boundary')
        self.last_error[instance] = error
        if frame is None:
            return None
        return Screenshot(self._label(output), instance, frame.png, frame.rgb, frame.raw,
                          frame.state['width'], frame.state['height'],
                          None, board.instructions, board.virtual_ticks, frame.state)

    def screenshot(self, output='lcd'):
        """`Screenshot` (PNG bytes in `.png`, decoded `.rgb`, `.metadata`); raises `NoFrame`."""
        shot = self.capture(output)
        if shot is None:
            raise NoFrame(f'{output}: {self.last_error[self.instance(output)]}')
        return shot

    # Frame clock
    def frame_period_ticks(self):
        clocks=[d['state']['frame_period_ticks'] for d in self.board.state()['bus']['devices']
                if d['kind']=='display-timing']
        if len(clocks)!=1 or not clocks[0]:
            raise RuntimeError('Recording requires one declared native display period')
        return clocks[0]

    # Recording
    def record(self, directory, every_n_frames=1, max_frames=60, *, output='lcd', timeout_instructions=None,
               until=None, step=20_000, skip_unchanged=False):
        """Run the board and write a PNG sequence, one sample per `every_n_frames` virtual display
        frames (ticks // declared native period, an unmeasured model period; independent
        of whether the output's timing generator runs). Stops after `max_frames` PNGs, the
        instruction `timeout_instructions`, a board failure, or when `until(tb)` is true. Emits a
        `display.frame` event per PNG (output, instance, frame_count, index, ticks, path).
        Frames where the output has no plane are skipped (counted in `Recording.skipped`).
        `directory` must be new."""
        if type(every_n_frames) is not int or every_n_frames < 1:
            raise ValueError('every_n_frames must be a positive integer')
        directory = Path(directory)
        directory.mkdir(parents=True, exist_ok=False)
        board, period = self.board, self.frame_period_ticks()
        recording = Recording(directory, self._label(output))
        start = board.instructions
        next_frame = board.virtual_ticks // period + 1
        last_png = None
        while True:
            if board.failure is not None:
                recording.stopped = 'failure'
                break
            if until is not None and until(self.tb):
                recording.stopped = 'until'
                break
            if len(recording.frames) >= max_frames:
                recording.stopped = 'max_frames'
                break
            if timeout_instructions is not None and board.instructions - start >= timeout_instructions:
                recording.stopped = 'timeout'
                break
            self.tb.run(step)
            frame_index = board.virtual_ticks // period
            if frame_index < next_frame:
                continue
            next_frame = frame_index + every_n_frames
            shot = self.capture(output)
            if shot is None or (skip_unchanged and shot.png == last_png):
                recording.skipped += 1
                continue
            last_png = shot.png
            path = directory / f'frame-{len(recording.frames):06d}.png'
            path.write_bytes(shot.png)
            meta = {**shot.metadata, 'index': len(recording.frames), 'virtual_frame': frame_index,
                    'path': str(path)}
            recording.frames.append(meta)
            events.emit(board, 'display.frame', output=shot.output, instance=shot.instance,
                        frame_count=shot.frame_count, index=meta['index'], virtual_frame=frame_index,
                        path=str(path))
        return recording

    # Native external input
    def set_hdmi_connected(self, connected):
        """Plug or unplug the display on the body's HDMI cable."""
        if type(connected) is not bool:
            raise ValueError('HDMI cable state must be boolean')
        self.board.set_hdmi_connected(connected, source='testbed display input')
        events.emit(self.board, 'hdmi.connection', connected=connected)


class display_changed(Pred):
    """True once the output's PNG bytes differ from its first sample after the wait began
    (an output with no frame counts as a distinct state). `region=(x0, y0, x1, y1)` compares only
    that pixel rectangle of the RGB image."""

    def __init__(self, output='lcd', region=None):
        self.output, self.region, self.baseline = output, region, None

    def _key(self, tb):
        shot = tb.display.capture(self.output)
        if shot is None:
            return None
        if self.region is None:
            return shot.png
        x0, y0, x1, y1 = self.region
        return np.ascontiguousarray(shot.rgb[y0:y1, x0:x1]).tobytes()

    def begin(self, tb):
        self.baseline = ('set', self._key(tb))

    def __call__(self, tb):
        if self.baseline is None:
            self.begin(tb)
            return False
        return self._key(tb) != self.baseline[1]


class display_matches(Pred):
    """True when `fn(rgb)` (uint8 array, height x width x 3) is true for the output's current frame."""

    def __init__(self, output, fn):
        self.output, self.fn = output, fn

    def __call__(self, tb):
        shot = tb.display.capture(self.output)
        return shot is not None and bool(self.fn(shot.rgb))
