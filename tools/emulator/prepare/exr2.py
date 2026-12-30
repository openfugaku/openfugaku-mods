"""EXR II client of the common runtime and its scoped transition adapter.

The runtime owns processors, memory, scheduling and interrupt delivery. The
remaining Python peripherals receive DMA, time, IRQ and declared peer access
only while their adapter is called. No device receives a CPU handle.
"""
from __future__ import annotations

from contextlib import contextmanager
from dataclasses import dataclass, field
from enum import Enum
import hashlib
import json
from fujimod.emulator.processor import InstructionAction
import weakref
from types import SimpleNamespace
from typing import NewType

from fujimod._native.emulator import Board
from emulator.boards.profile import number, thaw


BusAddress = NewType('BusAddress', int)
BusValue = NewType('BusValue', int)
BusCore = NewType('BusCore', int)
BusProgramCounter = NewType('BusProgramCounter', int)
BusTick = NewType('BusTick', int)
BusAccessWidth = NewType('BusAccessWidth', int)
BusRecordLimit = NewType('BusRecordLimit', int)


class BusOperation(Enum):
    READ = 'read'
    WRITE = 'write'


@dataclass(frozen=True)
class MmioWindow:
    begin: BusAddress
    end: BusAddress

    def __post_init__(self):
        if (type(self.begin) is not int or type(self.end) is not int
                or not 0 <= self.begin < self.end < 1 << 64):
            raise ValueError('MMIO window requires an ordered native bus address interval')


@dataclass(frozen=True)
class BusTransaction:
    core: BusCore
    pc: BusProgramCounter
    address: BusAddress
    width: BusAccessWidth
    operation: BusOperation
    value: BusValue
    accepted: bool
    tick: BusTick

    @classmethod
    def from_wire(cls, row):
        if not isinstance(row, dict) or set(row) != {
                'cpu', 'pc', 'address', 'size', 'operation', 'value', 'accepted', 'tick'}:
            raise ValueError('Invalid native bus transaction fields')
        if any(type(row[key]) is not int or not 0 <= row[key] < 1 << 64
               for key in ('cpu', 'pc', 'address', 'size', 'value', 'tick')):
            raise ValueError('Invalid native bus transaction integer')
        if not 1 <= row['size'] <= 8 or type(row['accepted']) is not bool:
            raise ValueError('Invalid native bus transaction width or result')
        return cls(BusCore(row['cpu']), BusProgramCounter(row['pc']), BusAddress(row['address']),
                   BusAccessWidth(row['size']), BusOperation(row['operation']),
                   BusValue(row['value']), row['accepted'], BusTick(row['tick']))

@dataclass
class NativeNode:
    """Resolved constructor data; no Python peripheral is constructed."""
    name: str
    model: dict
    windows: tuple
    dependencies: tuple = field(default_factory=tuple)


class MemoryExtent:
    def __init__(self, size):
        self.size = size

    def __len__(self):
        return self.size


class InterruptConnections:
    """Register outputs of the two controllers, consumed by old peripherals."""
    def __init__(self, board, tie_profile):
        if tie_profile not in (None, 'kernel-active-scan-order'):
            raise ValueError('Unknown IRQ arbitration')
        self._owner, self.tie_profile = weakref.ref(board), tie_profile
        self.trace = []

    @property
    def banks(self):
        cx = self._owner()._peer_context
        if cx is None:
            return [SimpleNamespace(config={}, enabled=0, source_config=0,
                                    pending=0, active=None, injected=None,
                                    active_stack=[]) for _ in range(2)]
        result = []
        for core in range(2):
            row = json.loads(cx.irq_configuration(f'irq{core}'))
            row['config'] = {int(k): v for k, v in row['config'].items()}
            for field in ('enabled', 'pending', 'source_config'):
                row[field] = int(row[field])
            # Shared controllers acknowledge at the register access. There
            # is no separate host-injected source reservation.
            row['injected'] = None
            result.append(SimpleNamespace(**row))
        return result


class DeviceServices:
    """Transition capabilities, physical peers and explicit external inputs.

    The stock client, CPU handles, execution counters and runtime register
    methods are outside this interface.
    """
    __slots__ = ('_owner', '__weakref__')
    _allowed = frozenset(('virtual_ticks', 'ram', 'devices', 'event_log', 'failure',
        'interrupts', 'attach', 'record', 'schedule', 'queue_irq', 'read_memory',
        'write_memory', 'remap_low_ram', 'display_timing',
        'display_formatter', 'nand', 'storage_profile', 'connection_profile',
        'firmware_id', 'viewer_abi', 'discovery'))

    def __init__(self, owner):
        object.__setattr__(self, '_owner', weakref.ref(owner))

    def __getattr__(self, name):
        if name not in self._allowed:
            raise AttributeError(f'Peripheral capability is not available: {name}')
        return getattr(self._owner(), name)

    def __setattr__(self, name, value):
        if name not in self._allowed:
            raise AttributeError(f'Peripheral capability is not available: {name}')
        setattr(self._owner(), name, value)

    def read_memory(self, address, size, cpu_id=0):
        return self._owner().read_memory(address, size, cpu_id=cpu_id)

    def write_memory(self, address, data, cpu_id=0):
        return self._owner().write_memory(address, data, cpu_id=cpu_id)

    def schedule(self, delay, callback):
        return self._owner().schedule(delay, callback)

    def record(self, name, **fields):
        return self._owner().record(name, **fields)

    def queue_irq(self, core, line):
        return self._owner().queue_irq(core, line)

    def remap_low_ram(self):
        return self._owner().remap_low_ram()

    def attach(self, model):
        return self._owner().attach(model)


