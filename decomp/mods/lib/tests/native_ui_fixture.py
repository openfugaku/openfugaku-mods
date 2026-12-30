"""Shared verified native UI/settings fixture; stock bytes run in FirmwareHarness.

Every call records patches, payloads, cfg fixture and stores. No callee stubs.
"""
import atexit
from collections import OrderedDict
from copy import deepcopy
import struct
from threading import current_thread, main_thread

from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests import shared_words
from tools.emulator.prepare.checkpoint import HarnessCheckpoint
from tools.emulator.prepare.core_devices import system_timers
from tools.emulator.prepare.harness import FirmwareHarness
from tools.firmware_registry import firmware_for_source
from tools.emulator.prepare.exr2 import NativeNode
from tools.film_sim_recipes import Firmware, DEFAULT_ELF, fixture_cfg

_stock_symbols = None
_SHARED_LIMIT = 3
_shared_fixtures = OrderedDict()

def stock_symbols():
    """Firmware symbols, read once for every fixture in the process."""
    global _stock_symbols
    if _stock_symbols is None:
        _stock_symbols = modtest.mod.build.read_symbols('app')
    return _stock_symbols

def linked_bytes(elf, address, size):
    """Bytes the mod link placed at `address`, from one allocated section."""
    from elftools.elf.elffile import ELFFile
    with open(elf, 'rb') as stream:
        for section in ELFFile(stream).iter_sections():
            start = section['sh_addr']
            if section['sh_flags'] & 2 and start <= address and address + size <= start + section['sh_size']:
                return section.data()[address-start:address-start+size]
    raise ValueError('No linked section holds %#x+%d' % (address, size))

