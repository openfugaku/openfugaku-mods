"""Run the linked halation mod on the Rust CPU against synthetic requests.

The stock boundaries (metadata_begin_compression and the compression start
lib/still-passes wraps, the core-1 submitter) and the
engine's three stages are stubbed at their own addresses, so these tests
check the mod's decisions: which encode gets halation, which rows each core
takes, the cache maintenance around them, the statuses and the settings
section. The engine's pixels are lib/halation's qualification; shots on a
booted board are the walkthroughs.
"""
from pathlib import Path
import math
import struct
import unittest

from elftools.elf.elffile import ELFFile

DIRECTORY = Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture

WIDTH, HEIGHT, PITCH = 4896, 3264, 9888
PLANE = 0x46aa47c0
CACHED_PLANE = PLANE & ~(1 << 30)
ACCUMULATOR_BYTES = ((2 * 306 + 7) & ~7) * 4      # X70_EFFECT_HALO_ACCUMULATOR_BYTES (lib/effect-arena)
ROWS, COLUMNS = 204, 306
# Core 1 extracts cell rows FIRST..SPLIT-1 (104 of 204), CPU0 the rest:
# both ends on a reduced-plane cache line and inside the raster.
FIRST, SPLIT = 8, 112
LINE = 32
SPAN = (HEIGHT - 1) * PITCH + WIDTH * 2    # first pixel to last
UNIT = 0x1000
CONTINUOUS_DRIVE = 1
APPLIED, BUILDING = 0, 2