class DiscoverySession:
    """Host evidence for explicitly selected discovery; no device capability."""
    def __init__(self, board):
        self._owner = weakref.ref(board)
        self.worklist = {}
        self.observed_progress = None
        self.continuations = []

    def progress(self, state):
        self.observed_progress = dict(state)

    def report(self):
        runtime = self._owner().state()
        frontier = runtime['bus']['frontier']
        return dict(execution_mode=runtime['execution_mode'], counts_as_boot=False,
                    continue_refusals=runtime['bus']['continue_refusals'],
                    unmodeled_mmio=runtime['bus']['unmodeled'],
                    intervention_frontier=frontier + list(self.continuations),
                    worklist=list(self.worklist.values()),
                    observed_progress=self.observed_progress)


class PeripheralAdapter:
    def __init__(self, board, model):
        self.board, self.model = board, model
        self.context = None
        self.events = {}
        self.next_token = 0

    @contextmanager
    def active(self, cx):
        if self.board._context is not None:
            raise RuntimeError('Nested EXR II peripheral call')
        self.context = cx
        self.board._context, self.board._adapter = cx, self
        self.board._peer_context, self.board._now = cx, cx.now
        try:
            yield
        finally:
            try:
                if self.board.failure is not None:
                    cx.refuse(self.board.failure['message'])
            finally:
                self.board._context, self.board._adapter = None, None

    def access(self, cx, address, size, value=None):
        from emulator.boards.device_dispatch import Access, Unsupported, access_device
        with self.active(cx):
            if not self.model.contains(address, size):
                cx.unmodeled()
                return 0
            access = Access(cx.cpu, address, size, value is not None, 0 if value is None else value)
            result = access_device(self.model, access, discovery=self.board.discovery)
            if isinstance(result, Unsupported):
                # Only the framework's typed unsupported result may continue.
                # Python/engine errors and failed modeled operations still stop.
                reason = result.reason
                if self.board.discovery and result.behavior is not None:
                    from emulator.hardware import UnsupportedDevice
                    try:
                        result.behavior(access)
                        outcome = 'applied'
                    except UnsupportedDevice as error:
                        reason += '; continuation refused: ' + str(error)
                        outcome = 'refused'
                    rows = self.board.discovery_runtime.continuations
                    if len(rows) < 65536:
                        rows.append(dict(kind='controller-continuation', cpu=cx.cpu,
                            address=address, size=size, write=access.write, value=access.value,
                            tick=cx.now, reason=reason, outcome=outcome))
                cx.unmodeled(reason)
                return 0
            return result

    def read(self, cx, address, size):
        return self.access(cx, address, size)

    def write(self, cx, address, size, value):
        self.access(cx, address, size, value)

    def advance(self, cx):
        with self.active(cx):
            tick = getattr(self.model, 'tick', None)
            if tick is not None:
                tick(self.board.device_services)

    def event(self, cx, token):
        with self.active(cx):
            self.events.pop(token)()

    def next_deadline(self, now):
        self.board._now = now
        if self.context is not None:
            self.board._peer_context = self.context
        predictor = getattr(self.model, 'next_event_tick', None)
        return None if predictor is None else predictor(now)

    def state(self):
        snapshot = getattr(self.model, 'snapshot', None)
        return {} if snapshot is None else snapshot()

    def fingerprint(self):
        from emulator import device_state
        from emulator.state_encoding import canonical_state
        return json.dumps(canonical_state(dict(model=device_state.state(self.model), events=self.events,
            next_token=self.next_token), self.board), sort_keys=True)


def adapter_windows(model):
    """Explicit transition apertures for models predating DeviceGraph."""
    method = getattr(model, 'mmio_ranges', None)
    if method is not None:
        return method()
    kind = type(model).__name__
    if kind in ('X70SensorCaptureDMA', 'SensorCaptureDMA', 'RawReadbackDMA', 'LensHomingFixture', 'LensRegisterMotor', 'WordStabilizer'):
        return ()  # These peers are driven by their owning input controller.
    if kind == 'FE80Control':
        return tuple((a,a+n) for a,n in model.PAGE_RANGES)
    if kind == 'HDMIStartup':
        return ((model.TX, model.TX+0x1000), (model.DDC, model.DDC+0x1000))
    if kind in ('WiFiSDIOController', 'SDCardController'):
        return ((model.BASE,model.BASE+0x40),(model.BASE+0x100,model.BASE+0x108))
    if kind in ('ImageWorkControl', 'DisplayFormatter'):
        size = 0x100 if kind == 'ImageWorkControl' else 0x1000
        return tuple((base,base+size) for base in model.BASES)
    if kind == 'ProducerControl':
        return ((model.BASE,model.BASE+0x1000),(model.GLOBAL,model.GLOBAL+0x4000))
    if kind == 'AFExtractionControl':
        return ((model.BASE,model.BASE+0xd0),(model.RESULT_BASE,model.RESULT_BASE+41*4))
    sizes = dict(SPI2Serial=0x20, InputProcessingControl=0x400, InputAuxiliaryControl=0x100,
                 ImageParameterControl=0x1000, OutputControl=12,
                 PrefilterControl=0x230, RawStatisticsControl=0x1000, X70StillISPControl=0x1000,
                 StillISPControl=0x1000, ImageWarpControl=0x14c, ApproximateJPEGEncodeControl=0x12c)
    if kind not in sizes:
        raise ValueError(f'Peripheral has no declared transition aperture: {kind}')
    return ((model.BASE,model.BASE+sizes[kind]),)


def rust_model_spec(model):
    """Return an approved native EXR II constructor for a ported device."""
    kind = type(model).__name__
    if kind == 'OutputControl':
        return adapter_windows(model), dict(kind='block86000', options={})
    if kind == 'InputAuxiliaryControl':
        options = {}
        if model.control_profile is not None:
            if model.control_profile != 'stock-control3-bit0-clear-ack-unmeasured':
                raise ValueError(f'Unsupported native Block11000 profile: {model.control_profile}')
            options['control_mode'] = {'ClearBit0Ack': {'delay_ticks': model.control_ticks}}
        return adapter_windows(model), dict(kind='block11000', options=options)
    if kind == 'DisplayFormatter':
        return adapter_windows(model), dict(kind='formatter',
            options={'latch_delay': model.latch_delay_ticks})
    if kind in ('SerialAudioControlRegisters', 'SerialAudioTransferControlRegisters'):
        ranges = ((0xfffa0000, 0xfffa1000), (0xfffa1000, 0xfffa2000))
        return ranges, dict(kind='serial-audio', options={}, sinks=[{}, {}])
    return None


