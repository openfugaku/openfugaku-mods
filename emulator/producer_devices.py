"""Stock producer register configuration, continuous statistics, and stop behavior."""
from dataclasses import asdict

from . import producer_stream
from .hardware import UnsupportedDevice
from .image_deadlines import observed_access, observe_sources

STOP_PROFILE = 'stock-idle-stop-handshakes-unmeasured'
STOP_PROFILES = (STOP_PROFILE,)
DATA_PROFILES = tuple(producer_stream.ProducerStreamProfile)


class ProducerControl:
    @property
    def native_dependencies(self):
        if self.stream is not None and self.stream['profile'] is producer_stream.ProducerStreamProfile.XM1:
            return frozenset({'interrupt_routing'})
        return frozenset()

    @property
    def deadline_needs_mirror(self):
        return bool(self.native_dependencies)

    BASE = 0xfff18000
    GLOBAL = 0xfff28000
    STOP_CLEAR_MASK = 0x1f07333f
    GLOBAL_DESIRED_MASK = 0x0007330c
    GLOBAL_DESIRED_FIELDS = (0x0000000c,0x00000300,0x00003000,0x00070000)
    IDLE_REGISTERS = (BASE, BASE+0x880, BASE+0x884, BASE+0x890,
                      BASE+0x980, BASE+0x984, BASE+0x990)
    DESTINATIONS = tuple(range(BASE+0x500,BASE+0x524,4))
    DMA_SETUP = ((BASE+0x88c,0), (BASE+0x8f4,1),
                 (BASE+0x8a0,0x80003000), (BASE+0x8f8,0),
                 (BASE+0x8c4,2), (BASE+0x8f8,0x10000000),
                 (BASE+0x884,1))
    DMA_REGISTERS = frozenset(a for a,_ in DMA_SETUP)
    ACK_REGISTERS = frozenset((BASE+0x88c,BASE+0x8f4,BASE+0x98c,BASE+0x9f4))
    PRODUCER_SELECT_MASK = 0x33173317
    PRODUCER_DISABLED_MASK = 0x33170000
    CONFIG_MASKS = {GLOBAL+4:0x1fff1fff, GLOBAL+8:0x1fff0000,
                    GLOBAL+0xc:0x00ff007f,
                    BASE+0xc:0x333f, BASE+0x600:3, BASE+0x418:1,
                    #10CBB44's mask7F0 family: packed parameter words and
                    # two ten-entry geometry arrays.92CA08/92C94C perform
                    # real software readback conversions using15C.
                    BASE+0x100:0x1ffff1ff, BASE+0x104:0x1ffff1ff,
                    BASE+0x108:0x01ff01ff, BASE+0x15c:0x1f07073f,
                    **{0xfff18000+o:0x1fff1fff for o in range(0x10c,0x15c,4)},
                    BASE+0x200:0x1ffff1ff, BASE+0x204:0x1ffff1ff,
                    BASE+0x258:0x01ff01ff,
                    **{0xfff18000+0x208+i*8:0x3fff1fff for i in range(10)},
                    **{0xfff18000+0x20c+i*8:0x1fff1fff for i in range(10)},
                    BASE+0x300:0x1ffff1ff, BASE+0x304:0x1ffff1ff,
                    BASE+0x30c:0x01ff01ff,
                    BASE+0x400:0x3fff1fff, BASE+0x404:0x1fff1fff,
                    BASE+0x408:0x3ffff1ff, BASE+0x40c:0x1fff1fff,
                    BASE+0x410:0x3fff1fff, BASE+0x414:0x1ffff1ff,
                    BASE+0x604:0x1fff1fff, BASE+0x608:0x1fff1fff,
                    #10CA67C copies arbitrary32-bit destination words;
                    # validity/length checks belong to a future data job.
                    **{0xfff18000+o:0xffffffff for o in range(0x500,0x524,4)},
                    BASE+0x524:0x3ff,
                    #10CB618 maskD4 only; no getter-only58/5C output.
                    GLOBAL+0x1c:1,
                    GLOBAL+0x40:0x1fff1fff, GLOBAL+0x44:0x1fff1fff,
                    GLOBAL+0x48:0xfffff, GLOBAL+0x4c:0x3fff,
                    GLOBAL+0x50:0x1fff1fff, GLOBAL+0x54:0x1fff1fff,
                    GLOBAL+0x74:0x00070001,
                    GLOBAL+0x78:0x1fff1fff, GLOBAL+0x7c:0x1fff1fff,
                    GLOBAL+0x80:0x07ff07ff, GLOBAL+0x84:0x3f3f1fff,
                    **{0xfff28000+o:0x3fff3fff for o in range(0x88,0xf8,4)},
                    #933DC0 clipping-list encoding.93464C's separate
                    # unmasked1100..19FC LUT window remains unresolved.
                    **{0xfff28000+o:0x9fffdfff for o in range(0x100,0x1100,4)},
                    **{0xfff28000+o:0x3fffffff for o in range(0x1c00,0x3000,4)},
                    **{0xfff28000+o:0xfffff for o in range(0x3000,0x3400,4)}}
    #92D5F0/92DB08 and92DC54/92DD30 pack/unpack full retained
    # parameter words. These masks describe stock software construction;
    # untouched zeros are an unmeasured fixture, not ready/status values.
    PARAMETER_CONFIG_MASKS = {BASE+0x160:0x013f0fff, BASE+0x178:0x013f0fff,
        BASE+0x184:0x013f0fff, BASE+0x16c:0x00000fff,
        **{0xfff18000+o:0x0fff0fff for o in
           (0x164,0x168,0x170,0x174,0x17c,0x180,0x188,0x18c)},
        BASE+0x190:0x003f3f3f}
    #92E574 accepts mode0..5 and an unsigned halfword below400;
    #92E630 reads the same packed fields. No hardware action is inferred.
    MODE_CONFIG_MASKS = {BASE+0x308:0x7, BASE+0x310:0x3ff}
    #93464C assembles raw LE WORDs from four bytes: nine64-word
    #write-only lookup windows, with no processing or completion effect.
    RAW_LUT_CONFIG_MASKS = {0xfff28000+o:0xffffffff for o in range(0x1100,0x1a00,4)}
    #934384 Boolean and93444C's packed parameters accompany the raw LUT
    #configuration; kept outside the first fixture's legacy hash domain.
    EXTRA_GLOBAL_CONFIG_MASKS = {GLOBAL+0x60:1,GLOBAL+0x64:0x1fff1fff,
        GLOBAL+0x68:0x003f003f,GLOBAL+0x6c:0x07ff07ff,GLOBAL+0x70:0x3fff}
    #CONFIG_MASKS and_config_hash retain the original pinned b59... domain.
    #Transaction integrity covers both domains through the retained hash.
    ALL_CONFIG_MASKS = {**CONFIG_MASKS, **PARAMETER_CONFIG_MASKS, **MODE_CONFIG_MASKS,
                        **RAW_LUT_CONFIG_MASKS,**EXTRA_GLOBAL_CONFIG_MASKS}
    KNOWN_DESIRED_CONFIG = (frozenset(ALL_CONFIG_MASKS)|{GLOBAL})-frozenset((
        *DESTINATIONS,BASE+0x524))
    WRITE_ONLY_CONFIG = frozenset((*RAW_LUT_CONFIG_MASKS,*range(0xfff29c00,0xfff2b400,4)))
    READABLE = frozenset((BASE, BASE+4, BASE+8, BASE+0x880, BASE+0x884, BASE+0x890,
                          BASE+0x980, BASE+0x990, GLOBAL,
                          BASE+0x88c,BASE+0x8f4,
                          *ALL_CONFIG_MASKS)) - WRITE_ONLY_CONFIG
    WRITABLE = frozenset((BASE, BASE+4, BASE+8, BASE+0x880, BASE+0x884,
                          BASE+0x980, BASE+0x984, GLOBAL,
                          *DMA_REGISTERS,*ALL_CONFIG_MASKS))

    def __init__(self, board, stop_profile=None, stop_ticks=2, *,
                 data_profile=None, data_ticks=400000, ack_ticks=2):
        if stop_profile is not None and stop_profile not in STOP_PROFILES:
            raise ValueError('Unknown producer stop profile')
        for delay in (stop_ticks, data_ticks, ack_ticks):
            if type(delay) is not int or delay < 1:
                raise ValueError('Producer delays must be positive integers')
        stream_profile = data_profile
        if stream_profile is not None and type(stream_profile) is not producer_stream.ProducerStreamProfile:
            try:
                stream_profile = producer_stream.ProducerStreamProfile(stream_profile)
            except ValueError as error:
                raise ValueError('Unknown producer data profile') from error
        self.data_profile = None
        self.data_ticks, self.ack_ticks = data_ticks, ack_ticks
        self.stream = None
        self.board = board
        self.stop_profile, self.stop_ticks = stop_profile, stop_ticks
        self.registers = {address: 0 for address in (*self.IDLE_REGISTERS, self.GLOBAL,
            self.BASE+4, self.BASE+8, *self.DMA_REGISTERS, *self.ALL_CONFIG_MASKS)}
        self.busy = False
        self.pending_stop = None
        self._stop_register_anchor = None
        self.last_stop = None
        self.stop_requests = self.stop_acknowledgments = 0
        self.idle_channel_stops = {0: 0, 1: 0}
        self.desired_control_writes = []
        self.destination_writes = set()
        self.dma_setup_step = 0
        self.dma_arm = None
        self.producer_enable_writes = []
        self.writes = []
        self.last_rejected = None
        board.record('Producer stop/idle fixture', base=hex(self.BASE), global_control=hex(self.GLOBAL),
            stop_profile=stop_profile, stop_ticks=stop_ticks,
            evidence='933258 global clear/poll bit28;92CC5C zero-stop/idle polls;10CC06C geometry/config;10CBB44 mask7F0 parameters;10CB618/10CB5B0 maskD4 desired configuration;10CAEA0/92F584 channel0 arm',
            limits='Zero initial controls/configuration and already-idle statuses are unmeasured; retained configuration and armed-awaiting-input only, no processing/data/IRQ/metadata/pixels')
        if stream_profile is not None:
            producer_stream.enable(self, data_delay_ticks=data_ticks, profile=stream_profile)

    stream=None  # Plain state of the opt-in continuous statistics stream.

    def enable_stream(self,**options):
        return producer_stream.enable(self,**options)

    def contains(self, address, size):
        return (self.BASE <= address < self.BASE+0x1000
                or self.GLOBAL <= address < self.GLOBAL+0x4000)

    def _reject(self, operation, core, address, size, value=None,
                reason='Unsupported producer operation'):
        self.last_rejected = dict(operation=operation, cpu=core, address=hex(address), size=size,
            value=None if value is None else hex(value) if isinstance(value,int) else repr(value), reason=reason)
        self.board.record('Producer request rejected', **self.last_rejected)
        raise UnsupportedDevice(f'{reason}: {address:#x}/{size}')

    def _check(self, operation, core, address, size, value=None):
        if size == 4 and self.stream is not None:
            if (producer_stream.is_extra_word(self, address)
                    or self.BASE <= address < self.BASE + 0x1000
                    or self.GLOBAL <= address < self.GLOBAL + 0x4000):
                # The continuous stream handler validates its own camera
                # channel and global words after the shared MMIO boundary.
                return
        if size != 4 or not self._allowed(operation, address):
            self._reject(operation, core, address, size, value)

    def _allowed(self, operation, address):
        if address in (self.READABLE if operation == 'read' else self.WRITABLE):
            return True
        return self.stream is not None and address in self.ACK_REGISTERS

    def _idle(self):
        return all(self.registers[address] == 0 for address in self.IDLE_REGISTERS)

    def _awaiting_input_configuration(self):
        return (self.stream is not None
                and self.stream['profile'] is producer_stream.ProducerStreamProfile.XM1
                and self.dma_arm is not None and self.dma_setup_step == len(self.DMA_SETUP))

    def _config_valid(self, address, value):
        if type(value) is not int or not 0<=value<=0xffffffff or value & ~self.ALL_CONFIG_MASKS[address]:
            return False
        if address == self.GLOBAL+0xc:
            return (value & 7) <= 5 and ((value >> 3) & 15) <= 11
        if address == self.BASE+0x600:
            return value <= 2
        if address == self.BASE+0x308:
            return value <= 5
        if address == self.BASE+0x524:
            return bool(value&0x200) and bool(value&0x100)==bool(value&0xff)
        return True

    def _dma_route(self):
        interrupts = getattr(self.board,'interrupts',None)
        targets = [] if interrupts is None else [index for index,bank in enumerate(interrupts.banks)
            if bank.enabled&(1<<0x2e)]
        if len(targets) != 1:
            raise UnsupportedDevice('Producer arm requires one firmware-enabled IRQ2E route')
        return targets[0]

    def _dma_write(self, core, address, size, value):
        if self.dma_arm is not None:
            self._reject('write', core, address, size, value,
                reason='Armed producer acknowledgment/stop needs a functional data/quiescence contract')
        expected = self.DMA_SETUP[self.dma_setup_step]
        if (address, value) != expected:
            self._reject('write', core, address, size, value,
                reason='Unsupported producer channel0 initialization order/value')
        if self.dma_setup_step == 0 and (not self._idle()
                or self.destination_writes != set(self.DESTINATIONS)
                or not self._config_valid(self.BASE+0x524, self.registers[self.BASE+0x524])):
            self._reject('write', core, address, size, value,
                reason='Producer channel0 arm requires nine retained destinations and packed count')
        route = None
        if self.dma_setup_step >= 5:
            try:
                route = self._dma_route()
            except UnsupportedDevice as error:
                self._reject('write', core, address, size, value, reason=str(error))
        self.dma_setup_step += 1
        if self.dma_setup_step == len(self.DMA_SETUP):
            self.dma_arm = dict(channel=0, route=route, irq=hex(0x2e),
                armed_tick=self.board.virtual_ticks, state='armed-awaiting-input',
                destinations={hex(a): hex(self.registers[a]) for a in self.DESTINATIONS},
                packed_count=hex(self.registers[self.BASE+0x524]),
                initialization_ack_request='0x1 retained at FFF188F4; no hardware clear supplied',
                effects='No input/transfer/data/status transition/completion/IRQ/metadata/pixels')
            self.board.record('Producer channel0 armed awaiting input', **self.dma_arm)

    def _producer_enable_write(self, core, address, size, value):
        old = self.registers[address]
        if self.dma_arm is None:
            self._reject('write', core, address, size, value,
                reason='Producer desired DMA enable requires the complete channel0 arm')
        if address == self.BASE+4:
            valid = old == 0 and value == self.PRODUCER_SELECT_MASK
        else:
            valid = self.registers[self.BASE+4] == self.PRODUCER_SELECT_MASK and old == value == 0
        if not valid:
            self._reject('write', core, address, size, value,
                reason='Only the actual maskFF desired producer enable and retained secondary word are modeled')
        self.producer_enable_writes.append(dict(cpu=core, address=hex(address),
            old=hex(old), value=hex(value), effects='Desired enable/select fields only'))

    def _global_valid(self, value):
        return (isinstance(value,int) and not isinstance(value,bool)
            and 0 <= value <= 0xffffffff
            and not value & ~(self.GLOBAL_DESIRED_MASK|0x10000000)
            and ((value>>2)&3) <= 2 and ((value>>8)&3) <= 2)

    def desired_control(self):
        value = self.registers[self.GLOBAL]
        return dict(raw=hex(value),mode2=(value>>2)&3,mode8=(value>>8)&3,
            mode16=(value>>16)&3,configuration18=bool(value&(1<<18)),
            configuration12=bool(value&(1<<12)),configuration13=bool(value&(1<<13)),
            stop_ack28=bool(value&(1<<28)),
            effects='Stock desired unit modes retained; processing/data/completion not modeled; bit28 is only the prior declared stop fixture')

    @observed_access
    def read(self, core, address, size):
        diagnostic = producer_stream.register_snapshot_read(self, core, address, size)
        if diagnostic is not None:
            return diagnostic
        self._check('read', core, address, size)
        if self.stream is not None and producer_stream.access(self, 'read', core, address, size):
            return self.registers[address]
        value = self.registers[address]
        if address in self.ALL_CONFIG_MASKS:
            if address == self.BASE+0x524 and value == 0 and self.dma_setup_step == 0:
                return value
            if not self._config_valid(address, value):
                self._reject('read', core, address, size, reason='Unmodeled producer configuration state')
        elif address in (self.BASE+4, self.BASE+8):
            if ((address == self.BASE+4 and value not in (0, self.PRODUCER_SELECT_MASK))
                    or (address == self.BASE+8 and value != 0)):
                self._reject('read', core, address, size, reason='Unmodeled producer desired enable state')
        elif address in self.ACK_REGISTERS:
            self._reject('read', core, address, size,
                reason='Producer acknowledgment status requires a functional data job')
        elif address == self.BASE+0x884:
            if value not in (0, 1) or (value == 1 and self.dma_arm is None):
                self._reject('read', core, address, size, reason='Unmodeled producer channel0 arm state')
        elif self.dma_arm is not None and address in (self.BASE+0x890, self.BASE+0x990):
            self._reject('read', core, address, size,
                reason='Armed producer idle status requires a functional quiescence contract')
        elif address == self.GLOBAL:
            if not self._global_valid(value):
                self._reject('read', core, address, size, reason='Unmodeled producer control/status state')
        elif value != 0:
            self._reject('read', core, address, size, reason='Active producer/DMA status is unresolved')
        return value

    @observed_access
    def write(self, core, address, size, value):
        self._check('write', core, address, size, value)
        if type(value) is not int or not 0 <= value <= 0xffffffff:
            self._reject('write', core, address, size, value, reason='Producer word exceeds32 bits')
        if self.stream is not None and producer_stream.access(self, 'write', core, address, size, value):
            return
        if self.busy:
            self._reject('write', core, address, size, value,
                reason='Producer mutation during pending stop acknowledgment')
        old = self.registers[address]
        if address in self.DMA_REGISTERS and (address != self.BASE+0x884 or value != 0 or self.dma_setup_step):
            self._dma_write(core, address, size, value)
            request = None
        elif address in (self.BASE+4, self.BASE+8):
            self._producer_enable_write(core, address, size, value)
            request = None
        elif address in self.ALL_CONFIG_MASKS:
            if not self._config_valid(address, value) or not (
                    self.dma_setup_step == 0 and self._idle()
                    or self._awaiting_input_configuration()):
                self._reject('write', core, address, size, value,
                    reason='Unknown producer configuration bits/domain or DMA initialization/arm')
            request = None
            if address in self.DESTINATIONS:
                self.destination_writes.add(address)
        elif address == self.GLOBAL and value == 0:
            if self.stop_profile != STOP_PROFILE:
                self._reject('write', core, address, size, value,
                    reason='Producer stop bit28 acknowledgment is not modeled')
            if not self._global_valid(old) or old not in (0, 0x10000000) or not self._idle():
                self._reject('write', core, address, size, value,
                    reason='Only exact global zero stop with already-idle producer/DMA is modeled')
            request = dict(cpu=core, profile=self.stop_profile, old=hex(old), request=hex(value),
                requested_tick=self.board.virtual_ticks,
                due_tick=self.board.virtual_ticks+self.stop_ticks, state='waiting')
        elif address == self.GLOBAL:
            delta = old ^ value
            if (not self._global_valid(old) or not self._global_valid(value)
                    or not (self._idle() or self._awaiting_input_configuration())
                    or delta & 0x10000000
                    or not any(delta & ~field == 0 for field in self.GLOBAL_DESIRED_FIELDS)):
                self._reject('write', core, address, size, value,
                    reason='Only maskD4 single-family desired-control changes with retained stop status are modeled')
            request = None
            self.desired_control_writes.append(dict(cpu=core, old=hex(old), value=hex(value),
                desired_fields='2..3/8..9/16..18 only',
                effects='No processing, transfer, measurement, completion or IRQ follows activation flags'))
        else:
            if old != 0 or value != 0 or not self._idle() or self.dma_setup_step:
                self._reject('write', core, address, size, value,
                    reason='Only already-idle producer/DMA zero stops and bit0 clears are modeled')
            request = None
            if address in (self.BASE+0x884, self.BASE+0x984):
                self.idle_channel_stops[(address-self.BASE-0x884)//0x100] += 1
        self.registers[address] = value
        if request is not None:
            request['registers'] = dict(self.registers)
            self._stop_register_anchor = dict(self.registers)
        event = dict(cpu=core, address=hex(address), value=hex(value), old=hex(old))
        self.writes.append(event)
        self.board.record('Producer configuration retained or stop requested', **event)
        if request is not None:
            self.busy = True
            self.pending_stop = request
            self.last_stop = dict(request)
            self.stop_requests += 1
            self.board.record('Producer global stop acknowledgment requested (unmeasured)', **request,
                inference='Only exact cleared zero word then delayed bit28 set; no DMA/data/completion/IRQ')

    def _observe_guest_state(self):
        observe_sources(self)

    def tick(self, board):
        deadline = self.next_event_tick(board.virtual_ticks)
        if deadline is None or board.virtual_ticks < deadline:
            return
        observe_sources(self)
        if self.stream is not None:
            producer_stream.tick(self, board)
        request = self.pending_stop
        if request is None:
            return
        if (self.registers[self.GLOBAL] != 0 or not self._idle()
                or request.get('registers') != self.registers
                or self._stop_register_anchor != self.registers):
            self._reject('tick', None, self.GLOBAL, 4,
                reason='Producer pending stop or idle fixture changed outside its declared state before acknowledgment')
        if board.virtual_ticks < request['due_tick']:
            return
        self.registers[self.GLOBAL] = 0x10000000
        self.busy = False
        self.pending_stop = None
        self._stop_register_anchor = None
        self.stop_acknowledgments += 1
        self.last_stop = dict(request, state='acknowledged', completed_tick=board.virtual_ticks,
            acknowledged=hex(self.registers[self.GLOBAL]))
        board.record('Producer global stop acknowledged (unmeasured)', **self.last_stop,
            inference='Bit28 only; physical latency/status origin unmeasured, no producer input/data/IRQ')

    def next_event_tick(self, now):
        times = []
        if self.pending_stop is not None:
            times.append(self.pending_stop['due_tick'])
        stream_due = producer_stream.due(self) if self.stream is not None else None
        if stream_due is not None:
            times.append(stream_due)
        return min(times) if times else None

    def snapshot(self):
        stream = self.stream
        if stream is not None and type(stream.get('frame')) is producer_stream.StatisticsFrame:
            stream = dict(stream, frame=asdict(stream['frame']))
        return dict(name=type(self).__name__, base=hex(self.BASE), global_control=hex(self.GLOBAL),
            stream=stream, registers={hex(address): hex(value) for address, value in self.registers.items()},
            stop_profile=self.stop_profile, stop_ticks=self.stop_ticks, busy=self.busy,
            pending_stop=self.pending_stop, last_stop=self.last_stop,
            stop_requests=self.stop_requests, stop_acknowledgments=self.stop_acknowledgments,
            desired_control=self.desired_control(), desired_control_writes=self.desired_control_writes,
            destination_writes=[hex(a) for a in sorted(self.destination_writes)],
            dma_setup_step=self.dma_setup_step, dma_arm=self.dma_arm,
            producer_enable_writes=self.producer_enable_writes,
            idle_channel_stops=self.idle_channel_stops, writes=self.writes,
            last_rejected=self.last_rejected,
            limits=['Initial zero controls and already-idle DMA statuses are unmeasured fixtures.',
                    'Channel0 arm retains the ordered descriptor and route; no data job or completion is supplied.',
                    'Continuous stream bytes and histogram laws are declared virtual inputs, not camera sensor output.'])
