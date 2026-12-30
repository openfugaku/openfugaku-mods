"""EXR II channel-8 memory-input JPEG device driven exclusively by MMIO.

Pixels/headers follow the measured Fine packed422/q1..3 class. Completion/reset delays are declared virtual
ticks, not measured silicon timing. Firmware routines, private descriptors and
callback identities are outside this model. Warp-stream input is unsupported.
"""
from copy import deepcopy

from . import image_dma
from .film_jpeg import encode_packed
from .hardware import UnsupportedDevice

PROFILE = 'measured-exr2-jpeg-memory-packed422-q1-3-declared-timing'
# The stock X70 saves a 9600x2160 panorama JPEG, so that row's pixel area and
# its packed Y0 Y1 Cb Cr bytes are the camera-proven input class.
MAX_PIXELS = 9600 * 2160
MAX_INPUT_BYTES = MAX_PIXELS * 2
# A bounded DMA span, not an encoder class claim.
MAX_BYTES = 64 * 1024 * 1024


def _span(address, size):
    if type(address) is not int or address & 7 or not 0 < address < 0x60000000:
        raise UnsupportedDevice('JPEG DMA requires an aligned DRAM address')
    physical = address - 0x40000000 if address >= 0x40000000 else address
    if not 0 < size <= MAX_BYTES or physical + size > 0x20000000:
        raise UnsupportedDevice('JPEG DMA span exceeds bounded DRAM')
    return physical