# Shared electrical/stream connections of the remaining transition models.
# Native replacements declare these through typed Plan resources instead.
ADAPTER_PEERS = (
    frozenset(('PulseOutputs', 'PulseTimerControl', 'LensEndpoint',
               'SPI2Serial', 'LensRegisterMotor', 'LensHomingFixture',
               'BankedLensController', 'MixedWidthLensController',
               'ThreeByteLensController', 'ThreeByteDCZoomLensController',
               'QuadratureCounters', 'PulseInputCapture', 'LensBridge')),
    frozenset(('InputProcessingControl', 'ProducerControl', 'ImageWorkControl',
               'ImageParameterControl', 'AFExtractionControl',
               'X70SensorCaptureDMA', 'AfsFrameSource')),
    frozenset(('DisplayTiming', 'DisplayFormatter')),
)


def data_cache(profile):
    """The SoC's L1 data caches. They follow no memory here: image walkthroughs
    check the mods' cached storage through the camera builder
    (tools/walkthroughs/data_cache.py)."""
    from emulator.boards.profile import thaw
    cache = profile.soc.get('data_cache')
    if not cache:
        return None
    return dict(thaw(cache), checked=[])


def execution_graph(profile, entry, windows, ratio, *, discovery=False):
    """Resolve physical memory and reset wiring from the selected SoC/body."""
    from emulator.boards.cpu_parameters import tcm_parameters
    size = profile.ram_size
    soc = profile.soc
    rom = number(soc['rom_address'])
    rom_size = number(soc['rom_size'])
    sram, sram_size = number(soc['sram_address']), number(soc['sram_size'])
    vectors = [number(v) for v in soc['vector_aliases']]
    tcm = dict(zip(('btcm', 'atcm'), (dict(bytes=n, reset=r) for n, r in tcm_parameters(soc))))
    # Loader entry skips the ROM's NAND copy, not the primary loader's peer
    # reset sequence. Stock code prepares shared state and the reset vectors
    # before its software-interrupt output releases the secondary processor.
    released = [True, False]
    processors = [dict(model='cortex-r5f', released=released[core], mprofile=None,
                       rprofile=dict(cp14_identity=0x4003 + core * 0x1000, tcm=tcm,
                                     data_cache=data_cache(profile)),
                       registers=[('Pc', 0 if core == 0 else number(profile.firmware['reset_release']['target'])),
                                  ('Pstate', 0x400001D3)])
                  for core in range(2)]
    ram = [dict(base=0, size=size), dict(base=rom, size=rom_size),
           dict(base=sram, size=sram_size), dict(base=vectors[0], size=0x1000),
           dict(base=0x90000000, size=0x10000), dict(base=0x90010000, size=0x10000)]
    def mapping(core, address, physical, size, permissions=7):
        return dict(core=core, address=address, physical=physical, size=size, permissions=permissions)
    def dma(address, physical, size, permissions=3):
        return dict(address=address, physical=physical, size=size, permissions=permissions)
    choices = [dict(processors=[mapping(c, 0, rom, rom_size, 5) for c in range(2)],
                    dma=[dma(0, rom, rom_size, 1)]),
               dict(processors=[mapping(c, 0, 0, rom_size) for c in range(2)],
                    dma=[dma(0, 0, rom_size)])]
    initial = 0 if entry == 'rom' else 1
    mappings = list(choices[initial]['processors'])
    dram_alias = number(soc['dram_alias'])
    for core in range(2):
        mappings += [mapping(core, rom_size, rom_size, size - rom_size),
                     mapping(core, dram_alias, 0, size), mapping(core, sram, sram, sram_size)]
        mappings += [mapping(core, address, vectors[0], 0x1000) for address in vectors]
        if entry == 'rom':
            mappings.append(mapping(core, rom, rom, rom_size, 5))
        private = 0x90000000 + core * 0x10000
        mappings.append(mapping(core, 0xffff0000, private if core == 0 else vectors[0], 0x1000))
        mappings.append(mapping(core, 0xffff1000, private + 0x1000, 0xf000))
    dma_mappings = list(choices[initial]['dma']) + [dma(rom_size, rom_size, size-rom_size),
        dma(dram_alias, 0, size), dma(rom, rom, rom_size, 1), dma(sram, sram, sram_size)]
    dma_mappings += [dma(address, vectors[0], 0x1000) for address in vectors]
    if discovery:
        # Map only the declared peripheral apertures, excluding actual RAM
        # windows (including SRAM and aliases). Unknown MMIO is handled by the
        # runtime bus; no anonymous RAM or device model is constructed for it.
        floor = dram_alias + size
        for row in soc['discovery_mmio']:
            begin, length = number(row['address']), number(row['size'], positive=True)
            end = begin + length
            if (begin < floor or begin & 0xfff or length & 0xfff or end > 0xffff0000
                    or begin < rom + rom_size and rom < end):
                raise ValueError('Discovery aperture must contain only bounded peripheral pages')
            spans = [(begin, end)]
            for m in mappings:
                if m['core'] != 0:
                    continue
                low, high = m['address'], m['address'] + m['size']
                spans = [(a,b) for lo,hi in spans
                         for a,b in ((lo,min(hi,low)),(max(lo,high),hi)) if a < b]
            windows.extend(spans)
    pages = sorted({page for base, end in windows for page in range(base & ~0xfff, (end+0xfff) & ~0xfff, 0x1000)})
    runs = []
    for page in pages:
        if runs and runs[-1][1] == page:
            runs[-1][1] += 0x1000
        else:
            runs.append([page, page+0x1000])
    peripherals = [dict(core=core, address=begin, physical=begin, size=end-begin)
                   for core in range(2) for begin, end in runs]
    return dict(processors=processors, ram=ram, mappings=mappings,
                dma_mappings=dma_mappings, decoders=[dict(initial=initial, choices=choices)],
                peripherals=peripherals, instructions_per_tick=ratio)