class _ColdNativeFixture:
    def __init__(self, build=None, results=None, extra_sections=(), extra_ram_fixture=(), max_instructions=2000000,
                 native_devices=(), native_wires=None, native_setup=None, max_init_instructions=20000000,
                 init_stack_pointer=None, *, stages=(), menu_posts=None, skip_initializers=(), initializers=()):
        self.results = results if results is not None else []
        self._external_results = results is not None
        self.build = build
        self.max_instructions = max_instructions
        self.max_init_instructions = max_init_instructions
        self.init_stack_pointer = init_stack_pointer
        self.manifest = modtest.load_manifest(build) if build else None
        fw = Firmware(DEFAULT_ELF)
        patches, payloads = [], []
        sections = tuple(dict.fromkeys(('kernel0', 'section4', 'section5', 'overlay48', 'overlay4a', 'overlay4b',
                                        'resources2', 'resources3')+tuple(extra_sections)))
        if build:
            # Words in images this fixture does not map (a Thumb-2 build's kernel1 status writes) stay out.
            for w in shared_words.inside(self.manifest['words'], sections):
                addr = int(w['address'], 16)
                assert fw.u32(addr) == int(w['old'], 16)
                patches.append((addr, struct.pack('<I', int(w['new'], 16))))
            for r in self.manifest['regions']:
                data = (build/r['file']).read_bytes()
                assert len(data) == r['size'] and modtest.sha256(data) == r['sha256']
                payloads.append((int(r['address'], 16), data))
            # In-place overrides replace stock code at its own address; their
            # linked bodies are not in the mod region.
            for o in self.manifest['overrides']:
                if o['placement'] == 'in-place':
                    patches.append((int(o['address'], 16), linked_bytes(build/'mods.elf', int(o['address'], 16), o['size'])))
        self.h = FirmwareHarness(firmware=firmware_for_source(__file__), sections=sections,
                               ram_fixture=((0xbe0960, bytes(0x377d40)),
                                            (0x1514160, bytes(0x473000)),
                                            (0x42068000, fixture_cfg()))+tuple(extra_ram_fixture),
                               patches=patches, payloads=payloads, fetch_guard=True,
                               devices=(NativeNode('timers', dict(kind='exr2-system-timers',
                                   options=dict(main_targets=[0, 1]), controllers=['irq0', 'irq1']),
                                   ((0xfff91000, 0xfff91040),)),)+tuple(native_devices), wires=native_wires)
        try:
            self._start_native_fixture(native_setup)
            self._run_requested_initializers(stages, menu_posts, skip_initializers, initializers)
        except BaseException:
            self.h.board.close()
            raise

    def _start_native_fixture(self, native_setup):
        # FirmwareHarness constructs both native interrupt controllers.
        # Saved owner calibration capture, unmodified; the stock cfg mirror
        # pointer is initialized explicitly. No cfgdata writes are installed.
        self.put(0xbe39fc, 0x42068000)
        self.dev = self.h.alloc(0x400)
        self.out = self.h.alloc(0x2400)
        self.aux = self.h.alloc(0x100)
        # This fixture never boots the OSAL dispatch loop, so the stock
        # millisecond clock has no interface table. Give subscribers a
        # monotonic virtual clock; a test may replace it after construction.
        self.milliseconds = 0
        def tick(_cpu):
            self.milliseconds += 1
            return self.milliseconds
        def dispatch_tick(cpu):
            cpu.write(cpu.arg(0), struct.pack('<I', tick(cpu)))
            return 0
        clock = stock_symbols().get('dispatch_get_milliseconds')
        if clock:
            self.h.stub(clock, dispatch_tick, label='OSAL dispatch clock: fixture virtual time')
        # The mods' own clock reads the kernel tick, which nothing advances here.
        clock = self._mod_symbols(('FM_TimerClock_milliseconds',)).get('FM_TimerClock_milliseconds')
        if clock:
            self.h.stub(clock, tick, label='Mod millisecond clock: fixture virtual time')
        # Nor does it boot the kernel timers: a boot subscriber's timer start
        # (lib/work's deferred work, lib/lifetime timers) is recorded
        # and never fires. A test may replace it in native_setup.
        self.timer_starts = []
        timer_start = self._mod_symbols(('x70_timer_start',)).get('x70_timer_start')
        if timer_start:
            self.h.stub(timer_start, lambda c: self.timer_starts.append(c.arg(2)) or 0,
                        label='Kernel timer start: recorded, no kernel timers in this fixture')
        # Some callers need to declare storage or other native devices before
        # any stock call or early initializer materializes the execution graph.
        if native_setup is not None:
            native_setup(self)
        # The zeroed RAM above clears dispatch_interfaces (0xcc74c0). Boot
        # publishes there the service table each kernel image fills before
        # the app starts; dispatch_initialize_interfaces (0x9c377c) copies
        # the image's +0x10 word. Every stock critical section, tick read
        # and current-task query calls through it. This fixture loads and
        # runs core 0 only, so run kernel0's stock fill (0x40430, table
        # 0x60880) and publish core 0's entry.
        self.call(0x40430)
        self.put(0xcc74c0, self.get(0x40010))
        # FM_BootSettings and FM_BootScreenOn subscribers (stages early and
        # late: menu tables, Q/Fn and menu rows), as the image runs them
        # before the first screen. The complete stock Q/Fn catalog takes over
        # five million instructions to initialize. Its separate bound does not
        # relax routine call limits.
        for init in (self.manifest or {}).get('inits', []):
            if init['stage'] in ('early', 'late'):
                self._initialize(init)

        self._bind_effect_arena()

    def _bind_effect_arena(self):
        """A build with lib/effect-arena reserves its arena at a still run's
        first take. Bind harness memory as the held arena; a reservation
        after a return gives the same block."""
        symbols = self._mod_symbols(('x70_effect_arena_take', 'x70_effect_arena_reserve',
                                     'x70_effect_arena_unreserve'))
        if len(symbols) == 3:
            # At least every body's X70_EFFECT_ARENA_BYTES (X70 1.10: 505,632).
            block = self.h.alloc(0x80000)
            # Tests may replace either handler.
            self.effect_arena_reserve = lambda c: block
            self.effect_arena_unreserve = lambda c: 0
            self.h.stub(symbols['x70_effect_arena_reserve'], lambda c: self.effect_arena_reserve(c),
                        label='Effect arena storage: harness block')
            self.h.stub(symbols['x70_effect_arena_unreserve'], lambda c: self.effect_arena_unreserve(c),
                        label='Effect arena storage: kept by the harness')
            # An empty take reserves the arena, as a pass's first take does.
            self.call(symbols['x70_effect_arena_take'], (0, 0, 0))

    def _mod_symbols(self, names):
        """Addresses of `names` the mod link defines; none without a build."""
        if not self.build:
            return {}
        from elftools.elf.elffile import ELFFile
        with (self.build/'mods.elf').open('rb') as stream:
            symtab = ELFFile(stream).get_section_by_name('.symtab')
            return {s.name: s['st_value'] for s in symtab.iter_symbols() if s.name in names}

    def put(self, addr, value):
        self.h.write(addr, struct.pack('<I', value))

    def get(self, addr):
        return struct.unpack('<I', self.h.read(addr, 4))[0]

    def call(self, addr, args=(), **kw):
        result = self.h.call(addr, args, max_instructions=kw.pop('max_instructions',self.max_instructions),
                             record_stores=True, **kw)
        assert result['failure'] is None, result['failure']
        self.results.append(dict(build=str(self.build) if self.build else 'stock',
                            entry=hex(addr), args=list(args), harness=result))
        return result['registers']['r0']

    def initialize_stage(self, stage, *, skip_initializers=()):
        """Run a manifest initializer stage with the boot initializer budget."""
        for init in (self.manifest or {}).get('inits', []):
            if init['stage'] == stage and (init['mod'], init['name']) not in skip_initializers:
                self._initialize(init)

    def _run_requested_initializers(self, stages, menu_posts, skip_initializers, initializers):
        if menu_posts is not None:
            self.posts = []
            menu_post = self._mod_symbols(('x70_menu_post',))['x70_menu_post']
            self.h.stub(menu_post, lambda context: self.posts.append(context.arg(0)) or 0,
                        label='UI-task callback queue for boot work')
        for stage in stages:
            self.initialize_stage(stage, skip_initializers=skip_initializers)
        if menu_posts == 'drain':
            while self.posts:
                self.call(self.posts.pop(0))
        if initializers:
            by_name = {(row['mod'], row['name']): row for row in (self.manifest or {}).get('inits', [])}
            for name in initializers:
                self._initialize(by_name[name])

    def _initialize(self, init):
        # Boot subscribers run on stock tasks, which run with VFP enabled
        # (Focalized UI's boot screen draws with floating point).
        self.call(int(init['address'], 16), max_instructions=self.max_init_instructions,
                  registers={'cpacr': 0xf << 20, 'fpexc': 1 << 30},
                  **({} if self.init_stack_pointer is None else
                     {'stack_pointer': self.init_stack_pointer}))


