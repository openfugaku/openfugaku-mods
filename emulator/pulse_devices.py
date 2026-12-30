"""Bounded FFFA9 pulse-output configuration, without external waveforms.

Legacy X70 1.10 stock 91A520 programs repetitive output mode, divider, period/reload and
duty registers, then uses a high-halfword write mask to enable a channel.
Stock 91BF88's exact channel0 208B and channel4 2089 configurations can
also be armed with thresholdFFFF, without supplying a count or completion.
The fixed-low input fixture permits +8 samples from the guest's zero reset.
A separate named lens-feedback fixture accepts unsigned external edge events
and exposes their modulo16-bit count. Neither uses instruction ticks as motion.
The configured interval-clock profile retains five-word 8000..8003 periodic
and C000..C003 one-shot configurations on channels0/2/4/6/8/9/11.
The stock9000/D000 output-control variants retain that same timer count law,
with IRQ14/16/18/1A/1C/1D/1F.
Divider counts use a declared virtual-clock law, not measured oscillator timing.
"""
from dataclasses import dataclass, asdict
from enum import Enum
from .hardware import UnsupportedDevice

class PulseClockProfile(Enum):
    CONFIGURED = 'exr2-configured-interval-clocks-unmeasured'


@dataclass
class PulseTimer:
    due_tick: int | None
    period_ticks: int
    irq_cpu: int
    one_shot: bool



