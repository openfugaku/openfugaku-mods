"""Register-driven prefilter and RAW statistics/gain engines.

Sparse repair is an identity approximation by default; REPAIR_PROFILE selects
a declared same-phase median repair of the listed pixels (unmeasured, see
sparse_repair). Gain is an explicit identity approximation. Statistics use
programmed U16 ROI samples. Hardware commands, reset/ACK, result registers and
physical IRQs operate without software descriptor, callback or CPU inspection.
"""
from copy import deepcopy
import numpy as np

from .hardware import UnsupportedDevice
from .image_dma import irq_route
from .virtual_source import ram_span

PROFILE='register-raw-processing-identity-and-statistics-unmeasured'
REPAIR_PROFILE='register-raw-processing-same-phase-median-repair-and-statistics-unmeasured'
RECORD_BITS=34
RECORD_MASK=(1<<RECORD_BITS)-1
# X-Trans repeats every 6 samples in x and y: these neighbors share the
# listed pixel's color and phase.
SAME_PHASE=((-6,-6),(0,-6),(6,-6),(-6,0),(6,0),(-6,6),(0,6),(6,6))


def sparse_records(data,count):
    """Decode the unit's packed list: (x, site class, y, attribute, site flag) per record.

    Field layout from the factory lists: x bits
    0-12, class 13-15, y 17-28, attribute 30-32, flag 33; little-endian bit
    stream, 34 bits per record."""
    if type(count) is not int or not 0<count<0x40000 or len(data)<(count*RECORD_BITS+7)//8:
        raise ValueError('Sparse list requires a bounded count and its packed bytes')
    bits=int.from_bytes(bytes(data[:(count*RECORD_BITS+7)//8]),'little')
    records=[]
    for index in range(count):
        r=bits>>(index*RECORD_BITS)&RECORD_MASK
        records.append((r&0x1fff,r>>13&7,r>>17&0xfff,r>>30&7,r>>33&1))
    return records


def sparse_repair(read,records,*,pitch,rows):
    """Declared repair law: each listed U16 sample becomes the median of its
    same-phase neighbors (SAME_PHASE) inside the programmed row pitch and the
    declared sensor rows. Every value is computed from the unrepaired source.

    read(offset, size) returns source bytes at a byte offset from the
    programmed source address. Returns {byte offset: repaired value}. The real
    unit's interpolation (its 128 coefficient words and the site class) is
    unmeasured; this law only removes outliers."""
    if type(pitch) is not int or not 0<pitch<0x2000 or type(rows) is not int or not 0<rows<0x1000:
        raise ValueError('Sparse repair requires the programmed pitch and declared rows')
    patches={}
    for x,_site,y,_attribute,_flag in records:
        if not 0<=x<pitch or not 0<=y<rows:
            continue
        values=sorted(int.from_bytes(read(((y+dy)*pitch+x+dx)*2,2),'little') for dx,dy in SAME_PHASE
                      if 0<=x+dx<pitch and 0<=y+dy<rows)
        if not values:
            continue
        middle=len(values)//2
        patches[(y*pitch+x)*2]=values[middle] if len(values)&1 else (values[middle-1]+values[middle])//2
    return patches


class PrefilterControl:
    BASE,IRQ=0xfff1a000,49
    native_dependencies=frozenset()
    def __init__(self,board,*,profile,completion_ticks=1000,reset_ticks=16,rows=3296):
        if (profile not in (PROFILE,REPAIR_PROFILE) or type(rows) is not int or not 0<rows<0x1000
                or any(type(x) is not int or not 0<x<2**32 for x in (completion_ticks,reset_ticks))):
            raise ValueError('Prefilter requires its explicit approximation and positive timing')
        self.board,self.profile,self.rows=board,profile,rows
        self.repaired=0
        self.completion_ticks,self.reset_ticks=completion_ticks,reset_ticks
        self.registers=dict.fromkeys((0,4,8,0xc,0x10,0x14,0x18,0x1c,0x20,*range(0x30,0x230,4)),0)
        self.registers[0]=0x10000
        self.pending=None
        self.completed=0
    def contains(self,address,size):return self.BASE<=address<self.BASE+0x230
    def _offset(self,cpu,address,size):
        o=address-self.BASE
        if cpu not in (0,1) or size!=4 or o not in self.registers:
            raise UnsupportedDevice('Prefilter requires a modeled word register')
        return o
    def read(self,cpu,address,size):return self.registers[self._offset(cpu,address,size)]
    def write(self,cpu,address,size,value):
        o=self._offset(cpu,address,size)
        if type(value) is not int or not 0<=value<2**32:raise UnsupportedDevice('Prefilter requires an unsigned word')
        if o==0x1c:
            if value&~0x1f:raise UnsupportedDevice('Unknown prefilter ACK bits')
            self.registers[0x18]&=~value
            return
        if self.pending is not None:raise UnsupportedDevice('Prefilter reconfiguration during pending work')
        if o==0:
            if value==0:self.pending=dict(kind='reset',due=self.board.virtual_ticks+self.reset_ticks)
            elif value&7:
                if value&~0x10107 or value&7 not in (1,2,3,4) or not self.registers[8]:
                    raise UnsupportedDevice('Prefilter start exceeds the declared identity class')
                ram_span(self.registers[4],2)
                count=self.registers[0x10]
                if not 0<count<0x40000:raise UnsupportedDevice('Prefilter requires a bounded packed correction list')
                ram_span(self.registers[0xc],(count*34+7)//8)
                repair=None
                # Mode 3 is the phase-pixel class (list B): left unrepaired.
                if self.profile==REPAIR_PROFILE and value&7!=3:
                    if not value&0x100:raise UnsupportedDevice('Prefilter repair models U16 samples only')
                    repair=dict(source=self.registers[4],pitch=self.registers[8],
                        list=self.registers[0xc],count=count)
                self.pending=dict(kind='work',due=self.board.virtual_ticks+self.completion_ticks,
                    route=irq_route(self.board,self.IRQ,drained=True),repair=repair)
            elif value!=0x10100:raise UnsupportedDevice('Unknown prefilter control mode')
        elif o==0x18:raise UnsupportedDevice('Prefilter status is read-only')
        self.registers[o]=value
    def next_event_tick(self,now):return None if self.pending is None else self.pending['due']
    def tick(self,board):
        p=self.pending
        if p is None or board.virtual_ticks<p['due']:return False
        if p['kind']=='reset':self.registers[0]=0x10000
        else:
            if irq_route(board,self.IRQ,drained=True)!=p['route']:raise UnsupportedDevice('Prefilter IRQ route changed')
            if p.get('repair') is not None:self._repair(board,p['repair'])
            self.registers[0x18]|=1;self.registers[0]&=~7;self.completed+=1
            board.queue_irq(p['route']['cpu'],self.IRQ)
        self.pending=None;return True
    def _repair(self,board,job):
        size=(job['count']*RECORD_BITS+7)//8
        records=sparse_records(board.read_memory(ram_span(job['list'],size)[0],size),job['count'])
        source=ram_span(job['source'],2)[0]
        patches=sparse_repair(lambda offset,width:board.read_memory(source+offset,width),records,
            pitch=job['pitch'],rows=self.rows)
        for offset,value in sorted(patches.items()):
            board.write_memory(source+offset,value.to_bytes(2,'little'))
        self.repaired+=len(patches)
    def snapshot(self):return dict(profile=self.profile,registers=dict(self.registers),pending=deepcopy(self.pending),completed=self.completed,
        repaired=self.repaired,
        approximation=('Same-phase median sparse repair of U16 samples (unmeasured)' if self.profile==REPAIR_PROFILE
                       else 'Identity sparse repair; no private RAM reads or per-call host admission'))


class RawStatisticsControl:
    BASE,IRQ=0xfff1c000,50
    SUMS=(0x600,0x690,0x7b0,0x840,0x960,0x9f0,0xb10,0xba0,0xcc0,0xd50,0xe60,0xef0)
    COUNTS=(0x720,0x8d0,0xa80,0xc30)
    native_dependencies=frozenset()
    def __init__(self,board,*,profile,completion_ticks=1000,reset_ticks=16):
        if profile!=PROFILE or any(type(x) is not int or not 0<x<2**32 for x in (completion_ticks,reset_ticks)):
            raise ValueError('RAW statistics requires its explicit approximation and positive timing')
        self.board,self.profile=board,profile
        self.completion_ticks,self.reset_ticks=completion_ticks,reset_ticks
        self.registers=dict.fromkeys(range(0,0x1000,4),0)
        self.registers[0]=1
        self.pending=None;self.completed=0
    def contains(self,address,size):return self.BASE<=address<self.BASE+0x1000
    def _offset(self,cpu,address,size):
        o=address-self.BASE
        if cpu not in (0,1) or size!=4 or o not in self.registers:
            raise UnsupportedDevice('RAW statistics requires aligned word registers')
        return o
    def read(self,cpu,address,size):return self.registers[self._offset(cpu,address,size)]
    def write(self,cpu,address,size,value):
        o=self._offset(cpu,address,size)
        if type(value) is not int or not 0<=value<2**32:raise UnsupportedDevice('RAW statistics requires unsigned words')
        if o==0xc8:
            if value!=1:raise UnsupportedDevice('Unknown RAW statistics ACK')
            self.registers[o]=0;return
        if self.pending is not None:raise UnsupportedDevice('RAW statistics reconfiguration during a pending operation')
        if o==0:
            if value!=0:raise UnsupportedDevice('Unknown RAW statistics reset')
            self.registers[4]=0
            self.pending=dict(kind='reset',due=self.board.virtual_ticks+self.reset_ticks)
        elif o==4 and value&7 in (2,3,4,5):
            if self.registers[0xcc]!=1:raise UnsupportedDevice('RAW statistics started before its enable')
            mode=(value&7)-2
            results=self._statistics() if mode in (0,2) else {}
            self.pending=dict(kind='work',due=self.board.virtual_ticks+self.completion_ticks,
                route=irq_route(self.board,self.IRQ,drained=True),results=results,mode=mode)
        elif o>=0x600:raise UnsupportedDevice('RAW statistics result banks are read-only')
        self.registers[o]=value
    def _statistics(self):
        r=self.registers
        x0,y0=r[0x18]&0x1fff,r[0x18]>>16&0x1fff
        x1,y1=r[0x1c]&0x1fff,r[0x1c]>>16&0x1fff
        pitch=r[0x14]*2
        if not 0<=x0<=x1<r[0x14] or not y0<=y1<8192 or pitch*(y1+1)>64*1024*1024:
            raise UnsupportedDevice('RAW statistics ROI exceeds its programmed U16 raster')
        ram_span(r[8],pitch*(y1+1))
        raw=np.frombuffer(self.board.read_memory(r[8],pitch*(y1+1)),dtype='<u2').reshape(y1+1,pitch//2)
        result={}
        for cy in range(6):
            for cx in range(6):
                xa=x0+cx*(x1-x0+1)//6;xb=x0+(cx+1)*(x1-x0+1)//6
                ya=y0+cy*(y1-y0+1)//6;yb=y0+(cy+1)*(y1-y0+1)//6
                cell=raw[ya:max(ya+1,yb),xa:max(xa+1,xb)]
                count=min(cell.size,0x3fff)
                total=min(int(np.minimum(cell,4095).mean())*count,0x1ffffff)
                index=cy*6+cx
                for offset in self.SUMS:result[offset+4*index]=total
                for offset in self.COUNTS:result[offset+4*index]=count
        return result
    def next_event_tick(self,now):return None if self.pending is None else self.pending['due']
    def tick(self,board):
        p=self.pending
        if p is None or board.virtual_ticks<p['due']:return False
        if p['kind']=='reset':self.registers[0]=1
        else:
            if irq_route(board,self.IRQ,drained=True)!=p['route']:raise UnsupportedDevice('RAW statistics IRQ route changed')
            self.registers.update(p['results']);self.registers[0xc8]=1;self.completed+=1
            board.queue_irq(p['route']['cpu'],self.IRQ)
        self.pending=None;return True
    def snapshot(self):return dict(profile=self.profile,registers=dict(self.registers),pending=deepcopy(self.pending),completed=self.completed,
        approximation='U16 cell statistics shared across CFA lanes; identity correction/gain; declared timing')