class _NativeFixtureType(type):
    def __call__(cls, *args, **kwargs):
        cold = super().__call__
        if cls is NativeFixture:
            return _get_native_fixture(cold, *args, **kwargs)
        # Existing fixture subclasses run their own initialization.
        return cold(*args, **kwargs)


class NativeFixture(_ColdNativeFixture, metaclass=_NativeFixtureType):
    """Borrow a restored mod camera, or use private=True to own a cold one."""


def _get_native_fixture(cold, build=None, results=None, extra_sections=(), extra_ram_fixture=(),
                        max_instructions=2000000, native_devices=(), native_wires=None,
                        native_setup=None, max_init_instructions=20000000, init_stack_pointer=None,
                        *, private=False, stages=(), menu_posts=None, skip_initializers=(),
                        initializers=()):
    native_devices = tuple(native_devices)
    stages = tuple(stages)
    skip_initializers = frozenset(skip_initializers)
    initializers = tuple(initializers)
    if menu_posts not in (None, 'record', 'drain'):
        raise ValueError('menu_posts must be None, record, or drain')
    options = dict(build=build, results=results, extra_sections=extra_sections,
                   extra_ram_fixture=extra_ram_fixture, max_instructions=max_instructions,
                   native_devices=native_devices, native_wires=native_wires, native_setup=native_setup,
                   max_init_instructions=max_init_instructions, init_stack_pointer=init_stack_pointer,
                   stages=stages, menu_posts=menu_posts, skip_initializers=skip_initializers,
                   initializers=initializers)
    # Native boards and checkpoints can only be used and closed on their
    # creating thread. The process store runs on pytest's main thread.
    if (private or native_devices or native_wires is not None or native_setup is not None
            or results is not None or current_thread() is not main_thread()):
        return cold(**options)

    sections = tuple(extra_sections)
    ram = []
    for address, data in extra_ram_fixture:
        if type(address) is not int or not isinstance(data, (bytes, bytearray, memoryview)):
            raise ValueError('RAM fixture needs an integer address and bytes')
        ram.append((address, bytes(data)))
    options.update(extra_sections=sections, extra_ram_fixture=tuple(ram))
    manifest = modtest.sha256((build / 'manifest.json').read_bytes()) if build else None
    key = (manifest, sections, options['extra_ram_fixture'], max_instructions,
           max_init_instructions, init_stack_pointer, stages, menu_posts, skip_initializers, initializers)
    prepared = _shared_fixtures.get(key)
    if prepared is None:
        if len(_shared_fixtures) >= _SHARED_LIMIT:
            _, oldest = _shared_fixtures.popitem(last=False)
            oldest.close()
        prepared = _PreparedNativeFixture(lambda: cold(**options), protect_board=True)
        fixture = prepared.get()
        _shared_fixtures[key] = prepared
    else:
        try:
            fixture = prepared.get()
        except BaseException:
            del _shared_fixtures[key]
            prepared.close()
            raise
        _shared_fixtures.move_to_end(key)
    # Identical builds can be requested from different directories.
    fixture.build = build
    return fixture