class PulseOutputs:
    native_dependencies = frozenset()
    BASE = 0xfffa9000
    CHANNEL_BASE = 0xfffa9100
    CHANNEL_COUNT = 12
    CHANNEL_OFFSETS = (0, 4, 8, 0xc, 0x10)
    COUNTER_CONTROLS = {0: 0x208b, 4: 0x2089}
    COUNTER_MODES = (0x2089,0x208a,0x208b)
    COUNTER_FIXED_LOW_PROFILE = 'focus-counter-inputs-fixed-low-no-edges'
    COUNTER_LENS_PROFILE = 'declared-lens-step-feedback-unmeasured'
    COUNTER_INPUT_PROFILES = (COUNTER_FIXED_LOW_PROFILE,COUNTER_LENS_PROFILE)
    CONFIGURED_TIMER_IRQS = {0: 0x14, 2: 0x16, 4: 0x18, 6: 0x1a, 8: 0x1c, 9: 0x1d, 11: 0x1f}

    def __init__(self, board, *, counter_input_profile=None, timer_profile=None, counter_channels=(0,4)):
        if counter_input_profile not in (None, *self.COUNTER_INPUT_PROFILES):
            raise ValueError(f'Unsupported pulse counter input profile {counter_input_profile!r}')
        if (type(counter_channels)is not tuple or not counter_channels
                or any(type(ch)is not int or ch not in range(8)for ch in counter_channels)
                or len(set(counter_channels))!=len(counter_channels)):
            raise ValueError('Counter inputs require unique declared channels in the first routing bank')
        self.counter_channels=counter_channels
        self.board = board
        self.counter_input_profile = counter_input_profile
        self.timer_profile = PulseClockProfile(timer_profile) if timer_profile is not None else None
        self.configured_timers = {}
        self.timer_expiries = 0
        self.counter_samples = dict.fromkeys(counter_channels,0)
        self.last_counter_sample = None
        self.counter_edge_history = []
        self.counter_generations = dict.fromkeys(counter_channels,0)
        self.counter_expected = dict.fromkeys(counter_channels,0)
        self.registers = {}
        self.enabled = 0
        self.starts = self.stops = 0
        self.counter_route_written = False
        self.board.record('Pulse-output idle controller fixture',
                          provenance='zero initial configuration; stock repetitive-output writes retained',
                          limits='No physical output, counter progression, IRQ, DMA or completion fixture')
        if counter_input_profile is not None:
            self.board.record('Pulse counter external-input fixture',
                              profile=counter_input_profile,
                              provenance=('Declared fixed-low external inputs with no count edges; initial count is written by stock91BF88'
                                  if counter_input_profile==self.COUNTER_FIXED_LOW_PROFILE else
                                  'Named virtual lens-controller edge input; stock91BF88 initializes count0; physical feedback law unmeasured'),
                              limits='No measured signal/pin identity or feedback ratio; no actuator completion, tick clock, capture, IRQ or DMA')

    def _location(self, address, size):
        if size != 4 or address & 3:
            return None
        if address == self.BASE:
            return 'enable', None, 0
        if address == self.BASE+0x10:
            return 'input_route', None, 0x10
        delta = address-self.CHANNEL_BASE
        if 0 <= delta < self.CHANNEL_COUNT*0x100:
            channel, offset = divmod(delta, 0x100)
            if offset in self.CHANNEL_OFFSETS:
                return 'channel', channel, offset
        return None

    def contains(self, address, size):
        return self._location(address, size) is not None

    def mmio_ranges(self):
        """Declared superset of the start addresses contains() accepts."""
        return ((self.BASE, self.BASE+0x11),
                (self.CHANNEL_BASE, self.CHANNEL_BASE+self.CHANNEL_COUNT*0x100))

    def _counter_configuration(self,channel):
        base=self.CHANNEL_BASE+channel*0x100
        if (channel not in self.counter_channels or not self.enabled&(1<<channel)
                or self.registers.get(base)not in self.COUNTER_MODES
                or not self.counter_route_written
                or (self.registers.get(self.BASE+0x10,0)>>(channel*4))&15!=channel
                or self.registers.get(base+4,0)!=0
                or any(self.registers.get(base+o)!=value for o,value in ((0xc,0),(0x10,0xffff)))
                or type(self.registers.get(base+8)) is not int or not 0<=self.registers[base+8]<=0xffff):
            raise UnsupportedDevice('Declared lens feedback requires exact armed counter configuration')
        if (self.counter_input_profile==self.COUNTER_LENS_PROFILE
                and (type(self.counter_expected[channel]) is not int
                     or self.registers[base+8]!=self.counter_expected[channel])):
            raise UnsupportedDevice('Declared lens count differs from guest reset and external edge history')
        return base

    def add_counter_edges(self,channel,count,*,source):
        """Unsigned external edges; stock code applies direction and scaling."""
        if (self.counter_input_profile!=self.COUNTER_LENS_PROFILE or source!=self.COUNTER_LENS_PROFILE
                or type(channel) is not int or channel not in self.counter_channels
                or type(count) is not int or not 0<=count<=0xffff):
            raise UnsupportedDevice('Lens counter edges require the named feedback fixture and typed bounded inputs')
        base=self._counter_configuration(channel)
        before=self.registers[base+8]
        after=(before+count)&0xffff
        self.registers[base+8]=after
        self.counter_expected[channel]=after
        event=dict(channel=channel,edges=count,previous=before,value=after,
                   generation=self.counter_generations[channel],tick=self.board.virtual_ticks,source=source)
        self.counter_edge_history.append(event)
        if len(self.counter_edge_history)>256:del self.counter_edge_history[:-256]
        self.board.record('Declared lens counter input edges',**event,
                          limits='Virtual edge source only; no elapsed-time count, physical encoder ratio or automatic IRQ')

    def counter_accepts_edges(self,channel):
        return (channel in self.counter_channels and bool(self.enabled&(1<<channel))
            and self.registers.get(self.CHANNEL_BASE+channel*0x100)in self.COUNTER_MODES)

    def read(self, core, address, size):
        location = self._location(address, size)
        if location is None:
            raise UnsupportedDevice(f'Unmodeled pulse-output read {address:#x}/{size}')
        if location[0] == 'enable':
            return self.enabled
        if (location[0] == 'channel' and location[2] in (8, 0xc)
                and self.enabled & (1 << location[1])
                and self.registers.get(self.CHANNEL_BASE+location[1]*0x100, 0)
                in self.COUNTER_MODES and location[1]in self.counter_channels):
            if self.counter_input_profile==self.COUNTER_LENS_PROFILE and location[2]==8:
                channel=location[1]
                self._counter_configuration(channel)
                value=self.registers[address]
                self.counter_samples[channel]+=1
                self.last_counter_sample=dict(cpu=core,channel=channel,address=hex(address),value=value,
                    profile=self.counter_input_profile,generation=self.counter_generations[channel])
                return value
            if (self.counter_input_profile == self.COUNTER_FIXED_LOW_PROFILE
                    and location[2] == 8):
                channel = location[1]
                base = self.CHANNEL_BASE+channel*0x100
                if (not self.counter_route_written
                        or (self.registers.get(self.BASE+0x10, 0) >> (channel*4)) & 0xf != channel
                        or self.registers.get(base+4, 0) != 0
                        or any(self.registers.get(base+o) != value
                               for o, value in ((8, 0), (0xc, 0), (0x10, 0xffff)))):
                    raise UnsupportedDevice('Fixed-low counter sample requires exact guest-zero arm')
                self.counter_samples[channel] += 1
                self.last_counter_sample = {'cpu': core, 'channel': channel,
                                            'address': hex(address), 'value': 0,
                                            'profile': self.counter_input_profile}
                if self.counter_samples[channel] == 1:
                    self.board.record('Pulse counter fixed-low sample', **self.last_counter_sample,
                                      provenance='Guest-written count0 retained with declared absent external edges',
                                      limits='Sample is stationary/disconnected input; no movement or completion is implied')
                return self.registers[address]
            raise UnsupportedDevice(f'Armed channel{location[1]} counter read has unresolved external clock/input')
        return self.registers.get(address, 0)

    def write(self, core, address, size, value):
        location = self._location(address, size)
        if location is None:
            raise UnsupportedDevice(f'Unmodeled pulse-output write {address:#x}/{size}')
        value &= 0xffffffff
        kind, channel, offset = location
        if kind == 'input_route':
            # Each declared input uses its own route nibble. Guest updates
            # preserve the other channels; armed counters cannot be rerouted.
            mask=sum(15<<(channel*4)for channel in self.counter_channels)
            if value&~mask or any((value>>(channel*4))&15 not in (0,channel)for channel in self.counter_channels):
                raise UnsupportedDevice(f'Unmodeled pulse counter input route {value:#x}')
            for selected in self.counter_channels:
                if (self.enabled & (1 << selected)
                        and self.registers.get(self.CHANNEL_BASE+selected*0x100)in self.COUNTER_MODES
                        and (value >> (selected*4)) & 0xf != selected):
                    raise UnsupportedDevice('Changing an armed counter input route is unresolved')
            self.registers[address] = value
            self.counter_route_written = True
            return
        if kind == 'enable':
            mask, levels = value >> 16, value & 0xffff
            if mask & ~0xfff or levels & ~mask:
                raise UnsupportedDevice(f'Unsupported pulse-output enable mask {value:#x}')
            next_enabled = (self.enabled & ~mask) | levels
            starting = next_enabled & ~self.enabled
            timers = {}
            for selected in range(self.CHANNEL_COUNT):
                if starting & (1 << selected):
                    base = self.CHANNEL_BASE+selected*0x100
                    control = self.registers.get(base, 0)
                    period = self.registers.get(base+8, 0)
                    reload = self.registers.get(base+0xc, 0)
                    duty = self.registers.get(base+0x10, 0)
                    if (self.timer_profile is PulseClockProfile.CONFIGURED
                            and control & ~0x5000 in range(0x8000, 0x8004)):
                        if (selected not in self.CONFIGURED_TIMER_IRQS or not 0 < period <= 0xffff
                                or reload != period - 1 or duty != 0
                                or any(base + offset not in self.registers for offset in self.CHANNEL_OFFSETS)):
                            raise UnsupportedDevice(f'Incomplete configured interval timer channel{selected}')
                        line = self.CONFIGURED_TIMER_IRQS[selected]
                        targets = [cpu for cpu, bank in enumerate(self.board.interrupts.banks)
                                   if bank.enabled & (1 << line)]
                        if len(targets) != 1:
                            raise UnsupportedDevice(f'Configured timer IRQ{line:#x} has no unique enabled bank')
                        interval = period * (1, 8, 32, 128)[control & 3]
                        timers[selected] = PulseTimer(self.board.virtual_ticks + interval, interval,
                                                      targets[0], bool(control & 0x4000))
                        continue
                    if selected in self.counter_channels and control in self.COUNTER_MODES:
                        if (not self.counter_route_written or period != 0
                                or reload != 0 or duty != 0xffff
                                or self.registers.get(base+4, 0) != 0
                                or (self.registers.get(self.BASE+0x10, 0) >> (selected*4)) & 0xf != selected
                                or any(base+o not in self.registers for o in (0, 8, 0xc, 0x10))):
                            raise UnsupportedDevice(f'Incomplete/unsupported channel{selected} counter arm')
                        continue
                    if (control not in range(0x8800, 0x8804) or period < 2
                            or reload != period-1 or not 0 < duty <= period):
                        raise UnsupportedDevice(f'Incomplete/unsupported repetitive pulse start channel{selected}: '
                                                f'control={control:#x}, period={period}, reload={reload}, duty={duty}')
            stopping = self.enabled & ~next_enabled
            for selected in tuple(self.configured_timers):
                if stopping & (1 << selected):
                    del self.configured_timers[selected]
            self.configured_timers.update(timers)
            self.enabled = next_enabled
            self.starts += starting.bit_count()
            self.stops += stopping.bit_count()
            for selected in self.counter_channels:
                if starting&(1<<selected) and self.registers.get(self.CHANNEL_BASE+selected*0x100)in self.COUNTER_MODES:
                    self.counter_generations[selected]+=1
            self.board.record('Pulse-output enable write', cpu=core, masked_word=hex(value),
                              enabled_mask=hex(self.enabled), started_mask=hex(starting),
                              stopped_mask=hex(stopping),
                              limits='Configuration/arm state only; no count progression, completion, external pulse or peripheral effect')
            return
        if offset == 0:
            timer_control=(self.timer_profile is PulseClockProfile.CONFIGURED
                           and value & ~0x5000 in range(0x8000, 0x8004))
            if not timer_control and value not in range(0x8800, 0x8804) and not(channel in self.counter_channels and value in self.COUNTER_MODES):
                raise UnsupportedDevice(f'Unmodeled pulse-output control mode {value:#x}')
        elif offset == 4:
            if value not in (0, 1):
                raise UnsupportedDevice(f'Unmodeled pulse-output polarity/configuration {value:#x}')
        elif value > 0xffff:
            raise UnsupportedDevice(f'Pulse-output count exceeds proven 16-bit range {value:#x}')
        if (self.counter_input_profile in self.COUNTER_INPUT_PROFILES
                and self.enabled & (1 << channel)
                and self.registers.get(self.CHANNEL_BASE+channel*0x100) in self.COUNTER_MODES and channel in self.counter_channels
                and ((offset in (8, 0xc) and value != 0)
                     or (offset == 0x10 and value != 0xffff)
                     or (offset == 4 and value != 0)
                     or (offset == 0 and value != self.registers.get(self.CHANNEL_BASE+channel*0x100)))):
            raise UnsupportedDevice('Changing an armed counter input configuration is unresolved')
        self.registers[address] = value
        if kind=='channel' and offset==8 and channel in self.counter_channels:
            self.counter_expected[channel]=value

    def tick(self, board):
        if board is not self.board or getattr(board, 'failure', None) is not None:
            return
        for channel, timer in self.configured_timers.items():
            if timer.due_tick is None or board.virtual_ticks < timer.due_tick:
                continue
            line = self.CONFIGURED_TIMER_IRQS[channel]
            board.queue_irq(timer.irq_cpu, line)
            elapsed = 1 if timer.one_shot else 1 + (board.virtual_ticks - timer.due_tick) // timer.period_ticks
            timer.due_tick = None if timer.one_shot else timer.due_tick + elapsed * timer.period_ticks
            self.timer_expiries += elapsed
            board.record('Configured interval timer expiry', channel=channel, physical_irq=hex(line),
                         elapsed_periods=elapsed,
                         limits='Count/divider timing is a declared virtual law; guest ISR owns disable')

    def next_event_tick(self, now):
        deadlines = [timer.due_tick for timer in self.configured_timers.values()
                     if timer.due_tick is not None]
        return min(deadlines) if deadlines else None

    def snapshot(self):
        armed_counter_channels = [channel for channel in self.counter_channels
                                  if self.enabled & (1 << channel)
                                  and self.registers.get(self.CHANNEL_BASE + channel * 0x100)
                                  in self.COUNTER_MODES]
        return {'name': 'PulseOutputs', 'enabled_mask': hex(self.enabled),
                'starts': self.starts, 'stops': self.stops,
                'armed_counter_channels': armed_counter_channels,
                'counter_route_written': self.counter_route_written,
                'counter_input_profile': self.counter_input_profile,
                'counter_channels': self.counter_channels,
                'timer_profile': self.timer_profile.value if self.timer_profile is not None else None,
                'configured_timers': {channel: asdict(timer) for channel, timer in self.configured_timers.items()},
                'configured_timer_expiries': self.timer_expiries,
                'counter_samples': dict(self.counter_samples),
                'counter_generations': dict(self.counter_generations),
                'counter_edge_history': list(self.counter_edge_history),
                'limits': ['No physical output or actuator completion is supplied.',
                           'The interval-clock profile admits configured 8000..8003 periodic and C000..C003 one-shot channels0/2/4/6/8/9/11 with IRQ14/16/18/1A/1C/1D/1F; clock units and latency are unmeasured.',
                           'Armed counter inputs retain guest configuration and explicit external count edges only; no count progression is generated from elapsed time.',
                           'Unconfigured automatic edges, IRQ/DMA and physical waveforms remain unresolved.']}
