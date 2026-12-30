"""External sensor frames into the programmed RAW channel-2 DMA destination.

A physical frame clock samples the hardware arm/format/address/row-gap words.
Sensor raster dimensions and samples are external inputs, not a firmware RAM
request. The programmed input window bounds the delivered rows/columns; the
remaining physical raster is not DMA padding. The default ramp is synthetic.
"""
from copy import deepcopy
import numpy as np

from .hardware import UnsupportedDevice
from .image_dma import irq_route
from .virtual_source import ram_span

PROFILE='register-sensor-capture-u16-frame-unmeasured'


class SensorCaptureDMA:
    native_dependencies=frozenset()
    def __init__(self,board,*,profile,input_controller,width,height,period_ticks=1_200_000,dma_ticks=1000):
        if (profile!=PROFILE or input_controller.board is not board
                or any(type(x) is not int or x<=0 for x in (width,height,period_ticks,dma_ticks))
                or width&1 or width*height>32_000_000 or input_controller.raw_stream is not None):
            raise ValueError('RAW capture requires an explicit sensor raster/clock and one channel owner')
        self.board,self.profile,self.input=board,profile,input_controller
        self.width,self.height,self.period_ticks,self.dma_ticks=width,height,period_ticks,dma_ticks
        self.next_frame=board.virtual_ticks+period_ticks
        self.pending=None;self.completed=0;self.acknowledged=0;self.last=None
        # Physical synthetic sensor input. A host may replace it with set_frame.
        row=((np.arange(width,dtype=np.uint32)*3072//width)+512).astype('<u2')
        self.frame=np.broadcast_to(row,(height,width)).tobytes()
        input_controller.raw_stream=self
    def contains(self,address,size):return False
    def set_frame(self,pixels,*,width,height):
        if (type(pixels) is not bytes or (width,height)!=(self.width,self.height)
                or len(pixels)!=width*height*2):
            raise ValueError('External RAW frame must match the selected physical sensor raster')
        self.frame=pixels
    def _frame_pixels(self):
        return self.frame
    def on_ack(self,channel,value):
        if channel==2 and value&1 and self.pending is not None and self.pending['kind']=='irq':
            self.pending=None;self.acknowledged+=1
    def _latch(self):
        r=self.input.registers
        if self.pending is not None or not r[4]&1 or not r[0x354]&0x10000000:return
        # The channel field selects transfer granularity, independently of
        # the global packed12 bit. Stock 11FF988/11FFA10/10CAEA0 select 3/4
        # while computing the same 3/2 or 2 bytes/sample row law.
        if (r[0x354]>>20&7) not in (3,4) or r[0x35c]!=1:
            raise UnsupportedDevice('RAW capture transport is outside the declared channel2 class: '+
                str({hex(offset):hex(r[offset]) for offset in (4,0x14,0x18,0x1c,0x20,0x24,0x354,0x358,0x35c,0x360)}))
        try:route=irq_route(self.board,36,drained=True)
        except UnsupportedDevice:return  # Masked hardware interrupt: no qualified transfer.
        # 9219B8/9219BC and 9219D8/9219E0 insert count13/origin14
        # and count14/origin14 respectively; 921A48..921A80 extracts them.
        # Upper origins are coordinates, not flags or count endpoints.
        # Active columns (0x24) bound the readout; the window count (0x14) may narrow it.
        width=min(r[0x24]&0x3fff,(r[0x14]&0x1fff)+1)
        height=(r[0x18]&0x3fff)+1
        x=r[0x14]>>16&0x3fff
        y=r[0x18]>>16&0x3fff
        if (r[0x14]&~0x3fff1fff or r[0x18]&~0x3fff3fff or not 0<width or width&1
                or x+width>self.width or y+height>self.height):
            raise UnsupportedDevice('RAW sensor DMA requires a bounded input window: '+str(dict(
                horizontal=hex(r[0x14]),vertical=hex(r[0x18]),width=width,height=height,
                origin=[x,y],sensor=[self.width,self.height])))
        packed=bool(r[4]&0x10000)
        frame=self._frame_pixels()
        raster=np.frombuffer(frame,dtype='<u2').reshape(self.height,self.width)[y:y+height,x:x+width]
        if packed:
            values=np.minimum(raster,4095).reshape(height,width//2,2)
            encoded=np.empty((height,width//2,3),np.uint8)
            encoded[:,:,0]=values[:,:,0]&255
            encoded[:,:,1]=(values[:,:,0]>>8)|(values[:,:,1]<<4)&255
            encoded[:,:,2]=values[:,:,1]>>4
            payload=encoded.tobytes()
        else:payload=raster.tobytes()
        row_bytes=width*(3 if packed else 4)//2
        # 11FF9B4 rounds U16 rows to 2**(format+3) samples and packed12
        # rows to four times that count (whole three-byte sample pairs).
        alignment=(4 if packed else 1) << ((r[0x354]>>20&7)+3)
        pitch=((width+alignment-1)//alignment)*alignment*(3 if packed else 4)//2+r[0x360]
        if pitch*height>64*1024*1024:raise UnsupportedDevice('RAW sensor DMA exceeds bounded DRAM')
        destination=r[0x358]
        ram_span(destination,pitch*height)
        self.pending=dict(kind='dma',due=self.board.virtual_ticks+self.dma_ticks,route=route,
            rows=tuple((destination+y*pitch,payload[y*row_bytes:(y+1)*row_bytes]) for y in range(height)),
            destination=destination,width=width,height=height,source_origin=[x,y],pitch=pitch,packed=packed,
            transfer_format=r[0x354]>>20&7)
    def next_event_tick(self,now):
        due=self.next_frame
        if self.pending is not None and self.pending['kind']=='dma':due=min(due,self.pending['due'])
        return due
    def tick(self,board):
        changed=False
        if board.virtual_ticks>=self.next_frame:
            self.next_frame+=((board.virtual_ticks-self.next_frame)//self.period_ticks+1)*self.period_ticks
            self._latch();changed=True
        p=self.pending
        if p is not None and p['kind']=='dma' and board.virtual_ticks>=p['due']:
            if irq_route(board,36,drained=True)!=p['route']:raise UnsupportedDevice('RAW sensor DMA IRQ route changed')
            for address,data in p['rows']:board.write_memory(address,data,cpu_id=p['route']['cpu'])
            self.completed+=1
            self.last={k:deepcopy(v) for k,v in p.items() if k not in ('rows','kind')}
            self.pending={k:v for k,v in p.items() if k!='rows'};self.pending['kind']='irq'
            board.queue_irq(p['route']['cpu'],36);changed=True
        return changed
    def snapshot(self):return dict(profile=self.profile,width=self.width,height=self.height,completed=self.completed,
        acknowledged=self.acknowledged,next_frame=self.next_frame,last=deepcopy(self.last),
        pending=None if self.pending is None else {k:deepcopy(v) for k,v in self.pending.items() if k!='rows'})