@atexit.register
def _close_shared_fixtures():
    while _shared_fixtures:
        _, prepared = _shared_fixtures.popitem()
        prepared.close()


def _leave_shared_board_open():
    """Allow existing test cleanups while the provider owns the board."""


class _PreparedNativeFixture:
    """Initialize once; restore native and fixture state before every test.

    The factory runs lazily, so test setup timing includes preparation. Each
    get() restores the same owned fixture, including attributes added by its
    factory, and removes attributes added by a previous test. Only one test
    can use a prepared fixture at a time; xdist workers own separate instances.
    Give the factory a private camera when preparing a custom baseline, then
    call close() from addClassCleanup or a module fixture finalizer.

    Baseline callbacks must keep mutable state on the fixture (not in a
    closure or a TestCase). Install per-test callbacks after get(). External
    result journals are not supported: use the fixture's isolated results.
    Initialization receipts are retained once on initialization_results;
    fixture.results records only calls made by the current test.
    """

    def __init__(self, factory, *, protect_board=False):
        self.factory = factory
        self.protect_board = protect_board
        self.fixture = None

    def _memo(self):
        return {id(self.fixture): self.fixture, id(self.fixture.h): self.fixture.h}

    def get(self):
        if self.fixture is None:
            fixture = self.factory()
            board = fixture.h.board
            if board.close is _leave_shared_board_open:
                raise ValueError('Preparing a custom baseline requires a private fixture')
            self.fixture = fixture
            self._close_board = board.close
            try:
                if fixture._external_results:
                    raise ValueError('Prepared fixtures require an isolated results journal')
                self.checkpoint = HarnessCheckpoint(fixture.h)
                # Initializers can record hundreds of thousands of stores.
                # These calls ran once, before the test boundary. Keep their
                # receipts once, rather than copying that history per test.
                self.initialization_results = fixture.results
                fixture.results = []
                self.state = deepcopy(fixture.__dict__, self._memo())
                if self.protect_board:
                    board.close = _leave_shared_board_open
            except BaseException:
                self.close()
                raise
            return fixture
        self.checkpoint.restore()
        state = deepcopy(self.state, self._memo())
        self.fixture.__dict__.clear()
        self.fixture.__dict__.update(state)
        return self.fixture

    def close(self):
        if self.fixture is not None:
            self._close_board()
            self.fixture = None
            del self._close_board
        self.__dict__.pop('checkpoint', None)
        self.__dict__.pop('state', None)
        self.__dict__.pop('initialization_results', None)
