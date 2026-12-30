"""lib/core1-job on the Rust CPU: admission against the stock submitter, the
claim/cancel handshake, the join bounded by the kernel tick (a fake clock)
and the quarantine of an abandoned job until core 1 returns from it.

The kernel boundaries (the slot semaphore poll and signal, the critical
section, the current task, the message send, the stock completion) are stubbed at their own addresses
and recorded; the slot table and worker buffers are stock RAM. Core 1 is the
harness: tests run the job function directly, or stand in for it inside the
library's bounded waits."""
import json
from pathlib import Path
import struct
import unittest

from elftools.elf.elffile import ELFFile

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]

SLOTS, SLOT_BYTES, BUFFER_BYTES = 5, 20, 0x10c
NO_SLOT = 0xffffffce            # -50, E_TMOUT
TASK = 0x2a
STATE = ('live', 'started', 'done', 'canceled', 'stalled', 'outstanding', 'nonce',
         'abandoned', 'abandoned_at', 'abandons', 'releases', 'progress')
JOIN_TICKS, SETTLE_TICKS, WEDGED_TICKS = 40, 2, 3000
PROBE_BASE, PROBE_SIZE = 0x02000000, 0x10000


class ProbeSymbols:
    def __init__(self, values):
        self.values = values

    def entries(self, name):
        return (self.values[name],) if name in self.values else ()

    def ranges(self, entry):
        return None

    def containing(self, address):
        return None


class Core1ProbeHarness:
    def __init__(self, owner, values, image, table):
        from fujimod.emulator.board import make_board
        from fujimod.emulator.definition import Asset, Definition, Image
        from fujimod.emulator.driver_harness import DriverHarness
        from fujimod.emulator.harness_inputs import CallerLayout, CodeImage, HarnessInputs
        from fujimod.emulator.harness_memory import MemoryLayout
        from fujimod.emulator.routine_board import RoutineBoard

        data_start, data_end = values['test_memory']
        data_size = data_end - data_start
        memory_size = max(data_end, PROBE_BASE + PROBE_SIZE)
        code_images = (
            CodeImage('core1-probe', PROBE_BASE, image),
            CodeImage('cpu-submit-async', values['cpu_submit_async'], values['cpu_submit_bytes'], True),
            CodeImage('core1-stock-completion', values['core1_release_worker_slot'], values['release_bytes'], True),
            *(CodeImage(name, address, data, read_only)
              for name, address, data, read_only in values['stock_images']),
        )
        assets = tuple(Asset(code.name, len(code.data)) for code in code_images)
        images = tuple(Image(asset.id, code.address)
                       for asset, code in zip(assets, code_images, strict=True))
        execution = dict(
            processors=[dict(model='cortex-r5f', released=True, mprofile=None,
                             rprofile=dict(cp14_identity=0,
                                           tcm=dict(atcm=dict(bytes=0, reset=0),
                                                    btcm=dict(bytes=0, reset=0))),
                             registers=[['Pstate', 0x13], ['Sp', PROBE_BASE + 0xf000]])],
            ram=[dict(base=0, size=memory_size)],
            mappings=[dict(core=0, address=0, physical=0,
                           size=memory_size, permissions=7),
                      dict(core=0, address=data_start + 0x40000000, physical=data_start,
                           size=data_size, permissions=7),
                      dict(core=0, address=PROBE_BASE + 0x40000000, physical=PROBE_BASE,
                           size=PROBE_SIZE, permissions=7)],
            dma_mappings=[dict(address=0, physical=0, size=memory_size, permissions=3)],
            peripherals=[], decoders=[], instructions_per_tick=[1, 1],
        )
        devices = dict(kind='xp5', boot_entry='rom', controls=None, storage=None,
                       companion=None, displays=[], interrupts=None, aprofile=[], windows=[], sd=[])
        board = make_board(Definition(execution, devices, assets, images=images),
                           {code.name: code.data for code in code_images})
        owner.addCleanup(board.close)
        memory = MemoryLayout((0, memory_size),
            ((data_start + 0x40000000, data_start, data_size),
             (PROBE_BASE + 0x40000000, PROBE_BASE, PROBE_SIZE)), ())
        caller = RoutineBoard(board, cpu_identity=(None,), device_graph={},
                              input_manifest={'scene': {}, 'assets': {}})
        inputs = HarnessInputs(board=caller, memory=memory, images=code_images,
            reserved_images=tuple((code.address, code.address + len(code.data)) for code in code_images),
            caller=CallerLayout(PROBE_BASE + 0x7000, PROBE_BASE + 0xf000,
                                (PROBE_BASE + 0x8000, PROBE_BASE + 0xe000)),
            symbols=ProbeSymbols(values), observed_memory=((data_start, data_end),
                (PROBE_BASE, PROBE_BASE + PROBE_SIZE),
                (PROBE_BASE + 0x40000000, PROBE_BASE + 0x40000000 + PROBE_SIZE)))
        self.h = DriverHarness(inputs, ram_fixture=((values['g_40be0744'] & ~0x40000000, table),),
                               fetch_guard=True)
        self.owner = owner
        self.board = board

    def get(self, address):
        return int.from_bytes(self.h.read(address, 4), 'little')

    def call(self, address, args=(), **options):
        result = self.h.call(address, args, max_instructions=options.pop('max_instructions', 2_000_000),
                             record_stores=True, **options)
        self.owner.assertIsNone(result['failure'], result['failure'])
        return result['registers']['r0']


