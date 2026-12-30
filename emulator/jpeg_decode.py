"""Declared channel9 JPEG-to-YYCbCr DMA and physical IRQ76 completion.

The whole compressed image must already occupy guest RAM. Pillow supplies an
explicit unmeasured pixel law; stock firmware owns files, allocation and display.
"""
import io

from .hardware import UnsupportedDevice
from . import image_dma

PROFILE = 'declared-channel9-libjpeg-yycbcr-playback-unmeasured'


def _packed_ycbcr(image, pitch, rows):
    """Pack bounded YCbCr bands; retain no full-raster NumPy intermediates."""
    import numpy as np
    width, height = image.size
    output = io.BytesIO()
    for first in range(0, rows, 16):
        last = min(rows, first + 16)
        packed = np.zeros((last-first, pitch // 2, 4), np.uint8)
        active = min(height, last) - first
        if active > 0:
            with image.crop((0, first, width, first+active)) as band:
                with band.convert('YCbCr') as converted:
                    ycc = np.asarray(converted, dtype=np.uint8)
            target = packed[:active, :width // 2]
            target[:, :, 0] = ycc[:, 0::2, 0]
            target[:, :, 1] = ycc[:, 1::2, 0]
            target[:, :, 2:] = ((ycc[:, 0::2, 1:].astype(np.uint16) + ycc[:, 1::2, 1:] + 1) // 2).astype(np.uint8)
        output.write(packed.tobytes())
    # BytesIO shares the final immutable storage; no second full output copy.
    return output.getvalue()


class JPEGDecodeControl:
    BASE = 0xfff63000
    OFFSETS = (0,4,8,0x10,0x14,0x18,0x1c,0xa0,0x100,0x104,0x108,0x10c,0x110,0x114,0x118,0x11c,0x120,0x124,0x128)
    native_dependencies = frozenset()

    def __init__(self, board, *, profile):
        if profile != PROFILE:
            raise ValueError('JPEG decode requires its explicit channel9 profile')
        self.board, self.profile = board, profile
        self.registers = dict.fromkeys(self.OFFSETS, 0)
        self.pending = None
        self.resets = self.completed = 0
        self.history = []
        self.operations = []

    def contains(self, address, size):
        return any(self.BASE + o <= address < self.BASE + o + 4 for o in self.OFFSETS)

    def _offset(self, core, address, size):
        o = address - self.BASE
        if core != 0 or size != 4 or o not in self.OFFSETS:
            raise UnsupportedDevice('JPEG decode requires CPU0 aligned WORD registers')
        return o

    def read(self, core, address, size):
        return self.registers[self._offset(core,address,size)]

    def write(self, core, address, size, value):
        o = self._offset(core,address,size)
        if type(value) is not int or not 0 <= value <= 0xffffffff:
            raise UnsupportedDevice('JPEG decode requires unsigned WORD values')
        if self.pending is not None and o not in (4, 0x10, 0x14):
            raise UnsupportedDevice('JPEG decode register write while busy')
        self.history.append((o,value));self.history=self.history[-64:]
        if o == 0x118 and value == 1:
            if self.pending is not None:raise UnsupportedDevice('JPEG decode reset while busy')
            self.pending = dict(kind='reset', due=self.board.virtual_ticks+2)
            self.registers[o]=value;self.resets+=1
        elif o == 0 and value == 0x100:
            self.pending = dict(kind='clear', due=self.board.virtual_ticks+2)
            self.registers[o]=value
        elif o in (4,0x10,0x14):self.registers[o] &= ~value
        elif o == 0 and value == 1:
            self._start()
            self.registers[o]=value
        elif o in (8,0xa0,0x100,0x104,0x10c,0x110,0x11c,0x120,0x124,0x128):self.registers[o]=value
        else:raise UnsupportedDevice('Unsupported JPEG decode register write '+hex(o)+'='+hex(value))

    def mmio_ranges(self):
        return ((self.BASE, self.BASE+0x12c),)

    def _route(self):
        return image_dma.irq_route(self.board, 76, cpu=0, drained=True)

    def _start(self):
        from PIL import Image
        r=self.registers
        src,dst=r[0x10c]&0x3fffffff,r[0x100]&0x3fffffff
        count,capacity=r[0x110],r[0x104]
        if (self.pending is not None or r[8]!=0xfd0020 or r[0xa0]>3
                or any(r[o] for o in (0x11c,0x120,0x124,0x128))
                or not 0<count<=64*1024*1024 or not 0<capacity<=64*1024*1024
                or not 0<src<src+count<=0x20000000 or not 0<dst<dst+capacity<=0x20000000):
            raise UnsupportedDevice('JPEG decode geometry escapes declared whole-image law: '+repr(r))
        encoded=bytes(self.board.read_memory(src,count,cpu_id=0))
        if not encoded.startswith(b'\xff\xd8'):
            # Channel8's memory output reserves its first two bytes. The
            # channel9 decoder also consumes that stream directly, before
            # firmware adds a file's SOI/metadata wrapper. Normalize only for
            # the host codec, never by modifying the guest input buffer.
            if len(encoded)>4 and encoded[2]==0xff and encoded[3] in (0xc4,0xdb,*range(0xe0,0xf0)):
                encoded=b'\xff\xd8'+encoded[2:]
            else:
                raise UnsupportedDevice('JPEG decode source has no supported JPEG stream header: '+encoded[:32].hex())
        try:
            image = Image.open(io.BytesIO(encoded))
        except (OSError, ValueError) as error:
            raise UnsupportedDevice('JPEG decode source is malformed') from error
        width,height=image.size
        if image.format!='JPEG' or width*height>32_000_000:
            raise UnsupportedDevice('JPEG decode dimensions outside bounded raster')
        shift=r[0xa0]
        width,height=width>>shift,height>>shift
        pitch=(width+15)&~15
        rows=(height+7)&~7
        if width < 2 or height < 1 or width%2 or pitch*rows*2>capacity:
            raise UnsupportedDevice('JPEG decode output exceeds supplied allocation')
        # A downsampled transfer leaves part of the register's capacity unused.
        # Check overlap against actual output writes, not unused capacity.
        if src<dst+pitch*rows*2 and dst<src+count:
            image.close()
            raise UnsupportedDevice('JPEG decode output overlaps its compressed source')
        try:
            if not shift and image.mode in ('RGB', 'L'):
                from fujimod._native.emulator import jpeg_decode_yycbcr
                output = jpeg_decode_yycbcr(encoded, width, height, pitch, rows)
            else:
                # The scaled law is Pillow's BOX filter after full RGB decode.
                # It is deliberately distinct from libjpeg's IDCT downscaling.
                image.load()
                if shift:
                    original = image
                    image = image.resize((width,height),Image.Resampling.BOX)
                    original.close()
                output = _packed_ycbcr(image, pitch, rows)
        except (OSError, ValueError) as error:
            raise UnsupportedDevice('JPEG decode source is malformed/truncated') from error
        finally:
            image.close()
        self.operations.append(dict(source=src,destination=dst,source_bytes=count,output_bytes=len(output),width=width,height=height,pitch=pitch*2,downsample=shift,route=self._route()))
        self.operations=self.operations[-16:]
        self.pending=dict(kind='decode',due=self.board.virtual_ticks+1000,source=src,destination=dst,
            source_bytes=count,output=output,
            width=width,height=height,route=self._route(),
            dma=image_dma.prepare(self.board, rows=((dst,output),), line=76, cpu=0, delay=1000))

    def next_event_tick(self, now):
        return None if self.pending is None else self.pending['due']

    def tick(self, board):
        if self.pending is None or board.virtual_ticks < self.pending['due']:return
        if self.pending['kind']=='reset':self.registers[4]|=0x10000;self.registers[0x118]=0
        elif self.pending['kind']=='clear':self.registers[0]=0
        elif self.pending['kind']=='decode':
            p=self.pending
            image_dma.validate(board,p['dma'])
            def publish():
                self.registers[0x108]=p['source_bytes']
                self.registers[4]|=0x10
                self.completed+=1
                self.operations[-1]['completed_tick'] = board.virtual_ticks
            image_dma.complete(board,p['dma'],publish)
        self.pending=None

    def snapshot(self):
        return dict(name=type(self).__name__,profile=self.profile,registers=dict(self.registers),pending=None if self.pending is None else {k:v for k,v in self.pending.items() if k not in ('output','dma')},resets=self.resets,completed=self.completed,history=list(self.history),operations=list(self.operations))