class JPEGEncodeControl:
    BASE = 0xfff62000
    IRQ = 77
    OFFSETS = (0,0x24,0x28,0x40,0x44,0x48,0x4c,0x50,0x80,0x84,0x8c,0x94,
               0x100,0x10c,0x110,0x118,0x11c,0x120,0x124,0x128)
    native_dependencies = frozenset()

    def __init__(self, board, *, profile, completion_ticks, reset_ticks=2):
        if profile != PROFILE or any(type(t) is not int or not 0 < t < 2**64
                                     for t in (completion_ticks, reset_ticks)):
            raise ValueError('JPEG requires its measured input class and explicit bounded timing')
        self.board, self.profile = board, profile
        self.completion_ticks, self.reset_ticks = completion_ticks, reset_ticks
        self.registers = dict.fromkeys(self.OFFSETS, 0)
        self.qtable_fifo = b''
        self.tables_ready = False
        self.pending = None
        self.completed = self.resets = 0
        self.last = None

    def contains(self, address, size):
        return any(self.BASE+offset <= address < self.BASE+offset+4 for offset in self.OFFSETS)

    def _offset(self, core, address, size):
        offset = address-self.BASE
        if type(core) is not int or core not in (0,1) or size != 4 or offset not in self.registers:
            raise UnsupportedDevice('JPEG requires aligned CPU word accesses')
        return offset

    def read(self, core, address, size):
        offset = self._offset(core,address,size)
        if offset not in (0,0x24,0x94):
            raise UnsupportedDevice('JPEG register read is not modeled')
        return self.registers[offset]

    def _delay(self, kind):
        now = self.board.virtual_ticks
        if not 0 <= now < 2**64-self.reset_ticks:
            raise UnsupportedDevice('JPEG reset clock overflows')
        self.pending = dict(kind=kind,due_tick=now+self.reset_ticks)

    def write(self, core, address, size, value):
        offset = self._offset(core,address,size)
        if type(value) is not int or not 0 <= value < 2**32:
            raise UnsupportedDevice('JPEG register requires an unsigned word')
        if self.pending is not None:
            raise UnsupportedDevice('JPEG busy reconfiguration/abort is not modeled')
        if offset == 0x24:
            if value & ~0x10030:
                raise UnsupportedDevice('JPEG status ACK contains unknown bits')
            self.registers[offset] &= ~value
            return
        if offset == 0x118:
            if value != 1:raise UnsupportedDevice('JPEG idle request is not modeled')
            self._delay('idle')
        elif offset == 0:
            if value == 0x100:
                self._delay('reset')
            elif value == 5:
                self._start(core)
            elif value != 4:
                raise UnsupportedDevice('JPEG control mode is not modeled')
        elif offset == 0x84:
            if value == 0x100:
                self.qtable_fifo=b'';self.tables_ready=False
            elif value == 1 and len(self.qtable_fifo)==128:
                self.tables_ready=True
            else:
                raise UnsupportedDevice('JPEG quantization FIFO selection is incomplete or unsupported')
        elif offset == 0x8c:
            if self.tables_ready or self.registers[0x84]!=0x100 or len(self.qtable_fifo)>=128:
                raise UnsupportedDevice('JPEG quantization FIFO write outside a bounded upload')
            self.qtable_fifo += value.to_bytes(4,'big')
        elif offset == 0x94:
            raise UnsupportedDevice('JPEG output count is read-only')
        self.registers[offset]=value

    def _start(self, core):
        r=self.registers
        width,height=r[0x44]&0xffff,r[0x44]>>16
        self._configuration(width,height)
        source,destination=r[0x100],r[0x10c]
        count,capacity=width*height*2,r[0x110]
        self._validate_allocations(source,destination,count,capacity)
        route=image_dma.irq_route(self.board,self.IRQ,drained=True)
        now=self.board.virtual_ticks
        if not 0 <= now < 2**64-self.completion_ticks:
            raise UnsupportedDevice('JPEG completion clock overflows')
        pixels,input_details=self._input(core,source,count,width,height)
        stream=self._encode(pixels,width,height,capacity)
        # Hardware reserves the first two bytes. The firmware supplies SOI
        # and metadata separately. Preserve those bytes and count them.
        produced=len(stream)+2
        if produced > capacity:
            raise UnsupportedDevice('JPEG output overflow behavior has not been measured')
        action=dict(kind='encode',due_tick=now+self.completion_ticks,
            source=source,source_bytes=count,source_cpu=core,
            destination=destination,capacity=capacity,produced=produced,route=route,**input_details)
        action['dma']=image_dma.prepare(self.board,rows=((destination+2,stream),),
            line=self.IRQ,delay=self.completion_ticks)
        self.pending=action

    def _configuration(self,width,height):
        r=self.registers
        if (r[0]!=4 or not self.tables_ready or r[0x28]!=0xfd0000 or r[0x40]!=1
                or r[0x80]!=4 or any(r[o] for o in (0x48,0x4c,0x50,0x11c,0x120,0x124,0x128))
                or width < 16 or width % 16 or height < 8 or height % 8
                or width*height>MAX_PIXELS):
            raise UnsupportedDevice('JPEG start exceeds the measured memory-input register class')

    def _validate_allocations(self,source,destination,count,capacity):
        src,dst=_span(source,count),_span(destination,capacity)
        if capacity<8 or src<dst+capacity and dst<src+count:
            raise UnsupportedDevice('JPEG source and destination allocations overlap or are unbounded')
        if count>MAX_INPUT_BYTES:
            raise UnsupportedDevice('JPEG input exceeds the stock 9600x2160 panorama class')
        if count+capacity>MAX_BYTES:
            raise UnsupportedDevice('JPEG source and destination exceed the measured memory-input class')

    def _input(self,core,source,count,width,height):
        return bytes(self.board.read_memory(source,count,cpu_id=core)),{}

    def _encode(self,pixels,width,height,capacity):
        return encode_packed(pixels,width=width,height=height,qtable_fifo=self.qtable_fifo)

    def _published(self,p):
        pass

    def next_event_tick(self, now):
        return None if self.pending is None else self.pending['due_tick']

    def tick(self, board):
        if board is not self.board:raise UnsupportedDevice('JPEG timer has a foreign board')
        p=self.pending
        if p is None or board.virtual_ticks<p['due_tick']:return False
        if p['kind']=='idle':
            self.registers[0x24]|=0x10000
        elif p['kind']=='reset':
            self.registers=dict.fromkeys(self.OFFSETS,0)
            self.qtable_fifo=b'';self.tables_ready=False;self.resets+=1
        elif p['kind']=='encode':
            if image_dma.irq_route(board,self.IRQ,drained=True)!=p['route']:
                raise UnsupportedDevice('JPEG IRQ route changed during encoding')
            def publish():
                self.registers[0]&=~1
                self.registers[0x24]|=0x10
                self.registers[0x94]=p['produced']
                self.completed+=1
                self.last={k:deepcopy(v) for k,v in p.items() if k!='dma'}
                self._published(p)
            image_dma.complete(board,p['dma'],publish)
        else:
            raise UnsupportedDevice('JPEG pending action is unknown')
        self.pending=None
        return True

    def snapshot(self):
        return dict(device=type(self).__name__,profile=self.profile,registers=dict(self.registers),
            tables_ready=self.tables_ready,quantization_bytes=len(self.qtable_fifo),completed=self.completed,
            resets=self.resets,last=deepcopy(self.last),pending=None if self.pending is None else {
                k:deepcopy(v) for k,v in self.pending.items() if k!='dma'},
            limits=__doc__)
