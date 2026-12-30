"""Register-driven EXR image-warp DMA and physical JPEG stream connection.

The bus protocol comes from stock driver stores. Sampling is an explicit
nearest-endpoint approximation; no firmware descriptors, callbacks or CPU
registers are inspected. Pixels are sampled at START, including row padding.
"""
from copy import deepcopy

import numpy as np

from . import image_dma
from .hardware import UnsupportedDevice
from .virtual_source import ram_span

PROFILE = 'register-image-warp-nearest-packed422-unmeasured'
MAX_BYTES = 64*1024*1024


class ImageWarpControl:
    BASE, IRQ = 0xfff65000, 74
    OFFSETS = (0,4,*range(0x10,0xdc,4),0x140,0x144,0x148)
    native_dependencies = frozenset()

    def __init__(self, board, *, profile, completion_ticks=1000, stop_ticks=16):
        if profile != PROFILE or any(type(x) is not int or not 0<x<2**32 for x in (completion_ticks,stop_ticks)):
            raise ValueError('Image warp requires explicit approximation and positive timing')
        self.board,self.profile=board,profile
        self.completion_ticks,self.stop_ticks=completion_ticks,stop_ticks
        self.registers=dict.fromkeys(self.OFFSETS,0)
        self.registers[0]=0x10000
        self.pending=self.stream=None
        self.stream_serial=0
        self.completed=0
        self.last=None
        self.operations=[]

    def contains(self,address,size):
        return self.BASE<=address<self.BASE+0x14c

    def _offset(self,cpu,address,size):
        offset=address-self.BASE
        if cpu not in (0,1) or size!=4 or offset not in self.registers:
            raise UnsupportedDevice('Image warp requires a modeled aligned word')
        return offset

    def read(self,cpu,address,size):
        return self.registers[self._offset(cpu,address,size)]

    def write(self,cpu,address,size,value):
        o=self._offset(cpu,address,size)
        if type(value) is not int or not 0<=value<2**32:
            raise UnsupportedDevice('Image warp requires an unsigned word')
        if o==0x144:
            if value&~0x3f:raise UnsupportedDevice('Unknown image-warp status acknowledgment')
            self.registers[o]&=~value
            return
        if self.pending is not None:
            raise UnsupportedDevice('Image warp reconfiguration during a pending operation')
        if o==0:
            if value==0:
                self.stream=None
                self.pending=dict(kind='stop',due=self.board.virtual_ticks+self.stop_ticks)
            elif value in (1,0x10001):
                if self.stream is not None:raise UnsupportedDevice('Image warp stream is already outstanding')
                self._start(cpu)
            else:raise UnsupportedDevice('Unknown image warp control bits')
        self.registers[o]=value

    def _pixels(self,cpu):
        r=self.registers
        sw,sh=r[0x18]&65535,r[0x18]>>16
        dw,dh=r[0x28]&65535,r[0x28]>>16
        # Endpoint dimensions describe active rows; the destination size may
        # include additional padded rows. Mode1/2 decimate by 2/4 first.
        ew,eh=(r[0x54]&65535)+1,(r[0x54]>>16)+1
        sx,sy=r[0x50]&65535,r[0x50]>>16
        mode=r[0x34]
        sp,dp=2*r[0x14],2*r[0x20]
        if (mode not in (0,1,2) or any(r[o] for o in (0x24,0x30,0x48))
                or r[0x40]!=4096 or r[0x44]!=4096 or r[0x4c]!=0x10001
                or min(sw,sh,dw,dh,ew,eh)<1 or sw&1 or dw&1 or ew&1
                or ew>dw or eh>dh or sp<sw*2 or dp<dw*2 or sp%4
                or sx>=sw or sy>=sh or max(sp*sh,dp*dh)>MAX_BYTES):
            raise UnsupportedDevice('Image warp exceeds the declared packed422 endpoint class')
        ram_span(r[0x10],sp*sh)
        source=bytes(self.board.read_memory(r[0x10],sp*sh,cpu_id=cpu))
        pairs=np.frombuffer(source,np.uint8).reshape(sh,sp//4,4)
        yy=pairs[:,:sw//2,:2].reshape(sh,sw)
        step=1<<mode
        xs=(np.arange(ew)*max(sx//step,0)//max(ew-1,1))*step
        ys=(np.arange(eh)*max(sy//step,0)//max(eh-1,1))*step
        output=np.empty((eh,ew//2,4),np.uint8)
        luma=yy[ys[:,None],xs[None,:]]
        output[:,:,:2]=luma.reshape(eh,ew//2,2)
        for channel in (2,3):
            output[:,:,channel]=pairs[ys[:,None],xs[None,::2]//2,channel]
        geometry=dict(source=r[0x10],source_width=sw,source_height=sh,source_pitch=sp,
            width=ew,height=eh,pitch=dp,destination=r[0x1c],mode=mode)
        return output.tobytes(),geometry,source,xs,ys

    def _start(self,cpu):
        if self.registers[0x148]!=0x21 or self.registers[4] not in (0,0x40):
            raise UnsupportedDevice('Image warp requires the modeled DMA/stream enables')
        pixels,g,source,xs,ys=self._pixels(cpu)
        if self.registers[4]==0x40:
            self.stream_serial+=1
            self.stream=dict(pixels=pixels,geometry=g,started_tick=self.board.virtual_ticks,
                claimed=False,serial=self.stream_serial)
            return
        row_bytes=g['width']*2
        low,high=ram_span(g['destination'],g['pitch']*g['height'])
        source_start,source_end=ram_span(g['source'],g['source_pitch']*g['source_height'])
        if low<source_end and source_start<high:
            raise UnsupportedDevice('Image warp DMA allocations overlap')
        dma=image_dma.prepare(self.board,rows=tuple((g['destination']+y*g['pitch'],
            pixels[y*row_bytes:(y+1)*row_bytes]) for y in range(g['height'])),line=self.IRQ,delay=self.completion_ticks)
        self.pending=dict(kind='dma',due=dma['due_tick'],dma=dma,geometry=g)

    def claim_stream(self,*,width,height):
        stream=self.stream
        if stream is None or stream['claimed'] or (width,height)!=(stream['geometry']['width'],stream['geometry']['height']):
            raise UnsupportedDevice('JPEG has no matching started image-warp stream')
        stream['claimed']=True
        return stream['pixels'],stream['serial']

    def finish_stream(self,serial):
        if self.stream is None or not self.stream['claimed'] or self.stream['serial']!=serial:
            raise UnsupportedDevice('JPEG completed a different image-warp stream')
        self.last=dict(kind='stream',geometry=deepcopy(self.stream['geometry']),
            started_tick=self.stream['started_tick'],completed_tick=self.board.virtual_ticks)
        self.operations.append(deepcopy(self.last))
        del self.operations[:-32]
        self.stream=None
        self.registers[0]=0x10000
        self.completed+=1

    def next_event_tick(self,now):
        return None if self.pending is None else self.pending['due']

    def tick(self,board):
        p=self.pending
        if p is None or board.virtual_ticks<p['due']:return False
        if p['kind']=='stop':self.registers[0]=0x10000
        else:
            def publish():
                self.registers[0]=0x10000
                self.registers[0x144]|=0x20
                self.completed+=1
                self.last=dict(kind='dma',geometry=deepcopy(p['geometry']),
                    started_tick=p['dma']['started_tick'],completed_tick=board.virtual_ticks)
                self.operations.append(deepcopy(self.last))
                del self.operations[:-32]
            image_dma.complete(board,p['dma'],publish)
        self.pending=None
        return True

    def snapshot(self):
        return dict(profile=self.profile,registers=dict(self.registers),stream_serial=self.stream_serial,
            completed=self.completed,last=deepcopy(self.last),
            operations=deepcopy(self.operations),
            stream=None if self.stream is None else {k:deepcopy(v) for k,v in self.stream.items() if k!='pixels'},
            pending=None if self.pending is None else {k:deepcopy(v) for k,v in self.pending.items() if k!='dma'})
