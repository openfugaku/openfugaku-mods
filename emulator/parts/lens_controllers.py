"""Two stock-driver-derived lens register interfaces and finite motor effects.

Mixed-width words: X100T 1.11 a13410/b50e78 and a146f4. Three-byte
writes: X30 1.03 9e731c/a18ac4/b8d708. These are distinct wire protocols,
not an alternative interpretation of the X70 bank/register endpoint.

Only transmitted registers, physical IRQ routing, counter inputs and virtual
time drive effects. Clock scale, zero-step settling and the relative origin
are explicit unmeasured inputs; no optical or mechanical calibration is claimed.
"""
from copy import deepcopy

from emulator.hardware import UnsupportedDevice
from emulator.pulse_devices import PulseOutputs


class FiniteLensAxes:
    """Relative finite travel, encoder edges and wired end-of-motion outputs."""
    native_dependencies = frozenset()
    COUNTER_DIVIDER = 1
    HOME_THRESHOLD = 8

    def __init__(self, board, *, pulse_source, gpio_source, ticks_per_step=1000, settle_ticks=4000, irq_cpu=0,counter_outputs=None):
        if pulse_source.board is not board or any(type(v) is not int or v < 1
                for v in (ticks_per_step, settle_ticks)):
            raise ValueError('Lens axes require their attached counter peer and positive clocks')
        self.board, self.pulses = board, pulse_source
        if gpio_source.board is not board:
            raise ValueError('Lens position input requires the attached GPIO peer')
        self.gpio = gpio_source
        self.ticks_per_step, self.settle_ticks = ticks_per_step, settle_ticks
        if type(irq_cpu) is not int or irq_cpu not in (0, 1):
            raise ValueError('Lens output requires an explicit interrupt-controller bank')
        self.irq_cpu = irq_cpu
        self.registers, self.pending, self.words = {}, {}, []
        self.position = {'focus': 0, 'iris': 0}
        self.completed = {'focus': 0, 'iris': 0}
        if counter_outputs is None:
            counter_outputs=(('focus',4,self.COUNTER_DIVIDER),)
        if (type(counter_outputs)is not tuple or len(counter_outputs)>12
                or any(type(row)is not tuple or len(row)!=3 or row[0]not in self.position
                    or type(row[1])is not int or row[1]not in self.pulses.counter_channels
                    or type(row[2])is not int or row[2]<1 for row in counter_outputs)
                or len({row[1]for row in counter_outputs})!=len(counter_outputs)):
            raise ValueError('Lens feedback requires explicit axis/channel/divider wiring')
        self.counter_outputs=counter_outputs
        self.counter_remainders={channel:0 for _,channel,_ in counter_outputs}

    def _focus_home_level(self):
        return int(self.position['focus']>=self.HOME_THRESHOLD)

    def _focus_sensor(self):
        # interface GPIO2d -> GPIO0.0 on both bodies. The body part declares
        # its virtual home-vane offset; location/polarity are unmeasured.
        level = self._focus_home_level()
        if self.gpio.gpio_input_pin(0, 0) != level:
            self.gpio.set_gpio_input_pin(0, 0, level, source=type(self).__name__)
            bank = self.board.interrupts.banks[self.irq_cpu]
            # Source8 uses two edge-mode bits at 180h. The stock binding
            # selects mode1 for a rising vane edge, mode2 for falling.
            mode = bank.config.get(0x180, 0) >> 16 & 3
            if mode == (1 if level else 2) or mode == 3:
                self.board.queue_irq(self.irq_cpu, 8)

    def _position_changed(self, axis):
        if axis == 'focus':
            self._focus_sensor()

    def contains(self, address, size):
        return False

    def mmio_ranges(self):
        return ()

    def _move(self, axis, steps, sign, line, *, period=None):
        # An updated command replaces the prior target at the physical position
        # reached so far. Register writes never move a motor retroactively.
        self.tick(self.board)
        self._begin(axis, steps, sign, line, period=period)

    def _begin(self, axis, steps, sign, line, *, period=None, started=None):
        now = self.board.virtual_ticks if started is None else started
        period = self.ticks_per_step if period is None else period
        self.pending[axis] = dict(started=now, steps=steps, delivered=0, sign=sign,
            period=period, due=now + (steps * period if steps else self.settle_ticks),
            line=line)
        self.board.record('Lens finite motion', part=type(self).__name__, axis=axis,
            steps=steps, sign=sign, period=period, due=self.pending[axis]['due'])

    def _stop(self, axis):
        self.tick(self.board)
        self.pending.pop(axis, None)

    def _retain(self, core, word):
        self.words.append(dict(cpu=core, word=word, tick=self.board.virtual_ticks))
        del self.words[:-512]

    def next_event_tick(self, now):
        return min((p['started'] + (p['delivered'] + 1) * p['period']
                    if p['delivered'] < p['steps'] else p['due']
                    for p in self.pending.values()), default=None)

    def tick(self, board):
        changed = False
        for axis in list(self.pending):
            while axis in self.pending:
                p = self.pending[axis]
                now = board.virtual_ticks
                total = min(p['steps'], max(0, (now - p['started']) // p['period']))
                edges = total - p['delivered']
                if edges:
                    # A disabled capture counter does not latch external edges.
                    for output_axis,channel,divider in self.counter_outputs:
                        if axis==output_axis:
                            count,self.counter_remainders[channel]=divmod(self.counter_remainders[channel]+edges,divider)
                            if count and self.pulses.counter_accepts_edges(channel):
                                self.pulses.add_counter_edges(channel,count,source=PulseOutputs.COUNTER_LENS_PROFILE)
                    self.position[axis] += p['sign'] * edges
                    self._position_changed(axis)
                    p['delivered'] = total
                    changed = True
                if now >= p['due']:
                    del self.pending[axis]
                    self.completed[axis] += 1
                    # The part drives the body-wired CPU0 source even when masked;
                    # the interrupt controller owns pending/ACK/enable semantics.
                    board.queue_irq(self.irq_cpu, p['line'])
                    board.record('Lens finite motion complete', part=type(self).__name__, axis=axis,
                        position=self.position[axis], line=p['line'])
                    self._finished(axis, p['due'])
                    changed = True
                else:
                    break
        return changed

    def _finished(self, axis, tick):
        pass

    def snapshot(self):
        return dict(name=type(self).__name__, registers=dict(self.registers),
            pending=deepcopy(self.pending), position=dict(self.position), completed=dict(self.completed),
            words=deepcopy(self.words), timing=dict(ticks_per_step=self.ticks_per_step,
            settle_ticks=self.settle_ticks), irq_cpu=self.irq_cpu,
            counter_outputs=self.counter_outputs,counter_remainders=dict(self.counter_remainders),
            counter_divider=self.COUNTER_DIVIDER, home_threshold=self.HOME_THRESHOLD,
            limits='Relative unmeasured motor/encoder law; no optical calibration')


class MixedWidthLensController(FiniteLensAxes):
    """X100T packed 4/12-bit and 7/9-bit address/data words."""
    spi_contract = dict(transports=((0xe0, 2, 0),))
    COUNTER_DIVIDER = 2  # a13c38 doubles logical steps before writing the count.
    HOME_THRESHOLD = 16
    IRIS_HOME_THRESHOLD = 16
    ADDRESSES = (0x0000, 0x1000, 0x1200, 0x1400, 0x1600, 0x1800, 0x1a00,
        0x1c00, 0x1e00, 0x2000, 0x3000, 0x4000, 0x5000, 0x6000, 0x7000,
        0x8000, 0x9000, 0x9200, 0x9400, 0x9600, 0x9800, 0x9a00, 0x9c00,
        0x9e00, 0xa000, 0xb000, 0xc000, 0xd000, 0xd200, 0xd400, 0xe000,
        0xe400, 0xe800, 0xec00)

    def __init__(self, board, *, encoder_source=None, **parameters):
        super().__init__(board, **parameters)
        if encoder_source is not None and encoder_source.board is not board:
            raise ValueError('Mixed-width lens encoder must belong to its board')
        self.encoder = encoder_source
        self.encoder_phase = 0
        if self.encoder is not None:
            self._encoder_pins(0)
        self.queued = {'focus': [], 'iris': []}

    def _focus_sensor(self):
        super()._focus_sensor()
        if self.encoder is not None:
            phase = self.position['focus'] // 4
            sign = 1 if phase >= self.encoder_phase else -1
            for value in range(self.encoder_phase + sign, phase + sign, sign):
                self._encoder_pins(value)
                self.encoder.input_phase(value % 4)
            self.encoder_phase = phase

    def _encoder_pins(self, phase):
        # a0feb4: logical pins30/31 are GPIO1.0/1.1; one Gray transition
        # per four command units, or two units in the driver's position scale.
        word = (3, 2, 0, 1)[phase % 4]
        for pin in (0, 1):
            level = word >> pin & 1
            if self.gpio.gpio_input_pin(1, pin) != level:
                self.gpio.set_gpio_input_pin(1, pin, level, source='lens-quadrature-input')

    def _position_changed(self, axis):
        super()._position_changed(axis)
        if axis == 'iris':
            # a17c90 reads logical GPIO3f -> GPIO0.7. Logical interrupts
            # 1b/1c bind its opposite edges to source15. The vane offset is
            # an explicit relative geometry assumption, like the focus vane.
            level = int(self.position[axis] >= self.IRIS_HOME_THRESHOLD)
            if self.gpio.gpio_input_pin(0, 7) != level:
                self.gpio.set_gpio_input_pin(0, 7, level, source='mixed-width-lens-iris-vane')
                mode = self.board.interrupts.banks[self.irq_cpu].config.get(0x180, 0) >> 30 & 3
                if mode == (1 if level else 2) or mode == 3:
                    self.board.queue_irq(self.irq_cpu, 15)

    def _move(self, axis, steps, sign, line, *, period=None):
        self.tick(self.board)
        # a119bc primes the enabled focus channel with count0, then writes
        # three count/period segments before any completion. Count0 is not a
        # fourth segment: for a zero target the driver posts its own message.
        if axis == 'focus' and steps == 0:
            return
        command = dict(steps=steps, sign=sign, line=line, period=period)
        if axis in self.pending:
            if len(self.queued[axis]) >= 16:
                raise UnsupportedDevice('Mixed-width lens command queue exceeds the modeled bound')
            self.queued[axis].append(command)
        else:
            self._begin(axis, **command)

    def _finished(self, axis, tick):
        if self.queued[axis]:
            self._begin(axis, **self.queued[axis].pop(0), started=tick)

    def _stop(self, axis):
        super()._stop(axis)
        self.queued[axis].clear()

    def snapshot(self):
        return dict(super().snapshot(), queued=deepcopy(self.queued),
                    iris_home_threshold=self.IRIS_HOME_THRESHOLD)

    def transmit(self, core, word):
        if type(core) is not int or core not in (0, 1) or type(word) is not int or not 0 <= word <= 0xffff:
            raise UnsupportedDevice('Mixed-width lens requires an unsigned 16-bit shift')
        candidates = [(a, 0xfff if a in (0, 0x2000, 0x3000, 0x4000, 0x5000,
            0x6000, 0x7000, 0x8000, 0xa000, 0xb000, 0xc000) else 0x1ff)
            for a in self.ADDRESSES]
        match = next(((a, mask) for a, mask in candidates if word & ~mask == a), None)
        if match is None:
            raise UnsupportedDevice(f'Unknown mixed-width lens register word {word:#x}')
        address, mask = match
        data = word & mask
        if address in (0x2000, 0xa000):
            axis = 'focus' if address == 0x2000 else 'iris'
            if data & 0x800:
                base = 0 if axis == 'focus' else 0x8000
                period = (self.registers.get(base + 0x1000, 0) & 0xff
                    | (self.registers.get(base + 0x1200, 0) & 0xff) << 8)
                if not period:
                    raise UnsupportedDevice('Mixed-width lens motion requires a programmed step period')
                self._move(axis, data & 0x3ff, -1 if data & 0x400 else 1,
                    14 if axis == 'focus' else 17, period=period * 16)
            else:
                self._stop(axis)
        self.registers[address] = data
        self._retain(core, word)


class ThreeByteLensController(FiniteLensAxes):
    """Write bit + bank/register address, then big-endian 16-bit data."""
    spi_contract = dict(transports=((0xc0, 4, 0),))
    # The stock cold sequence first moves 16 encoder steps, then searches
    # another 20. This declared starting pose puts the vane within the search,
    # beyond the initial offset move. It is not measured mechanical geometry.
    HOME_THRESHOLD = 32
    MOTION_IRQS = {'focus':14,'iris':17}

    def __init__(self, board, **parameters):
        super().__init__(board, **parameters)
        self.frame = []

    def transmit(self, core, word):
        if type(core) is not int or core not in (0, 1) or type(word) is not int or not 0 <= word <= 0xff:
            raise UnsupportedDevice('Three-byte lens requires unsigned byte shifts')
        if not self.frame and not word & 0x80:
            raise UnsupportedDevice('Three-byte lens read transactions are not modeled')
        frame = self.frame + [word]
        if len(frame) == 3:
            address, data = frame[0] & 0x7f, frame[1] << 8 | frame[2]
            bank, register = address >> 4, address & 15
            if bank not in range(7) and address not in (0x7e, 0x7f):
                raise UnsupportedDevice(f'Unknown three-byte lens bank {bank}')
            if bank in (0, 1) and register == 15 and not data & 2:
                self._stop('focus' if bank == 0 else 'iris')
            elif bank in (0, 1) and register == 15 and data & 8:
                base = bank << 4
                quantity = self.registers.get(base + 1, 0) & 0x3ff
                quantity |= (self.registers.get(base + 2, 0) & 0x3ff) << 10
                if quantity & 31:
                    raise UnsupportedDevice('Three-byte lens step quantity is outside the declared 32:1 encoder class')
                axis='focus' if bank==0 else 'iris'
                self._move(axis, quantity // 32,
                    -1 if self.registers.get(base, 0) & 0x40 else 1, self.MOTION_IRQS[axis])
            # Driver b8e270 clears the command strobe in its shadow too.
            self.registers[address] = data & ~8 if bank in (0, 1) and register == 15 else data
            self.frame = []
        else:
            self.frame = frame
        self._retain(core, word)

    def snapshot(self):
        return dict(super().snapshot(), frame=list(self.frame))