class HalationFixture(unittest.TestCase):
    mods = ('halation',)

    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime(cls.mods[0])
        cls.symbols = modtest.mod.build.read_symbols('app')
        with (cls.build/'mods.elf').open('rb') as stream:
            cls.symbols.update({s.name: s['st_value'] for s in
                ELFFile(stream).get_section_by_name('.symtab').iter_symbols()})
        # lib/core1-job's state words in halation's struct FM_CoreJob.
        for offset, field in enumerate(('live', 'started', 'done', 'canceled', 'stalled', 'outstanding', 'nonce',
                                        'abandoned', 'abandoned_at', 'abandons', 'releases')):
            cls.symbols[f'halation_core1_{field}'] = cls.symbols['halation_core1'] + 4 * offset

    def setUp(self):
        self.f = NativeFixture(self.build, extra_sections=('overlay4a',))
        s, h = self.symbols, self.f.h
        self.s = s
        self.calls, self.jobs, self.cache, self.events, self.walks = [], [], [], [], []
        self.lit = 120
        h.stub(s['metadata_begin_compression'], lambda c: self.calls.append('stock') or 0,
               label='Stock begin handler')
        h.stub(s['metadata_start_compression'], 0, label='Stock compression start')
        # lib/core1-job admission against stubbed kernel boundaries: a free
        # core-1 worker slot (or none), and the job message recorded.
        self.slot_free = True
        h.stub(s['dispatch_poll_reserved_wait'], lambda c: 0 if self.slot_free else 0xffffffce,
               label='Core-1 worker slot semaphore poll: free, or none (-50)')
        h.stub(s['dispatch_enter_nested_critical'], 0, label='Kernel critical section')
        h.stub(s['dispatch_leave_nested_critical'], 0, label='Kernel critical section')
        h.stub(s['dispatch_current_task'], 0x2a, label='Current task id')
        def submit(context):
            words = struct.unpack('<7I', context.read(struct.unpack('<HBBII', context.read(context.arg(1), 12))[4], 28))
            nonce, = struct.unpack('<I', context.read(words[3], 4))
            self.job_rows = struct.unpack('<3I', context.read(words[3] + 4, 12))    # columns, first, split
            self.jobs.append((1, words[2], nonce, words[4] & 0xff))
            self.events.append(('submit',))
            self.completions.append((words[5], words[6]))
            return 0
        h.stub(s['dispatch_send_message'], submit, label='Kernel message to the core-1 worker: records the job')
        self.completions = []
        self.job_rows = (COLUMNS, FIRST, SPLIT)
        self.hold_completions = False
        h.stub(s['core1_release_worker_slot'], 0, label='Stock completion: the worker slot is freed')
        # Per bounded wait, in order: 1 core 1 finished, 0 it did not.
        self.core1_finishes = 1
        # A worker that misses the bounded wait: None never starts; 'early'
        # claims and reads live before CPU0 cancels; 'late' claims before the
        # cancel and reads live after it; 'stall' claims and never answers.
        self.worker = None
        def put(context, name, value):
            context.write(s[name], struct.pack('<I', value))
        def wait(context):
            job = context.arg(1)
            self.assertEqual(job, self.jobs[-1][2], 'waits for the job it submitted')
            self.assertEqual(self.f.get(self.s['halation_core1_live']), job, 'core 1 may run it')
            finished = self.core1_finishes.pop(0) if isinstance(self.core1_finishes, list) else self.core1_finishes
            if not finished and self.worker:
                put(context, 'halation_core1_started', job)    # the worker's claim
                self.worker_saw = context.u32(s['halation_core1_live']) if self.worker == 'early' else None
            return finished
        h.stub(s['FM_CoreJobs_wait'], wait, label='Core 1 finishes the job (or not, per test)')
        def settle(context):
            # Runs after CPU0's cancel and claim check: the worker's second step.
            job = context.arg(1)
            self.settled.append(job)
            if self.worker == 'stall':
                context.ret(0xffffffff)
                return
            live = self.worker_saw if self.worker == 'early' else context.u32(s['halation_core1_live'])
            put(context, 'halation_core1_done' if live == job else 'halation_core1_canceled', job)
        self.settled = []
        # The 10 ms kernel tick: a fake clock, one tick per read.
        self.clock = 5000
        def ticks(context):
            self.clock += 1
            return self.clock
        h.stub(s['FM_CoreJobs_ticks'], ticks, label='Kernel tick (fake clock, +1 per read)')
        self.logs = []
        def log(context):
            text = b''
            while not text.endswith(b'\0') and len(text) < 64:
                text += context.read(context.arg(0) + len(text), 1)
            self.logs.append((text.rstrip(b'\0').decode(), context.arg(1)))
            return 0
        h.stub(s['FM_Log_text'], log, label='Event log text: recorded')
        h.observe(s['FM_CoreJobs_settle'], settle,
                  label="Core 1's live read and answer, between CPU0's cancel and its bounded settle")
        self.accumulators = []
        def stage(name, result):
            def run(context):
                self.calls.append((name, context.arg(3), context.arg(4)) if name != 'mask' else (name,))
                self.events.append(self.calls[-1])
                if name == 'extract':
                    raster = struct.unpack('<4I', self.f.h.read(context.arg(0), 16))
                    self.raster = raster
                    self.planes = struct.unpack('<4I', self.f.h.read(context.arg(2), 16))
                    self.accumulators.append(context.arg(5))
                return result() if callable(result) else result
            return run
        self.extract_result = 0
        h.stub(s['x70_halo_extract'], stage('extract', lambda: self.extract_result), label='Engine extraction')
        self.live = None
        def job_entry(context):
            if self.live is not None:
                context.write(s['halation_core1_live'], struct.pack('<I', self.live))
        h.observe(s['halation_core1_job'], job_entry,
                  label='CPU0 made this job live (core-1 jobs run directly)')
        h.stub(s['x70_halo_mask_source'], stage('mask', lambda: 1 if self.lit else 0),
               label='Engine mask stage: the source (1: cells to spread)')
        h.stub(s['x70_halo_spread'], 0, label='Engine mask stage: one spread')
        h.stub(s['x70_halo_mask_light'], lambda c: self.lit, label='Engine mask stage: the light (lit cells)')
        # With self.glow set, compositing changes the plane: every byte of
        # the raster row the first row of lib/plane-mark's grid samples.
        self.glow, self.developed = False, {}
        composite = stage('composite', 1)
        def composite_and_glow(context):
            result = composite(context)
            if self.glow:
                data, width, height, stride = struct.unpack('<4I', self.f.h.read(context.arg(0), 16))
                address = (data + height // 64 * stride) | (1 << 30)
                row = self.f.h.read(address, width * 2)
                self.developed.setdefault(address, row)
                self.f.h.write(address, bytes(b ^ 1 for b in row))
            return result
        h.stub(s['x70_halo_composite'], composite_and_glow, label='Engine compositing (changes one plane row with glow set)')
        h.stub(s['x70_halo_lit_bounds'], lambda c: 0,
               label='No lit rectangle: CPU0 composites the whole plane (two-core bands: lib/halation and test_two_cores.py)')
        # Every range is recorded; one flagged FM_CACHES_MAY_WALK (a walk at 128 KiB or more, lib/caches) is also kept in bulk.
        self.bulk = []
        def maintain(c):
            kind = {0: 'clean', 1: 'invalidate', 2: 'clean_invalidate'}[c.arg(2)]
            entry = (kind, c.arg(0), c.arg(1))
            self.cache.append(entry)
            self.events.append(('cache', entry))
            if c.arg(3) & 1:
                self.bulk.append(entry)
            return 1
        self.maintain = maintain
        self.record_cache()
        # Core 1's retirement of FujiMod's cached memory
        # at the claim (lib/core1-caches). Kept apart from the per-range
        # record, which several tests expect empty for a shot that does
        # nothing.
        self.after_claim = None
        def drop(c):
            if self.after_claim:
                self.after_claim(c)
            self.walks.append('core1_caches_drop')
            self.events.append(('walk', 'core1_caches_drop'))
            return 0
        h.stub(s['FM_Core1Caches_drop'], drop, label="Core 1's retirement of FujiMod's cached memory: recorded")
        self.request = h.alloc(0x148)
        state, self.event = h.alloc(0x30), h.alloc(0x20)
        self.f.put(state + 0x28, self.request)
        self.f.put(self.event + 0x1c, state)
        self.attempt = 1
        self.set_drive(0)

    def record_cache(self):
        for name in ('FM_Caches_transfer', 'FM_Caches_transferEnclosing'):
            self.f.h.stub(self.s[name], self.maintain, label='Cache maintenance: recorded')

    def run_real_job(self, nonce):
        """The core-1 job with the real cache maintenance (the caller unstubs the engine), every store outside
        the plane allowed: a store to the plane (either alias) fails the call. The maintenance is not recorded: a callback
        for each of the job's 832 sampled rows costs the harness more the longer the call runs, minutes in all."""
        for name in ('FM_Caches_transfer', 'FM_Caches_transferEnclosing'):
            self.f.h.unstub(self.s[name])
        size = HEIGHT * PITCH
        outside = [(0, CACHED_PLANE), (CACHED_PLANE + size, PLANE), (PLANE + size, 1 << 32)]
        self.run_job(nonce, live=nonce, allowed_stores=outside, max_instructions=200_000_000)

    def set_drive(self, mode):
        self.f.put(self.s['ui_input_settings'] + 0x10, mode)

    def decode(self, text):
        data = text.encode()
        address = self.f.h.alloc(len(data) + 1, data=data + b'\0')
        # A loaded strength builds the tables (about 3.7 M instructions).
        return self.f.call(self.s['halation_decode'], (address, len(data)), max_instructions=20_000_000)

    def encode(self):
        out = self.f.h.alloc(96)
        writer = self.f.h.alloc(36, data=struct.pack('<9I', out, 96, 0, 0, 0, 0, 0, 0, 0))
        status = self.f.call(self.s['halation_encode'], (writer,))
        length = struct.unpack('<I', self.f.h.read(writer + 8, 4))[0]
        return status, self.f.h.read(out, length).decode()

    def request_fields(self, *, kind=1, synchronized=1, attempt=1, width=WIDTH, height=HEIGHT, plane=PLANE,
                       pitch=PITCH, scale=(UNIT, UNIT), destination=None):
        """The primary request; width, height, plane and pitch are its Resize
        packet's source, destination the encoded size (default the source)."""
        f, r = self.f, self.request
        out_width, out_height = destination or (width, height)
        self.attempt = attempt     # a retry is a begin without a new compression start
        f.put(r + 0x08, attempt)
        f.put(r + 0x0c, kind)
        f.put(r + 0xc0, synchronized)
        f.put(r + 0xa0, out_width)
        f.put(r + 0xa4, out_height)
        controls = [scale[0], scale[1], plane, pitch // 2, width, height]
        f.h.write(r + 0xa0 + 0x3c + 8, struct.pack('<6I', *controls))
        self.plane_rows = (plane & ~(1 << 30), height * pitch)

    def take_runner_ranges(self):
        """Move lib/still-passes' own maintenance of the plane out of the shot's record: whole rows cleaned and
        invalidated before the first pass, and cleaned after the last stage. What is left is halation's."""
        self.runner = []
        opening, closing = ('clean_invalidate', *self.plane_rows), ('clean', *self.plane_rows)
        if self.cache[:1] == [opening]:
            self.runner.append(self.cache.pop(0))
            self.events.remove(('cache', opening))
            if self.cache[-1:] == [closing]:
                self.runner.append(self.cache.pop())
                self.events.remove(('cache', closing))

    def develop(self):
        """A new exposure of the same scene: development rewrites the plane
        rows compositing changed with their developed bytes."""
        for address, row in self.developed.items():
            self.f.h.write(address, row)
        self.developed.clear()

    def shot(self):
        self.calls.clear(); self.jobs.clear(); self.cache.clear(); self.events.clear()
        if self.attempt == 1:
            self.f.call(self.s['x70_still_start_stream_primary'], (2, self.request, 0))
        self.f.call(self.s['x70_still_begin'], (self.event,))
        self.assertEqual(self.calls[-1], 'stock', 'stock begin runs last, once')
        self.take_runner_ranges()
        self.assertEqual(self.calls.count('stock'), 1)
        calls = [c for c in self.calls if c != 'stock']
        # Core 1's worker runs each sent request's completion after its job
        # function (a stalled one never returns).
        if self.worker != 'stall' and not self.hold_completions:
            for function, index in self.completions:
                self.f.call(function, (index,))
            self.completions.clear()
        return calls

    def status(self):
        return self.f.get(self.s['halation_last_status'])

    def run_job(self, nonce, live=None, **call):
        """Run the core-1 job here; `live` is the job CPU0 has made live, or
        None for whatever CPU0 left."""
        self.live = live
        payload = self.f.h.alloc(16, data=struct.pack('<4I', nonce, *self.job_rows))
        self.calls.clear(); self.cache.clear(); self.walks.clear(); self.bulk.clear(); self.events.clear()
        self.accumulators.clear()
        self.assertEqual(self.f.call(self.s['halation_core1_job'], (payload, 16), **call), 0)
        self.assertEqual(self.bulk, [], 'no range may walk the whole cache (FM_CACHES_MAY_WALK)')
        # Core 1 extracts one cell row at a time (its sampled rows invalidated just before): one range per run.
        calls = []
        for c in self.calls:
            if calls and c[0] == calls[-1][0] == 'extract' and calls[-1][1] + calls[-1][2] == c[1]:
                calls[-1] = ('extract', calls[-1][1], calls[-1][2] + c[2])
            else:
                calls.append(c)
        return calls

    def assert_core1_safe(self, data, width, height, first, split):
        """The core-1 job's cache invariants (lib/caches README "Whole-cache walks"): no whole-cache walk, only
        the retirement of FujiMod's cached memory at the claim and the hand-back; on the plane only invalidates, one of each row
        the extraction samples (every second row of its cell rows, 16 rows a cell here), each before the
        extraction of its cell row; the accumulators clean and invalidated after the last extraction."""
        self.assertEqual(self.walks, ['core1_caches_drop'] * 2)
        self.assertEqual(self.events[0], ('walk', 'core1_caches_drop'), 'the claim retires FujiMod memory first')
        end = data + (height - 1) * PITCH + width * 2
        plane_ops = [op for op in self.cache if data <= op[1] < end]
        sampled = [('invalidate', data + y * PITCH, width * 2) for y in range(first * 16, min(split * 16, height), 2)]
        self.assertEqual(plane_ops, sampled, 'core 1 never cleans (writes back) plane lines; it invalidates the rows '
                                             'it samples, once each')
        extracts = [i for i, e in enumerate(self.events) if e[0] == 'extract']
        self.assertEqual([self.events[i][1:] for i in extracts], [(row, 1) for row in range(first, split)])
        for i in extracts:
            row = self.events[i][1]
            rows = {('cache', ('invalidate', data + y * PITCH, width * 2))
                    for y in range(row * 16, min(row * 16 + 16, height), 2)}
            self.assertLessEqual(rows, set(self.events[:i]), f'cell row {row} read before its rows were invalidated')
        accumulators = ('cache', ('clean_invalidate', self.accumulators[-1], ACCUMULATOR_BYTES))
        self.assertIn(accumulators, self.events[extracts[-1]:], 'the accumulators leave no dirty line in the arena')

    # Every shot that applies halation: CPU0 extracts its rows, masks and
    # (with no lit rectangle) composites every tile row, then publishes the whole plane.
    CPU0_EXTRACTS = [('extract', 0, FIRST), ('extract', SPLIT, ROWS - SPLIT)]
    CPU0_ALL = CPU0_EXTRACTS + [('extract', FIRST, SPLIT - FIRST)]
    APPLIED_STAGES = CPU0_EXTRACTS + [('mask',), ('composite', 0, ROWS + 1)]
    CPU0_STAGES = CPU0_ALL + [('mask',), ('composite', 0, ROWS + 1)]
    WHOLE_PLANE = ('clean_invalidate', CACHED_PLANE, HEIGHT * PITCH)   # each row with its padding

    def assert_plane_coherent(self, data=CACHED_PLANE, height=HEIGHT):
        """The source's plane rows, each with its padding, in CPU0's cache through one shot. Exactly these calls
        maintain them:
        - the pass runner: clean and invalidate before the first pass, clean after the last (take_runner_ranges);
        - halation: clean and invalidate as the last call before core 1's submit, and, when it composited, once more
          as its last call.
        What the calls are for is checked too. At the start every row counts as stale and dirty, and the runner's own
        calls do not count: halation answers for its own reads.
        - CPU0 extracts and composites only rows it holds no stale line of.
        - Core 1 gets its job, and the encoder's DMA the finished plane, only without a dirty line: each reads
          memory, and a line written back late would land under core 1's reads."""
        size = height * PITCH
        whole = ('clean_invalidate', data, size)
        self.assertEqual(self.runner, [whole, ('clean', data, size)],
                         'the pass runner maintains whole rows before the first pass and after the last')
        composited = any(event[0] == 'composite' for event in self.events)
        self.assertEqual([op for op in self.cache if op[1] < data + size and data < op[1] + op[2]],
                         [whole] * (2 if composited else 1), 'halation maintains whole rows, padding included')
        if composited:
            self.assertEqual(self.cache[-1], whole, 'the composited rows are published last')
        if ('submit',) in self.events:
            self.assertEqual(self.events.index(('cache', whole)), self.events.index(('submit',)) - 1,
                             'the whole-plane clean comes right before the core-1 job')
        rows = range(height)
        stale, dirty = set(rows), set(rows)
        for event in self.events:
            if event[0] == 'cache':
                _, start, length = event[1]      # on the plane only clean_invalidate, checked above
                covered = {y for y in rows if start <= data + y * PITCH and data + (y + 1) * PITCH <= start + length}
                dirty -= covered
                stale -= covered
            elif event[0] == 'submit':
                self.assertFalse(dirty, 'core 1 reads the source while CPU0 holds dirty lines of it')
            elif event[0] in ('extract', 'composite'):
                self.assertFalse(stale, f'CPU0 reads stale lines of the source: {event}')
                if event[0] == 'composite':
                    dirty = set(rows)
        self.assertFalse(dirty, 'the encoder reads the plane before CPU0 wrote its pixels back')


class ShotTests(HalationFixture):
    def test_capture_resize_reads_halation_and_primary_reuses_it(self):
        self.assertEqual(self.decode('{"strength":"medium"}'), 1)
        self.glow = True
        self.f.put(self.s['ui_input_settings'] + 0x6c, 2)
        stage = self.f.h.alloc(0x500, data=bytes(0x500))
        image = self.f.h.alloc(28, data=struct.pack('<7I', 0, PLANE, SPAN, PITCH,
                                                   WIDTH * 2, HEIGHT, 0))
        resize_inputs = []

        def resize(context):
            self.assertEqual(context.arg(1), image)
            address = PLANE + HEIGHT // 64 * PITCH
            resize_inputs.append(context.read(address, 4))
            return 1

        self.f.h.stub(self.s['record_prepare_capture_planes'], resize,
                      label='Native Resize receives the post-effect MainYC pixels')
        tracker = self.s['FM_RecordFrameSinkPrepareTracker']
        self.assertEqual(self.f.call(tracker, (stage, image, 0, 0, 0)), 1)
        self.assertEqual(self.f.get(self.s['halation_shots']), 0)
        tracker_pixels = resize_inputs.pop()
        prepare = self.s['x70_frame_sink_prepare']
        select_encode = self.s['FM_StillCaptureSelectEncode']
        self.assertEqual(self.f.call(prepare, (stage, image, 0, 0, 1)), 1)
        self.assertEqual(self.f.get(self.s['halation_shots']), 1)
        original = self.developed[PLANE + HEIGHT // 64 * PITCH]
        self.assertEqual(tracker_pixels, original[:4])
        self.assertEqual(resize_inputs, [bytes(value ^ 1 for value in original[:4])])
        self.assertEqual(self.f.call(prepare, (stage, image, 0, 0, 1)), 1)
        self.assertEqual(resize_inputs[0], resize_inputs[1])

        self.f.call(select_encode, (stage, image))
        for size in ((1920, 1280), (WIDTH, HEIGHT)):
            self.request_fields(destination=size)
            self.assertEqual(self.shot(), [])
        self.assertEqual(self.f.get(self.s['halation_shots']), 1)

        self.f.call(self.s['FM_StillCaptureRelease'], (stage,))
        self.f.call(select_encode, (stage, image))
        self.assertEqual(self.f.call(self.s['FM_StillCaptureEncoding'], ()), 0)

    def test_off_runs_stock_only(self):
        self.request_fields()
        self.assertEqual(self.shot(), [])
        self.assertEqual(self.f.get(self.s['halation_shots']), 0)

    def test_core1_extracts_and_cpu0_writes_the_plane(self):
        self.assertEqual(self.decode('{"strength":"medium"}'), 1)
        self.request_fields()
        self.assertEqual(self.shot(), self.APPLIED_STAGES)
        self.assertEqual(self.status(), APPLIED)
        self.assertEqual(self.raster, (CACHED_PLANE, WIDTH, HEIGHT, PITCH))
        self.assertEqual([(job[0], job[1], job[3]) for job in self.jobs], [(1, self.s['halation_core1_job'], 16)])
        self.assert_plane_coherent()

    def test_the_core1_job_extracts_the_other_rows_and_only_invalidates_the_plane(self):
        self.decode('{"strength":"medium"}')
        self.request_fields()
        self.shot()
        self.assertEqual(self.run_job(77, live=77), [('extract', FIRST, SPLIT - FIRST)])
        self.assertEqual((self.f.get(self.s['halation_core1_started']), self.f.get(self.s['halation_core1_done'])), (77, 77))
        self.assert_core1_safe(CACHED_PLANE, WIDTH, HEIGHT, FIRST, SPLIT)
        self.assertEqual(self.f.call(self.s['halation_core1_job'], (self.f.h.alloc(8), 8)), 1, 'a wrong length is refused')

    def test_core1_never_stores_to_the_plane(self):
        self.decode('{"strength":"medium"}')
        self.request_fields()
        self.shot()
        self.f.h.unstub(self.s['x70_halo_extract'])
        self.run_real_job(78)
        self.assertEqual(self.f.get(self.s['halation_core1_done']), 78)

    def test_per_core_writes_never_share_a_cache_line(self):
        """The cores' caches are not coherent: while both run, no 32-byte line
        holds data both write (accumulators, reduced plane halves)."""
        self.decode('{"strength":"medium"}')
        self.request_fields()
        self.shot()
        shot_cache = list(self.cache)
        cpu0_accumulators = self.accumulators[0]
        self.run_job(self.jobs[0][2], live=self.jobs[0][2])
        core1_accumulators = self.accumulators[-1]
        lines = lambda start, size: set(range(start // LINE, (start + size + LINE - 1) // LINE))
        accumulator_bytes = 2 * COLUMNS * 4
        self.assertFalse(lines(cpu0_accumulators, accumulator_bytes) & lines(core1_accumulators, accumulator_bytes))
        first, split = FIRST * COLUMNS * 2, SPLIT * COLUMNS * 2
        for plane in self.planes[:2]:
            core1 = lines(plane + first, split - first)
            self.assertFalse(core1 & lines(plane, first))
            self.assertFalse(core1 & lines(plane + split, ROWS * COLUMNS * 2 - split))
        # The mask stage leaves core 1's plane rows dirty in CPU0's cache: CPU0
        # cleans them before the job.
        first_plane_op = shot_cache.index(self.WHOLE_PLANE)
        for plane in self.planes[:2]:
            self.assertLess(shot_cache.index(('clean_invalidate', plane + first, split - first)), first_plane_op)

    def test_a_job_core1_never_takes_runs_on_cpu0(self):
        self.decode('{"strength":"medium"}')
        self.request_fields()
        self.core1_finishes = 0
        self.assertEqual(self.shot(), self.CPU0_STAGES)
        self.assertEqual(self.status(), 3)
        self.assertEqual(self.f.get(self.s['halation_core1_live']), 0, 'the job is canceled')
        self.assertEqual(self.settled, [], 'an unclaimed job is not waited for')
        self.assert_plane_coherent()
        # The canceled job reaches core 1 late, during the next shot's work: it touches nothing.
        stale = self.jobs[0][2]
        done = self.f.get(self.s['halation_core1_done'])
        self.assertEqual(self.run_job(stale), [])
        self.assertEqual(self.cache, [])
        self.assertEqual(self.f.get(self.s['halation_core1_canceled']), stale)
        self.assertEqual(self.f.get(self.s['halation_core1_done']), done)
        self.core1_finishes = 1
        self.assertEqual(self.shot(), self.APPLIED_STAGES)
        self.assertEqual(self.status(), APPLIED)
        self.assertNotEqual(self.jobs[0][2], stale, 'a fresh nonce per job')

    def test_no_free_worker_slot_runs_every_row_on_cpu0(self):
        """Core 1 busy or stalled elsewhere: admission does not wait, and CPU0
        extracts every cell row."""
        self.decode('{"strength":"medium"}')
        self.request_fields()
        self.slot_free = False
        self.assertEqual(self.shot(), self.CPU0_STAGES)
        self.assertEqual(self.jobs, [])
        self.assertEqual(self.status(), 3)
        self.slot_free = True
        self.assertEqual(self.shot(), self.APPLIED_STAGES)
        self.assertEqual(self.status(), APPLIED)

    def test_a_request_still_holding_its_slot_runs_the_next_shot_on_cpu0(self):
        """Core 1 has not yet run the last request's completion: halation
        holds at most one worker slot, so the next shot extracts on CPU0."""
        self.decode('{"strength":"medium"}')
        self.request_fields()
        self.hold_completions = True
        self.assertEqual(self.shot(), self.APPLIED_STAGES)
        self.assertEqual(self.shot(), self.CPU0_STAGES)
        self.assertEqual((self.jobs, self.status()), ([], 3))
        self.hold_completions = False
        for function, index in self.completions:
            self.f.call(function, (index,))
        self.completions.clear()
        self.assertEqual(self.shot(), self.APPLIED_STAGES)
        self.assertEqual(self.status(), APPLIED)

    def test_a_worker_that_read_live_before_the_cancel_finishes_the_job(self):
        self.decode('{"strength":"medium"}')
        self.request_fields()
        self.core1_finishes = 0
        self.worker = 'early'
        self.assertEqual(self.shot(), self.APPLIED_STAGES)
        self.assertEqual(self.settled, [self.jobs[0][2]])
        self.assertEqual(self.status(), APPLIED)

    def test_a_worker_that_reads_live_after_the_cancel_acknowledges_it(self):
        """Both sides see the other's store: CPU0 sees the claim, the worker
        sees the cancel. The worker's acknowledgment releases CPU0."""
        self.decode('{"strength":"medium"}')
        self.request_fields()
        self.core1_finishes = 0
        self.worker = 'late'
        self.assertEqual(self.shot(), self.CPU0_STAGES)
        self.assertEqual(self.settled, [self.jobs[0][2]])
        self.assertEqual(self.status(), 3)
        self.assertEqual(self.f.get(self.s['halation_core1_canceled']), self.jobs[0][2])
        self.core1_finishes, self.worker = 1, None
        self.assertEqual(self.shot(), self.APPLIED_STAGES)
        self.assertEqual(self.status(), APPLIED)

    def test_the_real_worker_acknowledges_a_cancel(self):
        """halation_core1_job itself: claim, then the live read; a canceled job
        writes only its claim and its acknowledgment."""
        self.decode('{"strength":"medium"}')
        self.request_fields()
        self.shot()
        done = self.f.get(self.s['halation_core1_done'])
        self.assertEqual(self.run_job(91, live=0), [])
        self.assertEqual(self.cache, [])
        self.assertEqual((self.f.get(self.s['halation_core1_started']), self.f.get(self.s['halation_core1_canceled']),
                          self.f.get(self.s['halation_core1_done'])), (91, 91, done))

    def stall_one_shot(self):
        """A shot whose job core 1 claims and does not finish in time."""
        self.decode('{"strength":"medium"}')
        self.request_fields()
        self.core1_finishes = 0
        self.worker = 'stall'
        self.assertEqual(self.shot(), self.CPU0_EXTRACTS)
        self.assertEqual(self.status(), 5)
        # lib/still-passes logs the run's timing after the passes; the last halation line is the abandon.
        self.assertEqual([l for l in self.logs if l[0].startswith('halation:')][-1],
                         ('halation: core-1 job abandoned; shot without', self.jobs[0][2]))
        return self.jobs[0][2]

    def test_a_worker_paused_past_the_bound_and_resumed_changes_no_plane(self):
        """Core 1 claims the shot's job and pauses before extraction past CPU0's
        settle bound: the shot (status 5) keeps the developed plane, and so
        does every shot until core 1 returns. Then core 1 resumes and
        finishes the real job: it stores nothing to the plane, and after its
        completion the next shot has halation again (no session latch)."""
        stalled = self.stall_one_shot()
        self.assert_plane_coherent()    # and nothing composited (stall_one_shot): the developed plane is kept
        self.assertNotIn('clean', [c[0] for c in self.cache if CACHED_PLANE <= c[1] < CACHED_PLANE + HEIGHT * PITCH],
                         'CPU0 wrote nothing back to the plane')
        self.assertEqual(self.f.get(self.s['halation_applying']), 1, 'tables stay frozen under the stalled job')
        self.assertEqual(self.f.get(self.s['halation_core1_stalled']), 1)
        self.assertEqual(self.f.get(self.s['halation_core1_abandoned']), stalled)
        # Core 1 had read live as this job and paused; CPU0's cancel (live 0) lands there. It resumes and
        # finishes. One callback at the claim, not one for each extracted cell row (run_real_job).
        self.f.h.unstub(self.s['x70_halo_extract'])
        self.after_claim = lambda c: c.write(self.s['halation_core1_live'], struct.pack('<I', 0))
        self.run_real_job(stalled)
        self.after_claim = None
        self.assertEqual(self.f.get(self.s['halation_core1_done']), stalled)
        self.f.h.stub(self.s['x70_halo_extract'], lambda c: self.calls.append(('extract', c.arg(3), c.arg(4))) or 0,
                      label='Engine extraction')
        self.record_cache()
        # Done, but the job function has not returned (no completion yet):
        # the next shot still skips halation and touches nothing.
        shots = self.f.get(self.s['halation_shots'])
        self.core1_finishes, self.worker = 1, None
        self.hold_completions = True
        self.assertEqual(self.shot(), [], 'quarantined: no halation, no stages')
        self.assertEqual((self.status(), self.f.get(self.s['halation_shots'])), (5, shots))
        self.assertEqual((self.jobs, self.cache), ([], []), 'no core-1 job, no cache maintenance')
        self.assertEqual(self.logs[-1], ('halation: core-1 job quarantined; shot without', stalled))
        self.assertEqual(self.f.get(self.s['halation_skipped']), 1)
        # Core 1 runs the job's completion: the next shot has halation again.
        self.hold_completions = False
        for function, index in self.completions:
            self.f.call(function, (index,))
        self.completions.clear()
        self.assertEqual(self.shot(), self.APPLIED_STAGES)
        self.assertEqual(self.status(), APPLIED)
        self.assertEqual(len(self.jobs), 1, 'core 1 takes the next job')
        self.assertEqual((self.f.get(self.s['halation_core1_stalled']), self.f.get(self.s['halation_core1_releases'])), (0, 1))
        self.assertIn(('halation: core 1 returned; halation resumes', 1), self.logs)
        self.assertEqual(self.f.get(self.s['halation_applying']), 0)

    def test_a_setting_changed_under_quarantine_is_built_when_core1_returns(self):
        stalled = self.stall_one_shot()
        ready = self.f.get(self.s['halation_ready'])
        self.decode('{"strength":"ultra"}')   # tables frozen: not rebuilt now
        self.assertEqual(self.f.get(self.s['halation_ready']), ready)
        self.assertNotEqual(ready & 0xff, 4)
        self.core1_finishes, self.worker = 1, None
        for function, index in self.completions:
            self.f.call(function, (index,))
        self.completions.clear()
        self.f.max_instructions = 40_000_000     # the shot rebuilds the tables (about 3.7 M)
        self.assertEqual(self.shot(), self.APPLIED_STAGES)
        self.assertEqual(self.status(), APPLIED)
        self.assertEqual(self.f.get(self.s['halation_ready']) & 0xff, 4, 'ULTRA tables built on release')

    def test_a_release_by_another_caller_still_resumes_halation(self):
        """Another reader of the quarantine (lib/effect-arena's take) may
        release it before halation's next shot: halation still unfreezes
        its tables and applies."""
        self.stall_one_shot()
        self.core1_finishes, self.worker = 1, None
        for function, index in self.completions:
            self.f.call(function, (index,))
        self.completions.clear()
        self.assertEqual(self.f.call(self.s['FM_CoreJobs_quarantined'], (self.s['halation_core1'],)), 0)
        self.assertEqual(self.f.get(self.s['halation_applying']), 1)
        self.assertEqual(self.shot(), self.APPLIED_STAGES)
        self.assertEqual((self.status(), self.f.get(self.s['halation_applying'])), (APPLIED, 0))

    def page_text(self):
        """The FILM EFFECTS row's value text (an FM_Text: resource word, then UTF-8)."""
        text = self.f.h.alloc(52)
        self.f.call(self.s['Halation_pageText'], (text,))
        return self.f.h.read(text + 4, 48).split(b'\0')[0]

    def test_a_wedged_core1_pauses_halation_visibly(self):
        """Core 1 never returns: shots skip halation; after 30 s of ticks the
        state is wedged, status 8, and the menu row reads PAUSED."""
        stalled = self.stall_one_shot()
        self.core1_finishes = 1
        self.assertEqual(self.shot(), [])
        self.assertEqual(self.status(), 5)
        self.clock += 3000
        self.assertEqual(self.shot(), [])
        self.assertEqual((self.status(), self.f.get(self.s['halation_paused'])), (8, 1))
        self.assertIn(('halation: core 1 wedged; halation paused', stalled), self.logs)
        self.assertEqual(self.page_text(), b'PAUSED')
        # Core 1 finally returns: halation and the row come back.
        self.worker = None
        for function, index in self.completions:
            self.f.call(function, (index,))
        self.completions.clear()
        self.assertEqual(self.shot(), self.APPLIED_STAGES)
        self.assertEqual((self.status(), self.f.get(self.s['halation_paused'])), (APPLIED, 0))
        self.assertNotEqual(self.page_text(), b'PAUSED')

    def test_the_join_is_bounded_in_ticks(self):
        """With the real waits, a claimed job that never finishes holds CPU0
        for HALATION_JOIN_TICKS plus the settle, in ticks, not polls."""
        self.decode('{"strength":"medium"}')
        self.request_fields()
        for name in ('FM_CoreJobs_wait', 'FM_CoreJobs_settle'):
            self.f.h.remove(self.s[name])
        claimed = []
        self.f.h.observe(self.s['FM_CoreJobs_wait'],
                         lambda c: claimed.append(self.clock) or c.write(self.s['halation_core1_started'], struct.pack('<I', c.arg(1))),
                         label='Core 1 claims and never finishes')
        self.worker = 'stall'
        self.shot()
        self.assertEqual(self.status(), 5)
        waited = self.clock - claimed[0]
        self.assertGreaterEqual(waited, 40 + 2)
        self.assertLessEqual(waited, 40 + 2 + 4)
        self.assertGreaterEqual(self.f.get(self.s['halation_last_join_ticks']), 42)

    def test_a_fast_job_is_joined_with_the_real_wait(self):
        self.decode('{"strength":"medium"}')
        self.request_fields()
        for name in ('FM_CoreJobs_wait', 'FM_CoreJobs_settle'):
            self.f.h.remove(self.s[name])
        self.f.h.observe(self.s['FM_CoreJobs_wait'],
                         lambda c: c.write(self.s['halation_core1_done'], struct.pack('<I', c.arg(1))),
                         label='Core 1 already finished')
        self.assertEqual(self.shot(), self.APPLIED_STAGES)
        self.assertEqual(self.status(), APPLIED)
        self.assertLessEqual(self.f.get(self.s['halation_last_join_ticks']), 3)

    def test_an_engine_refusal_finishes_the_core1_job(self):
        self.decode('{"strength":"medium"}')
        self.request_fields()
        self.extract_result = 0xffffffea
        self.core1_finishes = 0
        self.assertEqual(self.shot(), self.CPU0_EXTRACTS[:1], 'CPU0 stops at the first refusal')
        self.assertEqual(self.status(), 4)
        self.assertEqual(self.f.get(self.s['halation_core1_live']), 0, 'the job is canceled, not left live')

    def test_no_lit_cell_skips_compositing(self):
        self.decode('{"strength":"weak"}')
        self.request_fields()
        self.lit = 0
        self.assertEqual(self.shot(), self.CPU0_EXTRACTS + [('mask',)])
        self.assertEqual(len(self.jobs), 1)
        self.assertEqual(self.status(), APPLIED)

    def test_only_the_primary_first_attempt_gets_halation(self):
        self.decode('{"strength":"strong","color":"neutral"}')
        for fields in (dict(attempt=2), dict(kind=2), dict(kind=0), dict(synchronized=0),
                       dict(width=WIDTH + 16), dict(height=HEIGHT + 8), dict(width=4081), dict(pitch=WIDTH * 2 - 4),
                       dict(plane=PLANE + 4), dict(plane=PLANE + 8), dict(plane=0)):
            with self.subTest(**fields):
                self.request_fields(**fields)
                self.assertEqual(self.shot(), [])
                self.assertEqual((self.cache, self.jobs), ([], []))
        self.request_fields()
        self.assertEqual(self.shot(), self.APPLIED_STAGES)

    def check_source(self, **fields):
        """One source image_warp reads: core 1's rows, and the lines it
        invalidates, lie inside the raster; its reduced-plane rows are whole
        lines; CPU0 composites and publishes the source's rows."""
        self.decode('{"strength":"medium"}')
        self.request_fields(**fields)
        width, height = fields.get('width', WIDTH), fields.get('height', HEIGHT)
        data = fields.get('plane', PLANE) & ~(1 << 30)
        columns, rows = -(-width // 16), -(-height // 16)
        step = 16 // math.gcd(columns, 16)
        split = -(-((rows + step) // 2) // step) * step
        first = step
        if split >= rows or first >= split:
            first = split = 0
        extracts = ([('extract', 0, first)] if first else []) + [('extract', split, rows - split)]
        self.assertEqual(self.shot(), extracts + [('mask',), ('composite', 0, rows + 1)])
        self.assertEqual(self.status(), APPLIED)
        self.assertEqual(self.raster, (data, width, height, PITCH))
        self.assert_plane_coherent(data, height)
        if not split:
            self.assertEqual(self.jobs, [])
            return
        self.assertEqual(self.job_rows, (columns, first, split))
        self.assertEqual(first * columns * 2 % LINE, 0)
        self.assertEqual(split * columns * 2 % LINE, 0)
        self.assertLessEqual(abs(2 * (split - first) - rows), 2 * step, 'about half on core 1')
        self.assertEqual(self.run_job(self.jobs[0][2], live=self.jobs[0][2]), [('extract', first, split - first)])
        self.assert_core1_safe(data, width, height, first, split)

    # The sources image_warp reads (emulator probe, halation-setting.md
    # "Sources"): RAW+JPEG's plane 16 bytes into a cache line, aspect crops,
    # native 16:9 and 1:1 windows of the plane, M and S scaling.
    def test_fine_raw_plane_16_bytes_into_a_line(self):
        self.check_source(plane=PLANE + 0x30)

    def test_65_24_crop(self):
        self.check_source(plane=PLANE + 728 * PITCH, height=1808)

    def test_5_4_crop_16_bytes_into_a_line(self):
        self.check_source(plane=PLANE + 408 * 2, width=4080)

    def test_native_16_9_window(self):
        self.check_source(scale=(UNIT, 4087), destination=(WIDTH, 2760))

    def test_native_1_1_window(self):
        self.check_source(destination=(3264, 3264))

    def test_m_scaled(self):
        self.check_source(scale=(5803, 5803), destination=(3456, 2304))

    def test_s_65_24_scaled_crop(self):
        self.check_source(plane=PLANE + 724 * PITCH, height=1816, scale=(8036, 8036), destination=(2496, 920))

    def test_small_crop(self):
        self.check_source(plane=PLANE + 1452 * PITCH + 2128 * 2, width=640, height=360)

    def test_raw_jpeg_gets_halation_once_per_capture(self):
        """RAW+JPEG encodes the same request twice per capture from one
        plane: the RAF's preview (1920 x 1280 at shift 1), then the JPEG.
        Only the first adds the glow (the JPEG's status 6). The next
        capture, of the same scene with the same file counter (a failed
        write does not advance it), gets it again."""
        self.f.put(self.s['ui_input_settings'] + 0x6c, 2)      # IMAGE QUALITY RAW+JPEG (ccd_raw 2)
        self.decode('{"strength":"medium"}')
        self.slot_free = False      # every pass on CPU0: the stubbed completion frees no worker slot
        self.glow = True
        for preview, jpeg in ((dict(plane=PLANE + 0x30, destination=(1920, 1280), scale=(10443, 10446)),
                               dict(plane=PLANE + 0x30)),
                              (dict(plane=PLANE + 724 * PITCH, height=1816, destination=(1920, 712)),
                               dict(plane=PLANE + 728 * PITCH, height=1808))):
            for capture in range(2):
                with self.subTest(preview=preview, capture=capture):
                    self.develop()
                    shots = self.f.get(self.s['halation_shots'])
                    self.request_fields(**preview)
                    self.assertNotEqual(self.shot(), [])
                    self.assertEqual(self.status(), 3)
                    self.request_fields(**jpeg)
                    self.assertEqual(self.shot(), [], 'the JPEG of the same capture passes through')
                    self.assertEqual((self.cache, self.jobs), ([], []))
                    self.assertEqual(self.status(), 6)
                    self.assertEqual(self.f.get(self.s['halation_shots']), shots + 1)

    def test_a_fresh_capture_after_a_failed_write_gets_halation(self):
        """A JPEG-only capture whose write failed, then the next capture of
        the same scene into the same plane: both get the glow."""
        self.decode('{"strength":"medium"}')
        self.glow = True
        self.request_fields()
        self.assertEqual(self.shot(), self.APPLIED_STAGES)
        self.develop()
        self.assertEqual(self.shot(), self.APPLIED_STAGES, 'the next capture')

    def test_only_a_jpeg_inside_the_previews_source_is_a_repeat(self):
        """lib/still-passes: a preview's record covers the next JPEG only when
        the JPEG's source lies inside the preview's; it is consumed once."""
        self.f.put(self.s['ui_input_settings'] + 0x6c, 2)      # IMAGE QUALITY RAW+JPEG (ccd_raw 2)
        self.decode('{"strength":"medium"}')
        self.glow = True
        self.request_fields(plane=PLANE + 728 * PITCH, height=1808, destination=(1920, 712))
        self.assertNotEqual(self.shot(), [])
        self.request_fields()
        self.assertNotEqual(self.shot(), [], 'a source the preview does not contain is processed')
        self.develop()
        self.request_fields(plane=PLANE + 728 * PITCH, height=1808)
        self.assertNotEqual(self.shot(), [], 'the record was consumed: a later JPEG is fresh')

    def test_a_raw_jpeg_jpeg_is_a_repeat_however_late(self):
        """lib/still-passes: in RAW+JPEG the JPEG's begin follows the
        preview's after the whole chain, the preview's encode and the RAF.
        With several effects on that took more than the 3 s the record once
        lasted on the camera, and the JPEG ran the chain again (NEGATIVE
        inverted back to a washed-out positive). However late, it is a
        repeat."""
        tick = self.s['diagnostic_trace_tick_register']
        self.f.put(self.s['ui_input_settings'] + 0x6c, 2)      # IMAGE QUALITY RAW+JPEG (ccd_raw 2)
        self.decode('{"strength":"medium"}')
        self.glow = True
        self.request_fields(plane=PLANE + 0x30, destination=(1920, 1280), scale=(10443, 10446))
        self.assertNotEqual(self.shot(), [])
        shots = self.f.get(self.s['halation_shots'])
        self.f.put(tick, self.f.get(tick) + 1000)               # 10 s of 10 ms ticks
        self.request_fields(plane=PLANE + 0x30)
        self.assertEqual(self.shot(), [], 'the JPEG of the same capture passes through')
        self.assertEqual((self.status(), self.f.get(self.s['halation_shots'])), (6, shots))
        self.assertEqual(self.f.get(self.s['x70_still_preview_age']), 1000)

    def test_a_raw_only_preview_marks_no_jpeg_only_shot(self):
        """lib/still-passes: RAW only encodes the RAF's preview and no JPEG.
        A JPEG-only shot right after it, into the same plane, is fresh."""
        self.decode('{"strength":"medium"}')
        self.glow = True
        self.f.put(self.s['ui_input_settings'] + 0x6c, 1)      # IMAGE QUALITY RAW
        self.request_fields(destination=(1920, 1280), scale=(10443, 10446))
        self.assertNotEqual(self.shot(), [])
        self.f.put(self.s['ui_input_settings'] + 0x6c, 0)      # FINE
        self.develop()
        self.request_fields()
        self.assertNotEqual(self.shot(), [], 'a JPEG-only shot gets the glow')
        self.assertNotEqual(self.status(), 6)

    def test_the_chain_is_the_sorted_set_of_linked_passes(self):
        start = self.s['__start_fm_still_pass']
        stop = self.s['__stop_fm_still_pass']
        entry = struct.Struct('<3I')
        linked = sorted(address for name, address in self.s.items() if name.startswith('fm_still_pass_'))
        self.assertEqual(linked, list(range(start, stop, entry.size)))
        records = list(entry.iter_unpack(self.f.h.read(start, stop - start)))
        orders = [order for _, _, order in records]
        self.assertEqual(orders, sorted(set(orders)))
        self.assertTrue(all(binding and owner for binding, owner, _ in records))
        self.assertEqual([order for binding, _, order in records if binding == self.s['halation']], [300])

    # S 4:3 and 7:6 read 4364 and 3798 source pixels (lib/picture-shape/exr2/shaped-capture
    # rounds the covering extent to 2 pixels).
    def test_s_4_3_width(self):
        self.check_source(plane=PLANE + 272, width=4364, scale=(8036, 8036), destination=(2224, 1664))

    def test_s_7_6_width(self):
        self.check_source(plane=PLANE + 1088, width=3798, scale=(8036, 8036), destination=(1936, 1664))

    def test_continuous_drive_applies_halation(self):
        self.decode('{"strength":"strong"}')
        self.request_fields()
        self.set_drive(CONTINUOUS_DRIVE)
        self.assertEqual(self.shot(), self.APPLIED_STAGES)
        self.assertEqual(self.status(), APPLIED)

    def test_a_shot_without_tables_for_its_setting_is_skipped(self):
        self.decode('{"strength":"weak"}')
        self.f.h.stub(self.s['x70_halo_prepare'], 0xffffffea, label='Engine refuses the tables')
        self.decode('{"strength":"strong"}')
        self.request_fields()
        self.assertEqual(self.shot(), [])
        self.assertEqual(self.status(), BUILDING)


class SettingsTests(HalationFixture):
    def test_every_current_stored_value_round_trips_and_prepares(self):
        import json
        for s, strength in enumerate(('off', 'weak', 'medium', 'strong', 'ultra')):
            for c, color in enumerate(('warm', 'neutral', 'red')):
                with self.subTest(strength=strength, color=color):
                    self.assertEqual(self.decode(json.dumps(dict(strength=strength, color=color))), 1)
                    self.assertEqual((self.f.get(self.s['halation_strength']), self.f.get(self.s['halation_color'])), (s, c))
                    if s:
                        self.assertEqual(self.f.get(self.s['halation_ready']), s | c << 8 | 1 << 16)
                    status, encoded = self.encode()
                    self.assertEqual(status, 0)
                    expected = dict(strength=strength) if s else {}
                    if c:
                        expected['color'] = color
                    self.assertEqual(json.loads(encoded), expected)
                    self.assertEqual(self.decode(encoded), 1)
                    self.assertEqual((self.f.get(self.s['halation_strength']), self.f.get(self.s['halation_color'])), (s, c))

    def test_every_size_round_trips_and_prepares(self):
        import json
        for z, size in enumerate(('realistic', 'medium', 'large')):
            with self.subTest(size=size):
                self.assertEqual(self.decode(json.dumps(dict(strength='weak', size=size))), 1)
                self.assertEqual(self.f.get(self.s['halation_size']), z)
                self.assertEqual(self.f.get(self.s['halation_ready']), 1 | z << 12 | 1 << 16)
                status, encoded = self.encode()
                self.assertEqual(status, 0)
                self.assertEqual(json.loads(encoded), dict(strength='weak', **(dict(size=size) if z else {})))
        for text in ('{"size":"Large"}', '{"size":"REALISTIC"}', '{"size":"small"}'):
            with self.subTest(text=text):
                self.assertEqual(self.decode(text), 0xffffffea)
                self.assertEqual(self.f.get(self.s['halation_size']), 2)

    def test_capitalized_names_and_the_version_marker_are_refused(self):
        self.decode('{"strength":"weak","color":"red"}')
        for text in ('{"strength":"Weak"}', '{"strength":"WEAK"}', '{"strength":"Ultra"}', '{"color":"Red"}',
                     '{"color":"NEUTRAL"}', '{"strength":"ultra","v":2}', '{"v":1,"strength":"medium"}'):
            with self.subTest(text=text):
                self.assertEqual(self.decode(text), 0xffffffea)
                self.assertEqual((self.f.get(self.s['halation_strength']), self.f.get(self.s['halation_color'])), (1, 2))

    def test_defaults_and_transactional_refusals(self):
        self.decode('{"strength":"ultra","color":"red"}')
        self.assertEqual(self.decode('{}'), 1)
        self.assertEqual((self.f.get(self.s['halation_strength']), self.f.get(self.s['halation_color'])), (0, 0))
        self.decode('{"strength":"weak","color":"red"}')
        for text in ('{"strength":"heavy"}', '{"color":"blue"}', '{"strength":1}', '{"other":"off"}',
                     '{"strength":"weak","size":"small"}', '[]', '{"strength":"ultra","color":"red","v":2}'):
            with self.subTest(text=text):
                self.assertEqual(self.decode(text), 0xffffffea)
                self.assertEqual((self.f.get(self.s['halation_strength']), self.f.get(self.s['halation_color'])), (1, 2))


class RecipeSettingsTests(HalationFixture):
    # Recipe callbacks have no callers in a halation-only image and are
    # correctly garbage-collected. Test them with their actual consumer.
    mods = ('halation', 'recipes')

    def test_recipe_preview_and_restore_rebuild_the_matching_tables(self):
        def apply(strength, color):
            values = self.f.h.alloc(16)
            self.f.h.write(values, struct.pack('<4i', strength, color, 0, 0))
            self.f.call(self.s['FM_CustomSetting_apply'], (2, values, 0), max_instructions=20_000_000)   # FM_CUSTOM_HALATION
        snapshot = self.f.h.alloc(4*9+4)   # struct FM_CustomSnapshot
        apply(1, 2)
        self.f.call(self.s['FM_CustomSettings_snapshot'], (snapshot, 0))
        apply(4, 0)
        self.f.call(self.s['FM_CustomSettings_restore'], (snapshot,), max_instructions=20_000_000)
        self.assertEqual(self.f.get(self.s['halation_ready']), 1 | 2 << 8 | 1 << 16)


if __name__ == '__main__':
    unittest.main()
