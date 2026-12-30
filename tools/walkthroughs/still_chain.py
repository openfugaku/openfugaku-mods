"""What one photograph's still chain did, read from the records the linked chain keeps.

lib/still-passes links one chain per processor family, and each keeps its own record of a run:

- **EXR II** (`x70_still_timing`): a run count and the last chain's kernel-timer counts (3 MHz).
- **X-Processor** (`lib/still-passes/xpp`, the JPEG begin handler): counters only. A main still counts in
  `xpp_still_mains`; `xpp_still_ran` holds the bits of the passes it took, and `xpp_still_refused`,
  `xpp_still_arena_failed` and `xpp_still_aborted` count a refused plane, a missing arena and a stopped run.
  The chain records no total time. It computes in stretches, sleeping after each one that passed
  XPP_STILL_SLICE_MS, and keeps the number of those sleeps for the last run (`xpp_still_yields`), the
  longest stretch in kernel milliseconds (`xpp_still_max_slice`) and, when the passes end, the plane walks
  they made (`xpp_still_walks`). So the reader times the chain from outside: it samples those words after
  every slice the camera executes, and `chain_ms` is the time from the sample that first showed the main
  still counted to the last sample at which one of the chain's records changed. The chain ran at least
  that long.

`still_chain(camera)` selects the reader by the record the build links and refuses a build with neither.
Open it before the photograph (it reads the counts the shot is compared with), take the photograph inside
`watching()`, and call `shot()` after.
"""
from contextlib import contextmanager

EXR2_COUNTS_PER_MS = 3000  # x70_still_timing's kernel timer


class Exr2StillChain:
    kind = 'exr2'

    def __init__(self, camera):
        self.camera, self.timing = camera, camera.symbols['x70_still_timing']
        self.runs = camera.word(self.timing)

    @contextmanager
    def watching(self):
        yield

    def shot(self):
        """The photograph's chain: `ran` (it ran once) and `chain_ms`, its whole time."""
        camera = self.camera
        return dict(ran=camera.word(self.timing) == self.runs + 1,
                    chain_ms=camera.word(self.timing + 4) // EXR2_COUNTS_PER_MS)


class XppStillChain:
    kind = 'xpp'
    COUNTERS = ('xpp_still_mains', 'xpp_still_refused', 'xpp_still_arena_failed', 'xpp_still_aborted')
    LAST_RUN = ('xpp_still_ran', 'xpp_still_walks', 'xpp_still_yields', 'xpp_still_max_slice')

    def __init__(self, camera):
        self.camera = camera
        missing = [name for name in self.COUNTERS + self.LAST_RUN if name not in camera.symbols]
        if missing:
            raise NotImplementedError('This build\'s X-Processor still chain keeps no ' + ', '.join(missing))
        self.before = self._read(self.COUNTERS)
        self._started = self._ended = self._record = None

    def _read(self, names):
        return {name: self.camera.word(self.camera.symbols[name]) for name in names}

    def _observe(self):
        now = self.camera.board.virtual_ticks
        if self._started is None:
            if self.camera.word(self.camera.symbols['xpp_still_mains']) == self.before['xpp_still_mains']:
                return
            self._started = self._ended = now
        record = self._read(self.LAST_RUN[1:])
        if record != self._record:
            self._record, self._ended = record, now

    @contextmanager
    def watching(self):
        """Sample the chain's records after every slice the camera executes in the block."""
        self._started = self._ended = self._record = None
        with self.camera.probing(self._observe):
            yield
        self._observe()

    def shot(self):
        """The photograph's chain: `ran` (one main still, its passes taken, nothing refused, failed or stopped),
        the counters behind that, the chain's own stretch record (`stretch_ms`, `rests`) and `chain_ms`."""
        from tools.walkthroughs.ready_waits import tick_rate
        now, last = self._read(self.COUNTERS), self._read(self.LAST_RUN)
        moved = {name[len('xpp_still_'):]: now[name] - self.before[name] for name in self.COUNTERS}
        ran = (moved == dict(mains=1, refused=0, arena_failed=0, aborted=0) and last['xpp_still_ran'] != 0)
        chain_ms = 0 if self._started is None else (self._ended - self._started) * 1000 // tick_rate(self.camera)
        return dict(ran=ran, chain_ms=chain_ms, **moved, passes=last['xpp_still_ran'], walks=last['xpp_still_walks'],
                    rests=last['xpp_still_yields'], stretch_ms=last['xpp_still_max_slice'])


def still_chain(camera):
    """The reader for the still chain this build links."""
    if 'x70_still_timing' in camera.symbols:
        return Exr2StillChain(camera)
    if 'xpp_still_mains' in camera.symbols:
        return XppStillChain(camera)
    raise NotImplementedError('This build links no still chain record (x70_still_timing or xpp_still_mains)')