def native_execution_graph(profile, windows, ratio, *, discovery=False):
    """Start from the native-prepared ROM-entry EXR II graph and add discovery peripheral pages.

    The processors, RAM, mappings and decoder choice are the checked native
    preparation; only the caller-selected instruction ratio and the pages of
    the attached device windows are added here.
    """
    graph = thaw(profile.execution)
    graph['instructions_per_tick'] = ratio
    if not discovery:
        spans = list(windows)
    else:
        # Discovery maps the SoC's declared peripheral pages too, so an absent
        # device records its first refused access rather than unmapped MMIO.
        declared = [(p['address'], p['address'] + p['size']) for p in graph['peripherals'] if p['core'] == 0]
        spans = list(windows) + declared
    pages = sorted({page for base, end in spans for page in range(base & ~0xfff, (end+0xfff) & ~0xfff, 0x1000)})
    runs = []
    for page in pages:
        if runs and runs[-1][1] == page:
            runs[-1][1] += 0x1000
        else:
            runs.append([page, page+0x1000])
    graph['peripherals'] = [dict(core=core, address=begin, physical=begin, size=end-begin)
                            for core in range(2) for begin, end in runs]
    return graph


class RuntimeBoard:
    """Factory assembly and host client; never a peripheral CPU capability."""
    def __init__(self, *, entry, quantum, profile, cache_instructions=True, instructions_per_tick=1):
        from fujimod.emulator.timing import normalize_instructions_per_tick
        if entry not in ('rom', 'loader') or quantum < 1:
            raise ValueError('Invalid EXR II entry or quantum')
        if profile.soc['runtime_abi'] != 'exr2-r5f-fixed-map-v1':
            raise ValueError('EXR II construction requires its declared runtime ABI')
        if cache_instructions is not True:
            raise ValueError('The shared runtime owns translation caching')
        self.profile, self.manifest, self.entry, self.quantum = profile, profile.manifest, entry, quantum
        self.firmware_id = profile.firmware_id
        self.tick_ratio = normalize_instructions_per_tick(instructions_per_tick)
        self._native = None
        self._session = None
        self._context = self._adapter = self._peer_context = None
        self._now = 0
        self._running = False
        self.ram = MemoryExtent(profile.ram_size)
        self.devices, self.event_log = [], []
        self.failure = None
        self.discovery = False
        self.discovery_continue_refusals = False
        self.interrupts = None
        self.device_services = DeviceServices(self)
        self.instruction_observer = None
        self._run_observers = []
        self._run_observer_store_watches = {}
        self._restore_observers = []
        from fujimod.emulator.processor import Processor
        self.cpus = [Processor(self, core) for core in range(2)]

    @property
    def native(self):
        if self._native is None:
            raise RuntimeError('Shared runtime is not assembled')
        return self._native

    @property
    def session(self):
        """Typed external inputs over the assembled native board."""
        from fujimod.emulator.board import Session
        if self._session is None:
            self._session = Session(self)
        return self._session

    @property
    def virtual_ticks(self):
        return self._context.now if self._context is not None else self._now if self._native is None or self._running else self._native.now

    @property
    def instructions(self):
        return 0 if self._native is None else sum(self._native.instructions)

    @property
    def quiescent(self):
        return False if self._native is None else self._native.quiescent

    def attach(self, model):
        if not isinstance(model, InterruptConnections):
            self.devices.append(model)
        return model

    def display_timing_node(self, options, *, timing=None):
        unknown = options.keys() - {'frame_period_ticks', 'stop_delay_ticks', 'phase_profile'}
        if unknown:
            raise ValueError(f'Unknown display timing inputs: {sorted(unknown)}')
        modes = {'bit16':'bit16', 'configured-clocked':'configured_clocked',
                 'declared-external-phase-clock-unmeasured':'external'}
        mode = modes[options.get('phase_profile','bit16')]
        return NativeNode('display_timing', dict(kind='display-timing',
            options=dict(mode=mode, frame_ticks=options.get('frame_period_ticks'),
                         stop_ticks=options.get('stop_delay_ticks',2), output_hold=True,
                         **({'timing': timing} if timing is not None else {})),
            clock='clocks', controllers=['irq0','irq1']),
            ((0xfff6a000,0xfff6b000),(0xfff6d000,0xfff6e000)))

    def record(self, name, **fields):
        self.event_log.append({'tick': self._now, 'name': name, **fields})
        if len(self.event_log) > 20000:
            del self.event_log[:10000]

    def set_hdmi_connected(self, connected, *, source):
        if type(connected) is not bool or not isinstance(source, str) or not source:
            raise ValueError('HDMI connection input requires a boolean and source')
        sinks = [d for d in self.devices if isinstance(d, NativeNode) and d.model.get('kind') == 'hdmi-sink']
        transmitters = [d for d in self.devices if isinstance(d, NativeNode) and d.model.get('kind') == 'hdmi']
        if len(sinks) != 1 or len(transmitters) != 1:
            raise ValueError('HDMI connection input requires one native sink and transmitter')
        if transmitters[0].model.get('sink') != sinks[0].name:
            raise ValueError('HDMI transmitter is not wired to the declared sink input')
        if self._native is None:
            raise RuntimeError('HDMI connection input requires an assembled native board')
        rows = [row for row in getattr(self, 'connection_profile', ()) if row.get('id') == 'hdmi']
        contacts = [signal for row in rows for signal in row.get('signals', ()) if signal.get('source') == 'gpio']
        controls = [device for device in self.devices if callable(getattr(device, 'set_gpio_input_pin', None))]
        if len(rows) != 1 or len(contacts) != 1 or len(controls) != 1:
            raise RuntimeError('HDMI cable input requires one wired GPIO contact and its board input device')
        contact = contacts[0]
        level = contact['active_level'] if connected else 1 - contact['active_level']
        controls[0].set_gpio_input_pin(contact['port'], contact['pin'], level, source=source)
        self._native.hdmi_connection(sinks[0].name, transmitters[0].name, connected)
        self.record('External HDMI sink connection', connected=connected, source=source)

    def begin_mmio_watch(self, windows: tuple[MmioWindow, ...], *, limit: BusRecordLimit):
        if self._running:
            raise RuntimeError('MMIO observation requires a paused board')
        if (not isinstance(windows, tuple) or not windows
                or any(not isinstance(window, MmioWindow) for window in windows)
                or type(limit) is not int or limit <= 0):
            raise ValueError('MMIO observation requires typed windows and a positive record limit')
        self.native.transaction_watch_begin([(window.begin, window.end) for window in windows], limit)

    def end_mmio_watch(self) -> tuple[BusTransaction, ...]:
        if self._running:
            raise RuntimeError('MMIO observation requires a paused board')
        batch = json.loads(self.native.transaction_watch_end())
        if (not isinstance(batch, dict) or set(batch) != {'transactions', 'omitted'}
                or type(batch['omitted']) is not int or batch['omitted'] != 0
                or not isinstance(batch['transactions'], list)):
            raise ValueError('Native MMIO observation is incomplete')
        return tuple(BusTransaction.from_wire(row) for row in batch['transactions'])

    def schedule(self, delay, callback):
        if self._context is None:
            raise RuntimeError('Peripheral scheduling requires an active device call')
        adapter = self._adapter
        adapter.next_token += 1
        token = adapter.next_token
        adapter.events[token] = callback
        self._context.schedule(self._context.now + delay, token)

    def queue_irq(self, core, line):
        if self._context is None:
            raise RuntimeError('Peripheral IRQ requires an active device call')
        self._context.raise_irq(core, line)

    def remap_low_ram(self):
        if self._context is None:
            raise RuntimeError('Memory selection requires an active device call')
        self._context.select_memory(0, 1)

    def scanout_state(self):
        return json.loads(self._native.scanout_state('scanout'))

    def scanout(self, instance=0, *, pixels=True, diagnostics=False, png=False):
        from emulator.scanout import observe
        return observe(self._native,instance,pixels=pixels,diagnostics=diagnostics,png=png)

    def scanout_main(self, instance=0, *, pixels=True, diagnostics=False, png=False):
        from emulator.scanout import observe
        return observe(self._native,instance,pixels=pixels,diagnostics=diagnostics,png=png,main_video=True)

    def read_memory_many(self, ranges, cpu_id=0):
        """Observe explicit RAM spans together, without ticks or device accesses."""
        if cpu_id not in (0, 1):
            raise ValueError('EXR II requester must be core 0 or 1')
        if self._context is not None:
            raise RuntimeError('Batch RAM observation requires a stopped board')
        if self._native is None:
            raise RuntimeError('Physical memory is not assembled')
        return self._native.physical_read_many(ranges)

    def read_memory(self, address, size, cpu_id=0):
        # The requester identifies a transport operation, never a private
        # CPU view: peripheral DMA always traverses the physical bus decoder.
        if cpu_id not in (0, 1):
            raise ValueError('EXR II requester must be core 0 or 1')
        if self._context is not None:
            return self._context.ram_read(address, size)
        if self._native is None:
            raise RuntimeError('Physical memory is not assembled')
        return self._native.physical_read(address, size)

    def inspect_memory(self, address, size, cpu_id=0):
        """Read memory a wait observes without ending the wait on its stores."""
        if cpu_id not in (0, 1):
            raise ValueError('EXR II requester must be core 0 or 1')
        if self._context is not None:
            return self._context.ram_read(address, size)
        if self._native is None:
            raise RuntimeError('Physical memory is not assembled')
        return self._native.physical_inspect(address, size)

    def write_memory(self, address, data, cpu_id=0):
        if cpu_id not in (0, 1):
            raise ValueError('EXR II requester must be core 0 or 1')
        if self._context is not None:
            return self._context.ram_write(address, bytes(data))
        if self._native is None:
            raise RuntimeError('Physical memory is not assembled')
        self._native.physical_write(address, bytes(data))

    def finish(self):
        from tools.emulator.prepare.board_inputs import BootInputs, PowerInputs
        def node(name, ranges, model, dependencies=()):
            return dict(name=name, boot_entries=['rom', 'loader'],
                        windows=[dict(base=a, size=b-a) for a,b in ranges],
                        dependencies=list(dependencies), model=model)
        bases = [number(row['base']) for row in sorted(
                     (row for row in self.profile.soc['blocks']
                      if row['kind'] == 'interrupt-controller' and row.get('processor_core_id')),
                     key=lambda row: row['processor_core_id'])]
        arbitration = 'unique' if self.interrupts.tie_profile is None else 'active-bitmap'
        release = self.profile.firmware['reset_release']
        nodes = [node(f'irq{c}', [(base, base+0x1000)], dict(kind='exr2-interrupt-controller',
                    options=dict(arbitration=arbitration), core=c, base=base, routes=None,
                    software=[dict(line=release['source'], pulse='release')] if c == 1 else []))
                 for c,base in enumerate(bases)]
        nodes += [node('timers', [(0xfff91000, 0xfff91040)],
                       dict(kind='exr2-system-timers', options=dict(main_targets=[0,1]), controllers=['irq0','irq1'])),
                  node('release', [], dict(kind='core-release', options=dict(released=False),
                                           core=1, request='release'))]
        nodes += [node('dram_controller', [(0xfff99000, 0xfff99100)], dict(kind='dram', options={})),
                  node('dram_phy', [(0xfff01000, 0xfff01248)], dict(kind='dram-phy', options={})),
                  node('reset_control', [(0xfffb2004, 0xfffb2018)], dict(kind='reset', options={}))]
        controls = next(d for d in self.devices if isinstance(d, BootInputs))
        # FFF88088/8C are the sleep wake timer and control the X30 stock
        # sleep entry (0x1220c88) programs; stock runs that never sleep never
        # touch them, so their saved clock state is unchanged.
        nodes.append(node('clocks', [(0xfff88000,0xfff88090),(0xfff8941c,0xfff89420)],
                          dict(kind='clocks',options=dict(output_settle_ticks=controls.clock48_settle_ticks,reset_ready=True))))
        nodes.append(node('block98000', [(0xfff98000,0xfff98300)],
            dict(kind='block-98000', options=dict(boot_source=controls.boot_source,selection_reset=0),
                 wiring=dict(decoder=0,selections=[dict(word=0,choice=0 if self.entry=='rom' else 1),
                     dict(word=1,choice=1),dict(word=2,choice=1)]))))
        native_clocks = [(d.windows[0][0]+0x2c, d.windows[0][0]+0x2e) for d in self.devices
                         if isinstance(d, NativeNode) and d.model['kind'] in ('sd-host', 'sdio-host')]
        clock_words = [address for address in (0xfff5002c,0xfff5102c)
                       if not any(begin == address for begin,_ in native_clocks)]
        if clock_words:
            nodes.append(node('sd_clocks', [(address,address+2) for address in clock_words],
                dict(kind='sdhci-clocks', words=[(address,2) for address in clock_words])))
        powers = [d for d in self.devices if isinstance(d, PowerInputs)]
        if len(powers) != 1:
            raise ValueError('Native analog inputs require one declared power peripheral assembly')
        power = powers[0]
        self.native_input_nodes = dict(adc='adc')
        nodes.append(node('adc', [(0xfff8a000,0xfff8a060)],
            dict(kind='adc', options=dict(conversion_ticks=power._transfer_ticks,
                                         samples=list(power.adc_samples)))))
        from tools.emulator.prepare.serial_parts import SerialInputs
        from tools.emulator.prepare.capture import CaptureModels
        from tools.emulator.prepare.liveview import NativeImaging, prepare as prepare_liveview
        capture = CaptureModels(self)
        native_nodes, native_wires, scene, assets = prepare_liveview(self)
        from tools.emulator.prepare.persistent import prepare as prepare_nand
        if any(isinstance(d, NativeNode) and d.model['kind']=='nand' for d in self.devices):
            prepare_nand(self, scene, assets)
        nodes.extend(native_nodes)
        native_wires.setdefault('imaging_routes', 'irq-routes')
        if 'imaging_routes' in native_wires:
            for controller in nodes[:2]:
                controller['model']['routes'] = 'imaging_routes'
        models = {}
        occupied = [(w['base'],w['base']+w['size']) for n in nodes for w in n['windows']]
        # Reserve native ownership before partitioning transition apertures,
        # but construct nodes in the checked board's attachment order. Wiring
        # may refer to an earlier pulse/clock block that is still being ported.
        occupied += [window for d in self.devices if isinstance(d, NativeNode) for window in d.windows]
        adapter_kinds = {}
        capture_nodes = {}
        scene.setdefault('files', {})
        scene['files']['sd_files'] = {}
        for index, (path, payload) in enumerate(getattr(self, '_storage_files', ())):
            key = f'sd_file_{index}'
            scene['files']['sd_files'][path] = key
            assets[key] = bytes(payload)
        from tools.emulator.prepare.card import storage_nodes
        self.native_storage_nodes = storage_nodes((d.name, d.model) for d in self.devices if isinstance(d, NativeNode))
        for i, device in enumerate(self.devices):
            if isinstance(device, NativeNode):
                nodes.append(node(device.name, device.windows, device.model, device.dependencies))
                continue
            if isinstance(device, (BootInputs, SerialInputs)):
                continue
            if isinstance(device, PowerInputs):
                required, select, present, _ = device._spi0_contract
                def pin_level(row):
                    return dict(pin=dict(port=row[0], pin=row[1]), high=bool(row[2]))
                spi0 = (dict(required=required, selection=pin_level(select), presence=pin_level(present))
                        if device.spi0_input_profile is not None else None)
                from tools.emulator.prepare.core_devices import power_peripherals
                native = power_peripherals(len(self.ram), gpio='serial_gpio', spi0=spi0,
                                           transfer_ticks=device._transfer_ticks)
                nodes.append(node(native.name, native.windows, native.model, native.dependencies))
                occupied.extend(native.windows)
                continue
            if isinstance(device, NativeImaging) or capture.is_part(device):
                continue
            native = capture.model(device) if capture.owns(device) else None
            control = rust_model_spec(device)
            name = f'peripheral_{i}_{type(device).__name__.lower()}' if native is None else f'peripheral_{i}_{native["kind"].replace("-", "_")}'
            ranges = []
            # Partition overlapping windows in the declared attachment order.
            source_ranges = (control[0] if control is not None else
                             capture.windows(device) if native is not None else adapter_windows(device))
            for lo, hi in source_ranges:
                hi = hi if hi % 4 == 2 else (hi+3) & ~3
                pieces = [(lo, hi)]
                for begin,end in occupied:
                    pieces = [(a,b) for x,y in pieces for a,b in ((x,min(y,begin)),(max(x,end),y)) if a < b]
                ranges.extend(pieces)
            occupied.extend(ranges)
            if control is not None:
                nodes.append(node(name, ranges, control[1]))
                continue
            adapter_kinds[name] = type(device).__name__
            if native is not None:
                nodes.append(node(name, ranges, native))
                capture_nodes.setdefault(native['kind'], []).append(name)
                continue
            adapter = PeripheralAdapter(self, device)
            models[name] = lambda options, adapter=adapter: adapter
            nodes.append(node(name, ranges, dict(kind='adapter', adapter=dict(
                implementation=type(device).__module__+'.'+type(device).__qualname__, options={},
                references={'irq0':'irq0','irq1':'irq1'}, wires=[]))))
        for item in nodes:
            kind = adapter_kinds.get(item['name'])
            if kind is None:
                continue
            groups = [group for group in ADAPTER_PEERS if kind in group]
            item['dependencies'] = sorted({name for name, peer in adapter_kinds.items()
                                           if name != item['name'] and any(peer in group for group in groups)})
        from tools.emulator.prepare.serial_parts import prepare as prepare_serial_parts
        capture.connect_liveview(nodes)
        nodes, wires = prepare_serial_parts(self, nodes, models, adapter_kinds)
        from tools.emulator.prepare.fe80 import prepare as prepare_fe80
        prepare_fe80(self, nodes, wires)
        from tools.emulator.prepare.focus_imaging import prepare as prepare_focus_imaging
        prepare_focus_imaging(self, nodes, wires)
        power = next(d for d in self.devices if isinstance(d, PowerInputs))
        wires['usb_cable'] = {'logic-level': power.usb_connected}
        wires['display_output_hold'] = {'logic-level': False}
        windows = [(w['base'],w['base']+w['size']) for n in nodes for w in n['windows']]
        for category, inputs in capture.scene.items():
            target = scene.setdefault(category, {})
            if target.keys() & inputs.keys():
                raise ValueError('Capture and live-view input names overlap')
            target.update(inputs)
        if assets.keys() & capture.assets.keys() or native_wires.keys() & capture.wires.keys():
            raise ValueError('Capture and live-view resource names overlap')
        assets.update(capture.assets)
        self._sensor_inputs = tuple(scene.get('sensors', ()))
        plan = dict(schema=1, boot_entry=self.entry,
                    wires={**wires, **native_wires, **capture.wires}, nodes=nodes)
        graph = execution_graph(self.profile, self.entry, windows, self.tick_ratio, discovery=self.discovery)
        self._native = Board(json.dumps(graph), json.dumps(plan),
                               json.dumps(scene), assets, models,
                               execution_mode='discovery' if self.discovery else 'strict',
                               continue_refusals=self.discovery_continue_refusals)
        power._adc_native = self._native
        self.native_devices = capture_nodes
        self.devices = [d for d in self.devices
                        if not capture.owns(d)]
        from tools.emulator.prepare.nand import Nand
        self.nand = Nand(self, self.native_storage_nodes['nand']) if 'nand' in self.native_storage_nodes else None
        if self.entry == 'rom':
            rom = self.profile.rom_file.read_bytes()
            if hashlib.sha256(rom).hexdigest() != self.profile.rom_hash:
                raise ValueError('Captured ROM hash mismatch')
            self._native.physical_write(number(self.profile.soc['rom_address']), rom)
        else:
            section = next(s for s in self.manifest['sections'] if s['name']=='boot')
            boot = (self.profile.root / section['file']).read_bytes()
            if len(boot) != section['size']:
                raise ValueError('Boot section size mismatch')
            self.write_memory(number(section['address']), boot)
        selector = json.dumps(dict(cp=15, wide=False, secure=0, crn=1, crm=0, opc1=0, opc2=0))
        value = self._native.coprocessor(1, selector, None)
        self._native.coprocessor(1, selector, value | 1 << 13)
        self._native.watch_pcs(sorted(self.profile.entry_labels))

    @property
    def execution_policy(self):
        return self._native.execution_policy()

    def set_execution_policy(self, policy):
        """Select exact qualification or interactive full-block progress while paused."""
        if self._running:
            raise RuntimeError('Execution policy requires a stopped board')
        self._native.set_execution_policy(policy)

    def run(self, limit=100000, *, pause_after=None, pause_at_tick=None,
            store_watches=None, device_watches=None, contact_watch=False):
        """Advance a relative budget, with absolute instruction/time pauses.

        Instruction counts aggregate work across processors. Tick deadlines
        use the parallel time frontier of the furthest-ahead processor;
        another processor can catch up without advancing that frontier.
        The soft instruction threshold finishes the current scheduler cycle.
        Hard limits preserve a partial slice for the next host call. An
        instruction observer can return InstructionAction.PAUSE to leave the
        processor stopped before that instruction; continuing the observer
        or removing its points allows a later run to resume. A contact watch
        ends the run after the host contact queue changes. Return whether a
        watched store or device publication ended a continuation.
        """
        if type(limit) is not int or not 0 <= limit < 1 << 64:
            raise ValueError('limit must be an unsigned 64-bit instruction count')
        if pause_after is not None and (type(pause_after) is not int or not 0 <= pause_after < 1 << 64):
            raise ValueError('pause_after must be an unsigned 64-bit instruction count')
        if pause_at_tick is not None and (type(pause_at_tick) is not int or not 0 <= pause_at_tick < 1 << 64):
            raise ValueError('pause_at_tick must be an unsigned 64-bit tick')
        ceiling = getattr(self, 'instruction_ceiling', None)
        if ceiling is not None:
            if type(ceiling) is not int or ceiling <= 0:
                raise ValueError('instruction_ceiling must be a positive instruction count')
            remaining = ceiling - self.instructions
            if remaining <= 0:
                raise RuntimeError(f'Total instruction ceiling reached ({ceiling:,})')
            limit = min(limit, remaining)
        start = self.instructions
        end = start + limit
        if end >= 1 << 64:
            raise ValueError('board instruction limit overflow')
        if pause_after is not None and pause_after <= start:
            pause_after = start + min(self.quantum, limit)
        self._running = True
        published = False
        observer_failed = False
        observer_stores = [span for spans in self._run_observer_store_watches.values() for span in spans]
        watched_stores = list(store_watches or ()) + observer_stores
        try:
            while self.instructions < end:
                stopped = self._native.run_window(end, self.quantum, pause_after, pause_at_tick,
                                                  watched_stores or None, device_watches,
                                                  contact_watch)
                stop = self._native.continuation_stop() if stopped and observer_stores else None
                observer_stop = (stop is not None and stop['kind'] == 'store'
                    and any(lo <= stop['address'] < hi for lo, hi in observer_stores)
                    and not any(lo <= stop['address'] < hi for lo, hi in store_watches or ()))
                published |= stopped and not observer_stop
                # Drain observers at their publication stores and instruction
                # boundaries, even when one caller continuation spans many frames.
                self._now = self._native.now
                self._running = False
                try:
                    for observe in tuple(self._run_observers): observe()
                except BaseException:
                    observer_failed = True
                    raise
                finally:
                    self._running = True
                event = self._native.instruction_event()
                if event is None:
                    if observer_stop:
                        continue
                    break
                if self.instruction_observer is None:
                    raise RuntimeError('Instruction points require a host observer')
                core, pc = event
                self._now = self._native.now
                self._running = False
                try:
                    if self.instruction_observer(self.cpus[core], core, pc) is InstructionAction.PAUSE:
                        break
                    self._native.instruction_resume(core, pc)
                finally:
                    self._running = True
        except Exception as error:
            if not observer_failed and self.failure is None:
                self.failure = dict(message=str(error))
            raise
        finally:
            self._running = False
            self._now = self._native.now
            for observe in tuple(self._run_observers):observe()
        return published

    def discovery_report(self):
        if self.discovery:
            return self.discovery_runtime.report()
        runtime = self.state()
        return dict(execution_mode='strict', counts_as_boot=True,
                    unmodeled_mmio=runtime['bus']['unmodeled'],
                    intervention_frontier=[], worklist=[])

    def set_live_rgb(self, width, height, rgb):
        self._native.image_rgb('live_image', width, height, bytes(rgb))
        return dict(scene='external-rgb',width=width,height=height)

    def set_scene_rgb(self, width, height, rgb, *, white_luminance=None):
        color = self.profile.board.get('capture_color', {})
        radiometry = color.get('radiometry')
        if radiometry is not None and not self._sensor_inputs:
            raise ValueError('Physical RGB scene requires a connected sensor input')
        if white_luminance is None:
            white_luminance = 10000. if radiometry is None else radiometry['white_luminance']
        for name in self._sensor_inputs:
            self._native.sensor_rgb(name, width, height, bytes(rgb), white_luminance)
        if radiometry is None:
            self.set_live_rgb(width, height, rgb)
        else:
            self._native.image_sensor('live_image')
        return dict(scene='external-rgb', width=width, height=height,
                    white_luminance=white_luminance, luminance_unit='cd/m²')

    def set_scene_raf(self, raf):
        if not self._sensor_inputs:
            raise ValueError('Board has no sensor input for RAF')
        for name in self._sensor_inputs:
            self._native.sensor_raf(name, bytes(raf))
        self._native.image_sensor('live_image')
        return dict(scene='external-raf')

    def set_scene_raw16(self, width, height, raw):
        """Publish a little-endian U16 RAW raster to every sensor input as is.

        No radiometry: exposure does not scale it. The sensor's programmed
        window and transfer format still control what DMA delivers."""
        if not self._sensor_inputs:
            raise ValueError('Board has no sensor input for RAW samples')
        if type(width) is not int or type(height) is not int or len(raw) != width * height * 2:
            raise ValueError('RAW scene requires width x height U16 samples')
        for name in self._sensor_inputs:
            self._native.sensor_raw16(name, width, height, bytes(raw))
        self._native.image_sensor('live_image')
        return dict(scene='external-raw16', width=width, height=height)

    def retain_persistent_media(self, fresh):
        if (self.nand is None) != (fresh.nand is None):
            raise ValueError('Power cycle changed NAND topology')
        if self.nand is not None:
            fresh.nand.retain(self.nand.medium())

    def use_live_analytic(self):
        self._native.image_analytic('live_image')
        return dict(scene='native-moving-integer-pattern',
                    fps=12_000_000 / self.live_preview_state()['clock']['period'])

    def configure_live_preview(self, policy):
        from emulator.viewer.x70_110.preview_cadence import PROFILE
        if policy['statistics_profile'] != PROFILE:
            raise ValueError('Unknown native preview statistics policy')
        values = [policy[k] for k in ('frames_per_second', 'statistics_every_frames', 'active_statistics_every_frames')]
        if any(type(v) is not int or not 1 <= v <= 60 for v in values):
            raise ValueError('Preview frame rate and dividers must be integers from 1 to 60')
        self._native.configure_frames('live_frames', round(12_000_000 / values[0]), json.dumps(dict(
            kind='activity', idle_frames=values[1], active_frames=values[2])))
        return self.live_preview_state()

    def live_preview_state(self):
        return json.loads(self._native.frame_state('live_frames'))

    def state(self):
        from fujimod.emulator.board import BoardState
        return BoardState(json.loads(self._native.state()), self._native.complete_state())

    def execution_boundary(self):
        """Observe processor/IRQ/scheduler state without running the board."""
        from fujimod.emulator.processor import rprofile_boundary
        return rprofile_boundary(self)

    def checkpoint(self, previous=None):
        """Capture the whole stopped Rust session, including physical inputs."""
        if self.failure is not None:
            raise RuntimeError('A failed execution has no checkpoint: '+str(self.failure['message']))
        return self._native.checkpoint(previous)

    def restore_checkpoint(self, saved):
        # The failed run is discarded with the execution it belonged to;
        # checkpoint() never captures a failed board.
        self._native.restore_checkpoint(saved)
        self.failure = None
        for observe in tuple(self._restore_observers):
            observe()

    def complete_state_json(self):
        return json.loads(self._native.complete_state().json())

    def state_comparison(self):
        from tools.emulator.prepare.state import runtime_state
        return runtime_state(self)

    def snapshot(self):
        return dict(backend='shared-native', firmware_id=self.firmware_id,
                    instructions=self.instructions, virtual_ticks=self.virtual_ticks,
                    failure=self.failure, runtime=self.state())

    def close(self):
        if self._native is not None:
            self._native.close()
