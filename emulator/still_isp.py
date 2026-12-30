"""Register-driven still ISP pixel transport.

Firmware uploads source/output geometry via FFF400xx. A concrete renderer
selected by the board graph consumes retained calibration banks. No software
request, allocation table, callback, caller register or instruction is read.
"""
from abc import ABC, abstractmethod
from copy import deepcopy
from . import image_dma
from .hardware import UnsupportedDevice
from .virtual_source import ram_span

PROFILE='register-still-isp-pixel-dma-declared-timing'


class StillISPControl(ABC):
    BASE,IRQ=0xfff40000,61
    native_dependencies=frozenset()
    def __init__(self,board,*,profile,completion_ticks=1000):
        if profile!=PROFILE or type(completion_ticks) is not int or not 0<completion_ticks<2**32:
            raise ValueError('Still ISP requires its explicit approximation and positive timing')
        self.board,self.profile,self.completion_ticks=board,profile,completion_ticks
        self.registers={a:0 for a in (*range(self.BASE,self.BASE+0x100,4),
            *range(self.BASE+0x1000,self.BASE+0x6100,4),
            0xfff30000,*range(0xfff300b4,0xfff300fc,4),*range(0xfff31400,0xfff34c00,4),
            *range(0xfff38000,0xfff38060,4))}
        self.registers[self.BASE]=0x10001
        self.pending=None;self.completed=0;self.last=None
    def contains(self,address,size):return address in self.registers
    def _address(self,cpu,address,size):
        if cpu not in (0,1) or size!=4 or address not in self.registers:
            raise UnsupportedDevice('Still ISP requires a modeled word register')
    def read(self,cpu,address,size):
        self._address(cpu,address,size);return self.registers[address]
    def write(self,cpu,address,size,value):
        self._address(cpu,address,size)
        if type(value) is not int or not 0<=value<2**32:raise UnsupportedDevice('Still ISP requires unsigned words')
        o=address-self.BASE
        if o==0x84:self.registers[address]&=~value;return
        if self.pending is not None:raise UnsupportedDevice('Still ISP reconfiguration during DMA')
        if o==0:
            # Idle control bits self-assert when no work is outstanding.
            self.registers[address]=value|0x10001;return
        if o==4:
            if value!=1:raise UnsupportedDevice('Unknown still ISP start')
            self._start(cpu)
        self.registers[address]=value
    def _start(self,cpu):
        r=lambda o:self.registers[self.BASE+o]
        packing=bool(r(8)&0x100)
        sw,sh=(r(0x64)>>16)+1,(r(0x64)&65535)+1
        dw,dh=r(0x38)>>16,r(0x38)&65535
        sp=r(0x44)*(3 if packing else 2)//(2 if packing else 1)
        dp=2*r(0x48)
        capacity=dp*dh
        ram_span(r(0x50),sp*sh);ram_span(r(0x58),capacity)
        source=bytes(self.board.read_memory(r(0x50),sp*sh,cpu_id=cpu))
        rendered=self._render_rows(source,source_address=r(0x50),width=sw,height=sh,
            stride_bytes=sp,packed=packing,destination_address=r(0x58),output_width=dw,output_height=dh,
            output_stride_bytes=dp,output_capacity=capacity)
        dma=image_dma.prepare(self.board,rows=rendered['rows'],line=self.IRQ,delay=self.completion_ticks)
        self.pending=dict(due=dma['due_tick'],dma=dma,source=r(0x50),destination=r(0x58),
            source_size=[sw,sh],output_size=[dw,dh])
    @abstractmethod
    def _render_rows(self,source,**geometry):
        """Render addressed pixels using the implementation selected by the board graph."""
    def next_event_tick(self,now):return None if self.pending is None else self.pending['due']
    def tick(self,board):
        p=self.pending
        if p is None or board.virtual_ticks<p['due']:return False
        def publish():
            self.registers[self.BASE+0x84]|=1;self.completed+=1
            self.last={k:deepcopy(v) for k,v in p.items() if k!='dma'}
        image_dma.complete(board,p['dma'],publish);self.pending=None;return True
    def snapshot(self):return dict(profile=self.profile,completed=self.completed,last=deepcopy(self.last),
        pending=None if self.pending is None else {k:deepcopy(v) for k,v in self.pending.items() if k!='dma'})
