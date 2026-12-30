"""JPEG hardware protocol with a declared libjpeg numerical approximation.

Supports the physical memory input and image-warp streaming connection.
No caller addresses, software descriptors, instruction hooks or host arming.
Unlike the measured kernel, this deliberately accepts uploaded q > 3 and
DRI=0. Header layout, DCT and quantization are approximations of silicon.
"""
from .hardware import UnsupportedDevice
from .jpeg_encode import JPEGEncodeControl, PROFILE as MEASURED_PROFILE, _span
from .jpeg_codec import PACKED_422_PROFILE, encode_packed_yycbcr

PROFILE='register-jpeg-memory-or-warp-libjpeg-approximation'


class ApproximateJPEGEncodeControl(JPEGEncodeControl):
    def __init__(self,board,*,profile,stream_source,completion_ticks=1000,reset_ticks=2):
        if profile!=PROFILE or stream_source.board is not board:
            raise ValueError('Approximate JPEG requires its explicit same-board hardware stream peer')
        super().__init__(board,profile=MEASURED_PROFILE,completion_ticks=completion_ticks,reset_ticks=reset_ticks)
        self.profile,self.stream_source=profile,stream_source

    def _configuration(self,width,height):
        r=self.registers
        if (r[0]!=4 or not self.tables_ready or r[0x28]!=0xfd0000 or r[0x40]!=1
                or r[0x80] not in (0,4) or r[0x120] not in (0,2)
                or any(r[o] for o in (0x48,0x4c,0x50,0x11c,0x124,0x128))
                or width<16 or width%16 or height<8 or height%8 or width*height>32_000_000
                or not all(self.qtable_fifo)):
            raise UnsupportedDevice('JPEG exceeds the declared register input class')

    def _validate_allocations(self,source,destination,count,capacity):
        if self.registers[0x120]!=2:
            return super()._validate_allocations(source,destination,count,capacity)
        # The RAM source-address register is disconnected in stream mode.
        # A stale/zero value cannot veto a real stream from the warp block.
        _span(destination,capacity)
        if capacity<8:raise UnsupportedDevice('JPEG output allocation is too small')

    def _input(self,core,source,count,width,height):
        if self.registers[0x120]==2:
            pixels,serial=self.stream_source.claim_stream(width=width,height=height)
            return pixels,dict(stream_serial=serial)
        return super()._input(core,source,count,width,height)

    def _encode(self,pixels,width,height,capacity):
        payload=encode_packed_yycbcr(pixels,width,height,stride_bytes=width*2,
            qtable_fifo=self.qtable_fifo,output_capacity=capacity,profile=PACKED_422_PROFILE,
            restart_interval=self.registers[0x80])
        return payload[2:]

    def _validate_input(self,p):
        if 'stream_serial' not in p:return super()._validate_input(p)
        stream=self.stream_source.stream
        if stream is None or not stream['claimed'] or stream['serial']!=p['stream_serial']:
            raise UnsupportedDevice('JPEG hardware stream changed during encoding')

    def _published(self,p):
        if 'stream_serial' in p:self.stream_source.finish_stream(p['stream_serial'])
