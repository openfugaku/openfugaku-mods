"""Declared FFF470 scaler register and packed422 host-resampling profile.

Guest registers supply addresses, pitch, dimensions and signed16.16
transform fields; START owns physical IRQ67, status74/ACK78.
Pixel convention and bilinear filtering are declared, not measured hardware.
No callback, UI flag, metering job or guest exposure field is supplied.
"""
from copy import deepcopy
from .hardware import UnsupportedDevice
from . import image_dma

PROFILE='declared-fff470-host-bilinear-packed422-unmeasured'
BASE=0xfff47000
OFFSETS=(0,4,8,0x10,0x14,0x18,0x20,0x24,0x28,0x2c,*range(0x40,0x68,4),0x70,0x74,0x78,0x7c,0x80)

class ImageScaler:
    native_dependencies = frozenset()
    def __init__(self,board,*,profile,completion_ticks=2):
        if profile!=PROFILE:raise ValueError('Image scaler requires its explicit profile')
        if type(completion_ticks) is not int or not 1<=completion_ticks<=1<<24:raise ValueError('Scaler completion delay must be bounded positive ticks')
        self.board,self.profile=board,profile
        self.completion_ticks=completion_ticks
        self.registers=dict.fromkeys(OFFSETS,0);self.operations=[];self.pending=None
        board.record('Declared FFF470 scaler attached',profile=profile,limits=__doc__)
    def contains(self,address,size):return size==4 and address-BASE in OFFSETS
    def mmio_ranges(self):return ((BASE,BASE+0x100),)
    def read(self,core,address,size):
        if not self.contains(address,size):raise UnsupportedDevice('Scaler read outside declared register bank')
        return self.registers[address-BASE]
    def write(self,core,address,size,value):
        if not self.contains(address,size) or core!=0:raise UnsupportedDevice('Scaler requires CPU0 aligned stock register writes')
        o=address-BASE
        if o==0:
            if value!=0:raise UnsupportedDevice('Scaler reset only supports the literal stock zero')
            self.pending=None;self.registers[0x74]=0
        elif o==0x78:self.registers[0x74]&=~value
        elif o==4:
            if value&~3:raise UnsupportedDevice('Scaler start mode outside stock low two bits')
            self.registers[o]=value
            if value&1:self._start()
            return
        elif self.pending is not None:raise UnsupportedDevice('Scaler configuration changed during owned DMA')
        self.registers[o]=value
    def _start(self):
        r=self.registers
        op=dict(registers={hex(k):hex(v) for k,v in r.items()},tick=self.board.virtual_ticks)
        self.operations.append(op)
        sw,sh=r[0x18]&0x1fff,r[0x18]>>16&0x1fff
        dw,dh=r[0x28]&0x1fff,r[0x28]>>16&0x1fff
        sp,dp=r[0x14]&0x7fff,r[0x24]&0x7fff
        src,dst=r[0x10]&0x3fffffff,r[0x20]&0x3fffffff
        if (self.pending is not None or not r[0x7c]&0x1000 or r[8]>2
                or any(r[o] for o in (0x2c,0x44,0x48,0x4c,0x50,0x58,0x5c,0x70))
                or not (0<sw<=sp<=8192 and 0<dw<=dp<=8192 and 0<sh<=8192 and 0<dh<=8192)
                or any(v%8 for v in (sw,dw,sp,dp))
                or not (0<src<src+sp*sh*2<=0x20000000 and 0<dst<dst+dp*dh*2<=0x20000000)
                or not (0<r[0x40]<=0x1ffff and 0<r[0x54]<=0x1ffff)
                or len(self.operations)>4096):
            raise UnsupportedDevice('Scaler geometry/transform escapes declared packed422 law: '+str(op))
        route=self._route()
        source=bytes(self.board.read_memory(src,sp*sh*2,0))
        self.pending=dict(source=src,destination=dst,source_pitch=sp,destination_pitch=dp,
                          source_size=[sw,sh],target_size=[dw,dh],step=[r[0x40],r[0x54]],
                          route=route,due_tick=self.board.virtual_ticks+self.completion_ticks)
        self._source=source
        pixels=self._pixels(self.pending,source)
        self.pending['dma']=image_dma.prepare(self.board,
            rows=((dst+row*dp*2,pixels[row*dw*2:(row+1)*dw*2]) for row in range(dh)),
            line=67,cpu=route['cpu'],delay=self.completion_ticks)
    def _route(self):
        return image_dma.irq_route(self.board, 67, drained=True)
    def next_event_tick(self,now):return self.pending['due_tick'] if self.pending is not None else None
    @staticmethod
    def _pixels(p, source):
        import numpy as np
        sw,sh=p['source_size'];dw,dh=p['target_size'];sp=p['source_pitch'];dp=p['destination_pitch']
        raw=np.frombuffer(source,dtype=np.uint8).reshape(sh,sp//2,4)[:,:sw//2]
        y=np.stack((raw[:,:,0],raw[:,:,1]),axis=2).reshape(sh,sw)
        def sample(data,width):
            x=np.arange(width)*p['step'][0]/65536;ycoord=np.arange(dh)*p['step'][1]/65536
            x=np.clip(x,0,data.shape[1]-1);ycoord=np.clip(ycoord,0,sh-1)
            x0=x.astype(int);y0=ycoord.astype(int);x1=np.minimum(x0+1,data.shape[1]-1);y1=np.minimum(y0+1,sh-1)
            fx=x-x0;fy=ycoord-y0
            a=data[y0[:,None],x0].astype(float)*(1-fx)+data[y0[:,None],x1]*fx
            b=data[y1[:,None],x0].astype(float)*(1-fx)+data[y1[:,None],x1]*fx
            return np.rint(a*(1-fy[:,None])+b*fy[:,None]).astype(np.uint8)
        yy=sample(y,dw);out=np.empty((dh,dw//2,4),dtype=np.uint8)
        out[:,:,0]=yy[:,::2];out[:,:,1]=yy[:,1::2]
        out[:,:,2]=sample(raw[:,:,2],dw//2);out[:,:,3]=sample(raw[:,:,3],dw//2)
        pixels=out.tobytes()
        return pixels
    def tick(self,board):
        if board is not self.board:raise UnsupportedDevice('Scaler timer requires its owning board')
        p=self.pending
        if p is None or board.virtual_ticks<p['due_tick']:return
        if self._route()!=p['route']:raise UnsupportedDevice('Scaler pending IRQ owner changed')
        def publish():
            operation={k:deepcopy(v) for k,v in p.items() if k!='dma'}
            self.operations[-1].update(**operation,completed_tick=board.virtual_ticks)
            self.pending=None;self._source=None;self.registers[0x74]=1
        image_dma.complete(board, p['dma'], publish)
        board.record('Declared scaler packed422 output completed',profile=self.profile,operation=self.operations[-1],limits=__doc__)
    def snapshot(self):return dict(profile=self.profile,registers=deepcopy(self.registers),operations=deepcopy(self.operations),pending=None if self.pending is None else {k:deepcopy(v) for k,v in self.pending.items() if k!='dma'})
