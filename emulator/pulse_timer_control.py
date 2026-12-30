"""FFFA9 register-programmed one-shot clocks, sharing physical counter ports.

The register interface supplies channel, divider and period. IRQs come from
SoC wiring (20 + even channel, CPU0 by default). Interrupt masks belong to
the interrupt controller; they neither stop a clock nor move its wired output.
No generic5/40 software request is inspected.
Clock/divider timing remains an explicit approximation, shared with EXR timers.
"""
from copy import deepcopy
from .hardware import UnsupportedDevice

PROFILE='register-pulse-timer-divider-clock-unmeasured'


class PulseTimerControl:
    BASE=0xfffa9000
    native_dependencies=frozenset()
    def __init__(self,board,*,profile,pulse_source,irq_cpu=0):
        if profile!=PROFILE or pulse_source.board is not board:
            raise ValueError('Timer controller requires its explicit same-board counter peer')
        if type(irq_cpu) is not int or irq_cpu not in (0,1):
            raise ValueError('Timer output requires a physical interrupt-controller bank')
        self.board,self.profile,self.pulses=board,profile,pulse_source
        self.irq_cpu=irq_cpu
        self.pending={};self.completed=0
    def contains(self,address,size):return self.pulses.contains(address,size)
    def mmio_ranges(self):return self.pulses.mmio_ranges()
    def _timer_channel(self,address):
        offset=address-self.pulses.CHANNEL_BASE
        channel=offset//0x100
        return channel if 0<=channel<self.pulses.CHANNEL_COUNT and channel%2==0 else None
    def _is_timer(self,channel):
        return channel is not None and self.pulses.registers.get(self.pulses.CHANNEL_BASE+channel*0x100,0) in range(0xc000,0xc004)
    def read(self,cpu,address,size):
        channel=self._timer_channel(address)
        if size!=4 or address&3:raise UnsupportedDevice('Pulse timer requires word accesses')
        if self._is_timer(channel):return self.pulses.registers.get(address,0)
        return self.pulses.read(cpu,address,size)
    def write(self,cpu,address,size,value):
        if size!=4 or address&3 or type(value) is not int or not 0<=value<2**32:
            raise UnsupportedDevice('Pulse timer requires unsigned aligned word accesses')
        if address==self.BASE:
            mask,levels=value>>16,value&65535
            if mask&~0xfff or levels&~mask:raise UnsupportedDevice('Unknown pulse enable mask')
            timer_mask=sum(1<<channel for channel in range(0,12,2) if self._is_timer(channel)) & mask
            # Decode every timer before applying any enable side effects.
            new={}
            for channel in range(0,12,2):
                bit=1<<channel
                if not timer_mask&bit or not levels&bit or self.pulses.enabled&bit:continue
                base=self.pulses.CHANNEL_BASE+channel*0x100
                r=self.pulses.registers
                period=r.get(base+8,0)
                if not 0<period<=65535 or r.get(base+0xc)!=period-1 or r.get(base+0x10)!=0 or r.get(base+4)!=0:
                    raise UnsupportedDevice('Timer enabled without a complete period/reload configuration')
                interval=period*(1,8,32,128)[r[base]&3]
                new[channel]=dict(due=self.board.virtual_ticks+interval,period_ticks=interval)
            rest=mask&~timer_mask
            if rest:self.pulses.write(cpu,address,size,rest<<16 | levels&rest)
            self.pulses.enabled=(self.pulses.enabled&~timer_mask)|(levels&timer_mask)
            for channel in tuple(self.pending):
                if timer_mask&(1<<channel) and not levels&(1<<channel):del self.pending[channel]
            self.pending.update(new)
            return
        channel=self._timer_channel(address)
        base=self.pulses.CHANNEL_BASE+(channel or 0)*0x100
        offset=address-base
        if channel is not None and (offset==0 and value in range(0xc000,0xc004) or self._is_timer(channel)):
            if offset not in self.pulses.CHANNEL_OFFSETS or offset and value>65535:
                raise UnsupportedDevice('Unknown pulse timer configuration field')
            if channel in self.pending:raise UnsupportedDevice('Timer reconfigured before disable')
            if offset==0 and value not in range(0xc000,0xc004):
                return self.pulses.write(cpu,address,size,value)
            self.pulses.registers[address]=value
            return
        self.pulses.write(cpu,address,size,value)
    def next_event_tick(self,now):return min((p['due'] for p in self.pending.values()),default=None)
    def tick(self,board):
        changed=False
        for channel,p in list(self.pending.items()):
            if board.virtual_ticks<p['due']:continue
            line=20+channel
            del self.pending[channel];self.completed+=1
            board.queue_irq(self.irq_cpu,line);changed=True
        return changed
    def snapshot(self):return dict(profile=self.profile,irq_cpu=self.irq_cpu,
        pending=deepcopy(self.pending),completed=self.completed)