class Core1JobFixture(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        from decomp.tools import mod, mod_ninja_probe
        from decomp.mods.lib.core_jobs.exr2 import core1_target
        from tools import function_bounds

        wrappers = ('fixture_job', 'fixture_submit', 'fixture_still_live', 'fixture_join',
                    'fixture_stock_submit', 'fixture_cancel_quarantine', 'fixture_join_within',
                    'fixture_quarantined', 'fixture_wedged', 'fixture_steps_job', 'fixture_join_moving',
                    'fixture_claim')
        request = mod_ninja_probe.Request(
            libraries=('core1-job',),
            units=(mod_ninja_probe.SourceUnit('core1-job-test-fixture',
                str(LIB/'tests/fixture'), ('fixture.c',), include_libraries=('core-jobs', 'core-jobs/handshake')),),
            target='x70-110', mode='runtime', region=(PROBE_BASE, PROBE_SIZE),
            target_symbols=True, extern=wrappers)
        generation = mod_ninja_probe.build(request, root=ROOT/'out/tests/core1-job-probe')
        manifest = json.loads((generation/'manifest.json').read_text())
        with (generation/'mods.elf').open('rb') as stream:
            elf_symbols = {symbol.name: symbol['st_value'] for symbol in
                           ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}
        linked = mod.read_elf((generation/'mods.elf').read_bytes())
        cls.probe_image, _ = mod.region_image(linked, PROBE_BASE, PROBE_SIZE)
        cls.symbols = {**manifest['symbols'], **elf_symbols}

        stock = core1_target.StockInputs('x70-110')
        target_facts = core1_target.contract(stock)
        if (target_facts['SLOTS'] != cls.symbols['g_40be0744']
                or target_facts['BUFFERS'] != cls.symbols['cpu_worker_buffers']
                or target_facts['RELEASE'] != cls.symbols['core1_release_worker_slot']):
            raise AssertionError('Probe imports differ from the checked X70 core-1 contract')
        table = cls.symbols['g_40be0744'] & ~0x40000000
        buffers = cls.symbols['cpu_worker_buffers'] & ~0x40000000
        cls.stock_submit_bytes = stock.read(cls.symbols['cpu_submit_async'], core1_target.SUBMIT_BYTES + 4)
        cls.stock_release_bytes = stock.read(cls.symbols['core1_release_worker_slot'], core1_target.RELEASE_BYTES)
        cls.initial_table = stock.read(table, SLOTS*SLOT_BYTES)
        stock_images = []
        stub_targets = ('dispatch_poll_reserved_wait', 'dispatch_wait_reserved_timed',
                        'dispatch_signal_reserved_wait', 'dispatch_enter_nested_critical',
                        'dispatch_leave_nested_critical', 'dispatch_current_task',
                        'dispatch_send_message')
        for name in stub_targets:
            address = stock.symbol(name)
            cls.symbols[name] = address
            stock_images.append((name, address, stock.read(address, 4), True))
        copy_address = stock.symbol('app_copy_bytes')
        copy_bound = next(item for item in function_bounds.read(stock.entry, 'main')
                          if item.entry == copy_address)
        copy_ranges = [tuple(int(part, 16) for part in span.split('-'))
                       for span in copy_bound.body_ranges.split(',')]
        for index, (start, end) in enumerate(copy_ranges):
            stock_images.append((f'app-copy-bytes-{index}', start,
                                 stock.read(start, end - start + 1), True))
        data_start = min(table, buffers) & ~0xfff
        data_end = (max(table + SLOTS*SLOT_BYTES, buffers + SLOTS*BUFFER_BYTES) + 0xfff) & ~0xfff
        cls.probe_values = dict(cls.symbols, cpu_submit_bytes=cls.stock_submit_bytes,
            release_bytes=cls.stock_release_bytes, test_memory=(data_start, data_end),
            test_probe=(PROBE_BASE, PROBE_SIZE), stock_images=tuple(stock_images))

    def setUp(self):
        self.f = Core1ProbeHarness(self, self.probe_values, self.probe_image, self.initial_table)
        s, h = self.symbols, self.f.h
        self.s = s
        self.events = []
        self.free = 3                   # the counting semaphore: free core-1 worker slots
        self.send_status = 0
        def poll(context):
            self.events.append(('poll', context.arg(0)))
            if not self.free:
                return NO_SLOT
            self.free -= 1
            return 0
        h.stub(s['dispatch_poll_reserved_wait'], poll, label='Slot semaphore poll: takes a free slot, or -50')
        h.stub(s['dispatch_wait_reserved_timed'],
               lambda c: self.events.append(('wait', c.arg(0), c.arg(1))) or 0,
               label="Stock submitter's unbounded semaphore wait (a slot is free)")
        def signal(context):
            self.events.append(('signal', context.arg(0)))
            self.free += 1
            return 0
        h.stub(s['dispatch_signal_reserved_wait'], signal, label='Slot semaphore signal: frees a slot')
        h.stub(s['dispatch_current_task'], TASK, label='Current task id')
        h.stub(s['dispatch_enter_nested_critical'], lambda c: self.events.append(('lock',)) or 0x5a,
               label='Kernel critical section: entered (saved state 0x5a)')
        h.stub(s['dispatch_leave_nested_critical'], lambda c: self.events.append(('unlock', c.arg(0))) or 0,
               label='Kernel critical section: left')
        def send(context):
            request = context.read(context.arg(1), 12)
            code, selector, channel, length, payload = struct.unpack('<HBBII', request)
            self.events.append(('send', context.arg(0), code, selector, channel, length,
                                struct.unpack('<7I', context.read(payload, 28))))
            return self.send_status
        h.stub(s['dispatch_send_message'], send, label='Kernel message send: recorded')
        h.stub(s['core1_release_worker_slot'], lambda c: self.events.append(('complete', c.arg(0))) or 0,
               label='Stock completion (frees the slot): recorded')
        # Core 1, inside the library's waits: None finishes nothing; 'early'
        # claims and reads live before CPU0's cancel; 'late' claims before the
        # cancel and reads live after it; 'stall' claims and never answers.
        self.worker = None
        self.finishes = False
        def wait(context):
            nonce = context.arg(1)
            if self.field(context, 'done') == nonce:
                return 1                 # core 1 already finished
            if self.finishes:
                self.put(context, 'done', nonce)
            elif self.worker:
                self.put(context, 'started', nonce)
                self.saw = self.field(context, 'live') if self.worker == 'early' else None
            return int(self.finishes)
        h.stub(s['FM_CoreJobs_wait'], wait, label="Core 1 within CPU0's bounded wait")
        def settle(context):
            nonce = context.arg(1)
            if self.worker == 'stall':
                context.ret(0xffffffff)
                return
            live = self.saw if self.worker == 'early' else self.field(context, 'live')
            self.put(context, 'done' if live == nonce else 'canceled', nonce)
        h.observe(s['FM_CoreJobs_settle'], settle, label="Core 1's live read and answer after CPU0's cancel")
        # The 10 ms kernel tick: a fake clock, one tick per read; `schedule`
        # maps a tick to core 1's action at that tick (run in the read).
        self.clock, self.reads, self.schedule = 1000, 0, {}
        def ticks(context):
            self.clock += 1
            self.reads += 1
            action = self.schedule.pop(self.clock, None)
            if action:
                action(context)
            return self.clock
        h.stub(s['FM_CoreJobs_ticks'], ticks, label='Kernel tick (fake clock, +1 per read)')

    def address(self, name):
        return self.s['fixture_core1'] + 4 * STATE.index(name)

    def field(self, context, name):
        return context.u32(self.address(name))

    def put(self, context, name, value):
        context.write(self.address(name), struct.pack('<I', value))

    def state(self, name):
        return self.f.get(self.address(name))

    def submit(self, value=0x1234):
        return self.f.call(self.s['fixture_submit'], (value,))

    def join(self, nonce):
        value = self.f.call(self.s['fixture_join'], (nonce,))
        return value - (1 << 32) if value >> 31 else value

    def run_job(self, nonce, value=0x1234):
        payload = self.f.h.alloc(8, data=struct.pack('<2I', nonce, value))
        return self.f.call(self.s['fixture_job'], (payload, 8))

    def sent(self):
        return [e for e in self.events if e[0] == 'send']

    def complete(self):
        """Core 1's worker after the job function: the request's completion."""
        payload = self.sent()[-1][6]
        self.f.call(payload[5], (payload[6],))

    def slot(self, index):
        return struct.unpack('<5I', self.f.h.read(self.s['g_40be0744'] + SLOT_BYTES * index, SLOT_BYTES))

    def core1_slots(self):
        return [i for i in range(SLOTS) if self.slot(i)[1] == 1]


class AdmissionTests(Core1JobFixture):
    def test_admission_builds_the_stock_request(self):
        """The library's request, slot claim and worker copy are the stock
        submitter's (cpu_submit_async), run here with the same kernel stubs."""
        nonce = self.submit(0x55aa)
        self.assertEqual(nonce, 1)
        ours = [e for e in self.events if e[0] == 'send']
        index = ours[0][6][6]
        ours_slot = self.slot(index)
        ours_buffer = self.f.h.read(self.s['cpu_worker_buffers'] + BUFFER_BYTES * index, 8)
        self.assertEqual(self.events[0], ('poll', 0xb6), 'the slot semaphore is polled, never waited on')
        self.setUp()                     # a fresh board for the stock submitter
        self.f.call(self.s['fixture_stock_submit'], (nonce, 0x55aa))
        stock = [e for e in self.events if e[0] == 'send']
        self.assertEqual(self.events[0], ('wait', 0xb6, 0xffffffff))
        # The completion is the library's, which calls the stock one.
        self.assertEqual([e[:6] + (e[6][:5] + e[6][6:],) for e in ours], [e[:6] + (e[6][:5] + e[6][6:],) for e in stock])
        self.assertEqual(stock[0][6][5], self.s['core1_release_worker_slot'])
        self.assertEqual(ours_slot, self.slot(index))
        self.assertEqual(ours_buffer, self.f.h.read(self.s['cpu_worker_buffers'] + BUFFER_BYTES * index, 8))
        self.assertEqual(ours_buffer, struct.pack('<2I', nonce, 0x55aa))
        _, channel, code, selector, request_channel, length, payload = ours[0]
        self.assertEqual((code, selector, length), (0x6a00, TASK, 0x1c))
        self.assertEqual(payload[2], self.s['fixture_job'])

    def test_no_free_slot_runs_locally(self):
        self.free = 0
        self.assertEqual(self.submit(), 0)
        self.assertEqual(self.events, [('poll', 0xb6)])
        self.assertEqual(self.state('live'), 0, 'no job is live')

    def test_a_poll_without_a_slot_gives_the_semaphore_back(self):
        """The semaphore and the slot table disagree: release and refuse
        instead of the stock submitter's spin."""
        for index in self.core1_slots():
            address = self.s['g_40be0744'] + SLOT_BYTES * index + 12
            self.f.h.write(address, struct.pack('<I', 1))
        self.assertEqual(self.submit(), 0)
        self.assertEqual(self.events, [('poll', 0xb6), ('lock',), ('unlock', 0x5a), ('signal', 0xb6)])

    def test_a_failed_send_frees_the_slot(self):
        self.send_status = 0xffffffff
        self.assertEqual(self.submit(), 0)
        index = [e for e in self.events if e[0] == 'send'][0][6][6]
        self.assertEqual(self.events[-1], ('complete', index), 'the stock completion frees the slot')
        self.assertEqual((self.state('live'), self.state('outstanding')), (0, 0))

    def test_nonces_are_fresh_and_never_zero(self):
        nonces = []
        for _ in range(3):
            nonces.append(self.submit())
            self.complete()
        self.assertEqual(nonces, [1, 2, 3])

    def test_one_request_per_caller_until_its_completion_runs(self):
        """A canceled request keeps its worker slot until core 1 runs it: the
        caller's next submission runs on CPU0 without touching the semaphore,
        and the stock completion (real, with the counting semaphore) frees the
        slot and admits the caller again."""
        self.f.h.unstub(self.s['core1_release_worker_slot'])
        first = self.submit()
        self.assertEqual((first, self.free), (1, 2))
        payload = self.sent()[-1][6]
        self.assertEqual(self.join(first), 0, 'canceled before core 1 claimed it')
        self.events.clear()
        self.assertEqual(self.submit(), 0)
        self.assertEqual(self.events, [], 'refused without a poll')
        self.run_job(first)              # core 1 reaches the canceled job late
        self.f.call(payload[5], (payload[6],))
        self.assertEqual(self.free, 3, 'the stock completion signaled the semaphore')
        self.assertEqual(self.slot(payload[6])[3], 0, 'and freed the slot')
        self.assertEqual(self.state('outstanding'), 0)
        self.assertEqual(self.submit(), 2)


class HandshakeTests(Core1JobFixture):
    def refuse_waits(self):
        def refuse_wait(context):
            self.fail('quarantine must not wait or settle')
        for name in ('FM_CoreJobs_wait', 'FM_CoreJobs_settle'):
            self.f.h.remove(self.s[name])
            self.f.h.stub(self.s[name], refuse_wait, label='No second wait allowed')

    def test_quarantine_of_a_claimed_job_holds_until_its_completion(self):
        """A claimed job CPU0 abandons stays quarantined through a late cancel
        acknowledgment and a late done: only the completion (the job function
        has returned) releases it, and then core 1 takes jobs again."""
        nonce = self.submit()
        self.refuse_waits()
        self.f.h.observe(self.s['fixture_cancel_quarantine'],
                         lambda c: self.put(c, 'started', nonce),
                         label='Core 1 claims just before CPU0 cancels')
        self.f.call(self.s['fixture_cancel_quarantine'], (nonce,))
        self.f.h.remove(self.s['fixture_cancel_quarantine'])
        self.assertEqual((self.state('live'), self.state('stalled'), self.state('abandoned')), (0, 1, nonce))
        self.run_job(nonce)
        self.assertEqual(self.state('canceled'), nonce)
        self.f.h.observe(self.s['fixture_cancel_quarantine'],
                         lambda c: self.put(c, 'done', nonce),
                         label='A late core-1 done before the completion')
        self.f.call(self.s['fixture_cancel_quarantine'], (nonce,))
        self.assertEqual(self.state('done'), nonce)
        self.assertEqual(self.f.call(self.s['fixture_quarantined'], ()), 1, 'held until the completion')
        self.assertEqual(self.submit(), 0)
        self.assertEqual(self.state('stalled'), 1)
        self.complete()
        self.assertEqual(self.f.call(self.s['fixture_quarantined'], ()), 0, 'released')
        self.assertEqual((self.state('stalled'), self.state('abandoned'), self.state('releases')), (0, 0, 1))
        self.assertEqual(self.submit(), nonce + 1, 'core 1 is used again')

    def test_quarantine_of_an_unclaimed_job_keeps_core1(self):
        """A slow start: core 1 had not claimed the job by the deadline. It
        sees the cancel when it claims and writes nothing, so the next
        submission still goes to core 1."""
        nonce = self.submit(7)
        self.refuse_waits()
        self.f.call(self.s['fixture_cancel_quarantine'], (nonce,))
        self.assertEqual((self.state('live'), self.state('stalled')), (0, 0))
        self.run_job(nonce, 9)           # the job reaches core 1 late
        self.assertEqual(self.f.get(self.s['fixture_output']), 0, 'a canceled job writes nothing')
        self.assertEqual((self.state('canceled'), self.state('done')), (nonce, 0))
        self.complete()
        self.assertEqual(self.submit(), nonce + 1, 'core 1 is used again')

    def test_a_finished_job(self):
        nonce = self.submit(7)
        self.assertEqual(self.run_job(nonce, 7), 0)
        self.assertEqual(self.f.get(self.s['fixture_output']), 7)
        self.assertEqual(self.join(nonce), 1)

    def test_a_job_never_claimed_is_canceled_and_touches_nothing_later(self):
        nonce = self.submit(7)
        self.assertEqual(self.join(nonce), 0, 'CPU0 does the work')
        self.assertEqual(self.state('live'), 0)
        self.run_job(nonce, 9)           # the job reaches core 1 late
        self.assertEqual(self.f.get(self.s['fixture_output']), 0, 'a canceled job writes nothing')
        self.assertEqual((self.state('canceled'), self.state('done')), (nonce, 0))

    def test_a_worker_that_read_live_before_the_cancel_finishes(self):
        self.worker = 'early'
        nonce = self.submit()
        self.assertEqual(self.join(nonce), 1)

    def test_a_worker_that_reads_live_after_the_cancel_acknowledges(self):
        """Both see the other's store: CPU0 the claim, core 1 the cancel."""
        self.worker = 'late'
        nonce = self.submit()
        self.assertEqual(self.join(nonce), 0)
        self.assertEqual(self.state('canceled'), nonce)
        self.assertEqual(self.state('stalled'), 0)

    def test_a_step_check_after_the_cancel_acknowledges(self):
        """A claimed job that checks between steps stops at the next check
        after CPU0's cancel."""
        nonce = self.submit()
        self.assertEqual(self.f.call(self.s['fixture_still_live'], (nonce,)), 1)
        self.assertEqual(self.join(nonce), 0)          # not claimed: canceled
        self.assertEqual(self.f.call(self.s['fixture_still_live'], (nonce,)), 0)
        self.assertEqual(self.state('canceled'), nonce)

    def test_a_stalled_worker_is_quarantined_until_it_returns(self):
        """Core 1 claims and stalls mid-job past the bound: the join gives up,
        and every later submission is refused without touching a slot until
        core 1 runs the job's completion."""
        self.worker = 'stall'
        nonce = self.submit()
        self.assertEqual(self.join(nonce), -1)
        self.assertEqual((self.state('stalled'), self.state('abandoned'), self.state('abandons')), (1, nonce, 1))
        payload = self.sent()[-1][6]
        self.events.clear()
        self.worker = None
        for _ in range(2):
            self.assertEqual(self.submit(), 0)
        self.assertEqual(self.events, [], 'no poll, no slot, no message')
        self.f.call(payload[5], (payload[6],))     # core 1 returns from the job at last
        self.assertEqual(self.submit(), nonce + 1)


class ClockTests(Core1JobFixture):
    """The real bounded waits against the fake kernel tick: core 1's actions
    are scheduled at ticks."""
    def setUp(self):
        super().setUp()
        for name in ('FM_CoreJobs_wait', 'FM_CoreJobs_settle'):
            self.f.h.remove(self.s[name])

    def at(self, tick, *fields):
        """Core 1 stores each (field, value) when the clock reaches `tick`."""
        start = self.clock
        def act(context):
            for name, value in fields:
                self.put(context, name, value)
        self.schedule[start + tick] = act

    def join_within(self, nonce, ticks=JOIN_TICKS):
        start = self.clock
        value = self.f.call(self.s['fixture_join_within'], (nonce, ticks))
        return (value - (1 << 32) if value >> 31 else value), self.clock - start

    def test_a_fast_job_joins_at_once(self):
        nonce = self.submit()
        self.at(3, ('started', nonce), ('done', nonce))
        answer, elapsed = self.join_within(nonce)
        self.assertEqual(answer, 1)
        self.assertLessEqual(elapsed, 4, 'returns as soon as core 1 finishes')
        self.assertEqual((self.state('stalled'), self.state('live')), (0, nonce))

    def test_a_job_finishing_just_inside_the_budget_is_used(self):
        nonce = self.submit()
        self.at(1, ('started', nonce))
        self.at(JOIN_TICKS - 2, ('done', nonce))
        self.assertEqual(self.join_within(nonce)[0], 1)
        self.assertEqual(self.state('abandons'), 0)

    def test_an_unclaimed_job_past_the_budget_is_canceled(self):
        """Core 1 busy with stock work never claims: CPU0 gives up after the
        budget in ticks, not iterations, and does the work itself."""
        nonce = self.submit()
        answer, elapsed = self.join_within(nonce)
        self.assertEqual(answer, 0)
        self.assertGreaterEqual(elapsed, JOIN_TICKS)
        self.assertLessEqual(elapsed, JOIN_TICKS + 1)
        self.assertEqual((self.state('live'), self.state('stalled')), (0, 0))
        self.run_job(nonce, 9)           # it reaches core 1 later and writes nothing
        self.assertEqual(self.f.get(self.s['fixture_output']), 0)
        self.complete()
        self.assertEqual(self.submit(), nonce + 1)

    def test_a_slow_job_past_the_budget_is_abandoned_then_released_by_its_late_completion(self):
        nonce = self.submit()
        self.at(1, ('started', nonce))
        answer, elapsed = self.join_within(nonce)
        self.assertEqual(answer, -1)
        self.assertGreaterEqual(elapsed, JOIN_TICKS + SETTLE_TICKS)
        self.assertLessEqual(elapsed, JOIN_TICKS + SETTLE_TICKS + 3, 'bounded in ticks: about 0.42 s')
        self.assertEqual((self.state('stalled'), self.state('abandoned'), self.state('live')), (1, nonce, 0))
        self.assertEqual(self.submit(), 0, 'quarantined: no new job, no slot')
        # Core 1 finishes late: done alone does not release the storage.
        self.f.h.observe(self.s['fixture_quarantined'], lambda c: self.put(c, 'done', nonce),
                         label='Core 1 publishes done late')
        self.assertEqual(self.f.call(self.s['fixture_quarantined'], ()), 1)
        self.f.h.remove(self.s['fixture_quarantined'])
        self.assertEqual(self.state('done'), nonce)
        self.complete()                  # the job function returned
        self.assertEqual(self.f.call(self.s['fixture_quarantined'], ()), 0)
        self.assertEqual((self.state('releases'), self.state('abandoned')), (1, 0))
        fresh = self.submit()
        self.assertEqual(fresh, nonce + 1, 'core 1 is used again, no session latch')
        self.at(2, ('started', fresh), ('done', fresh))
        self.assertEqual(self.join_within(fresh)[0], 1)

    def test_a_never_finishing_job_stays_quarantined_and_reports_wedged(self):
        nonce = self.submit()
        self.at(1, ('started', nonce))
        self.assertEqual(self.join_within(nonce)[0], -1)
        for _ in range(3):
            self.assertEqual(self.submit(), 0)
        self.assertEqual(self.f.call(self.s['fixture_wedged'], (WEDGED_TICKS,)), 0, 'not yet wedged')
        self.clock += WEDGED_TICKS
        self.assertEqual(self.f.call(self.s['fixture_wedged'], (WEDGED_TICKS,)), 1)
        self.assertEqual(self.state('stalled'), 1)

    def test_a_cancel_acknowledged_in_the_settle_is_not_abandoned(self):
        """A job that checks between steps sees the cancel within the settle."""
        nonce = self.submit()
        self.at(1, ('started', nonce))
        self.at(JOIN_TICKS + 1, ('canceled', nonce))
        self.assertEqual(self.join_within(nonce)[0], 0)
        self.assertEqual(self.state('stalled'), 0)



STILL_TICKS = 5


class MovingJoinTests(ClockTests):
    """FM_CoreJobs_joinMoving: an unclaimed job is canceled at once, a claimed
    one is waited for while its step count moves however long it takes, and
    one whose count stands still is abandoned."""
    def join_moving(self, nonce, ticks=STILL_TICKS):
        start = self.clock
        value = self.f.call(self.s['fixture_join_moving'], (nonce, ticks), max_instructions=20_000_000)
        return (value - (1 << 32) if value >> 31 else value), self.clock - start

    def claimed(self, nonce):
        """Core 1 has claimed the job before CPU0 starts to wait: a job not yet
        claimed is canceled at once."""
        self.assertEqual(self.f.call(self.s['fixture_claim'], (nonce,)), 1)

    def steps(self, nonce, count):
        payload = self.f.h.alloc(8, data=struct.pack('<2I', nonce, count))
        return self.f.call(self.s['fixture_steps_job'], (payload, 8))

    def test_an_unclaimed_job_is_canceled_without_waiting(self):
        nonce = self.submit()
        answer, elapsed = self.join_moving(nonce)
        self.assertEqual((answer, self.state('live'), self.state('stalled')), (0, 0, 0))
        self.assertLessEqual(elapsed, 1)
        self.steps(nonce, 3)            # it reaches core 1 later and runs no step
        self.assertEqual((self.f.get(self.s['fixture_output']), self.state('progress')), (0, 0))

    def test_a_finished_job_is_used_without_a_cancel(self):
        nonce = self.submit()
        self.steps(nonce, 4)
        self.assertEqual(self.join_moving(nonce)[0], 1)
        self.assertEqual((self.state('live'), self.state('progress')), (nonce, 4))

    def test_a_slow_job_that_keeps_stepping_is_waited_for_past_the_join_budget(self):
        nonce = self.submit()
        self.claimed(nonce)
        last = 3 * JOIN_TICKS
        for tick in range(3, last, STILL_TICKS - 1):
            self.at(tick, ('progress', tick))
        self.at(last, ('done', nonce))
        answer, elapsed = self.join_moving(nonce)
        self.assertEqual((answer, self.state('abandons'), self.state('stalled')), (1, 0, 0))
        self.assertGreaterEqual(elapsed, last)

    def test_a_count_that_stands_still_is_abandoned(self):
        nonce = self.submit()
        self.claimed(nonce)
        self.at(2, ('progress', 1))
        self.at(3, ('progress', 2))
        answer, elapsed = self.join_moving(nonce)
        self.assertEqual(answer, -1)
        self.assertGreaterEqual(elapsed, 3 + STILL_TICKS)
        self.assertLessEqual(elapsed, 3 + STILL_TICKS + 2)
        self.assertEqual((self.state('stalled'), self.state('abandoned')), (1, nonce))
        self.assertEqual(self.submit(), 0, 'quarantined until core 1 returns')

    def test_a_count_that_moved_while_cpu0_was_preempted_is_still_waited_for(self):
        """CPU0 is preempted inside a clock read for longer than the still
        budget while core 1 keeps stepping: the newer count is compared with
        the clock read before it, so the job is not abandoned."""
        nonce = self.submit()
        self.claimed(nonce)
        start, away = self.clock, STILL_TICKS + 5

        def preempted(context):
            self.clock += away
            self.put(context, 'progress', 7)
        self.schedule[start + 3] = preempted
        self.schedule[start + 3 + away + 2] = lambda context: self.put(context, 'done', nonce)
        answer, elapsed = self.join_moving(nonce)
        self.assertEqual((answer, self.state('abandons'), self.state('stalled')), (1, 0, 0))

    def test_a_claim_that_met_the_cancel_wrote_nothing(self):
        nonce = self.submit()
        self.claimed(nonce)
        self.at(2, ('canceled', nonce))
        self.assertEqual(self.join_moving(nonce)[0], 0)
        self.assertEqual(self.state('stalled'), 0)


if __name__ == '__main__':
    unittest.main()
