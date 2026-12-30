"""Pulse input setup and delivered zoom-pin level, sharing the EXR II pulse bank.

The selected graph retains its input configuration and receives the zoom pin
level from the declared lens part. Period measurement and interrupt behavior
are not modeled.
"""
from .hardware import UnsupportedDevice


class PulseInputCapture:
    native_dependencies = frozenset()

    def __init__(self, board, *, pulse_source, channel=1):
        if pulse_source.board is not board or type(channel) is not int or channel != 1:
            raise ValueError('Period capture currently admits only channel1 wiring')
        self.board,self.pulses=board,pulse_source
        self.channel=channel
        self.base=0xfffa9100+channel*0x100
        self.registers={}
        self.enabled=False
        self.level=0

    def contains(self,address,size):
        return size==4 and not address&3 and (address in (0xfffa9000,0xfffa9010)
            or self.base<=address<=self.base+0x10)

    def mmio_ranges(self):
        return ((0xfffa9000,0xfffa9001),(0xfffa9010,0xfffa9011),(self.base,self.base+0x11))

    def next_event_tick(self,now):
        return None

    def tick(self,board):
        return False

    def read(self,core,address,size):
        if not self.contains(address,size):raise UnsupportedDevice('Unknown pulse period-capture read')
        if address==0xfffa9000:return self.pulses.enabled
        if address==0xfffa9010:
            return self.pulses.registers.get(address,0)&~0xf0 | self.registers.get(address,0)&0xf0
        return self.registers.get(address,0)

    def write(self,core,address,size,value):
        if not self.contains(address,size) or type(value) is not int or not 0<=value<=0xffffffff:
            raise UnsupportedDevice('Pulse capture requires aligned unsigned word writes')
        if address==0xfffa9000:
            mask,levels=value>>16,value&0xffff
            if levels&~mask or mask&~0xfff:raise UnsupportedDevice('Unknown pulse enable mask')
            bit=1<<self.channel
            if mask&levels&bit and not self.enabled:
                if (tuple(self.registers.get(self.base+o)for o in (0,8,12,16))!=(0x438b,0,0,0)
                        or self.registers.get(self.base+4,0)!=0
                        or self.registers.get(0xfffa9010,0)&0xf0!=0x10):
                    raise UnsupportedDevice('Incomplete pulse input arm')
            other=mask&~bit
            if other:self.pulses.write(core,address,size,other<<16|levels&other)
            if mask&bit:
                if levels&bit and not self.enabled:
                    self.anchor=self.board.virtual_ticks;self.last_edge=None
                self.enabled=bool(levels&bit)
                self.pulses.enabled=self.pulses.enabled&~bit|levels&bit
            return
        if address==0xfffa9010:
            if value&0xf0 not in (0,0x10):raise UnsupportedDevice('Unknown capture input route')
            if self.enabled and value&0xf0!=0x10:raise UnsupportedDevice('Changing an armed capture route')
            self.pulses.write(core,address,size,value&~0xf0)
        elif address==self.base:
            if value!=0x438b:raise UnsupportedDevice('Unknown pulse input mode')
        elif address==self.base+4 and value!=0:
            raise UnsupportedDevice('Unknown capture clock/polarity configuration')
        elif value>0xffff:raise UnsupportedDevice('Capture register exceeds 16 bits')
        if self.enabled and address!=0xfffa9010 and self.registers.get(address,0)!=value:
            raise UnsupportedDevice('Changing an armed capture configuration')
        self.registers[address]=value

    def input_level(self,level):
        if type(level) is not int or level not in (0,1):raise UnsupportedDevice('Pulse input requires a binary level')
        self.level=level

    def snapshot(self):
        return dict(name=type(self).__name__,channel=self.channel,enabled=self.enabled,
            registers=dict(self.registers),level=self.level,
            limits='The declared zoom pin level is delivered; period values and capture interrupts are unsupported')
