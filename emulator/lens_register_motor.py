"""SPI lens motor behavior from register writes and physical clock edges.

Bank0/1 registerF bit9 is the motion strobe; quantity is registers1/2.
Motion timing, q/32 encoder units and a zero relative optical origin are
explicit approximations. No firmware mode, request, callback or pose is read.
The separate startup homing fixture remains responsible for its bus prefix.
"""
from copy import deepcopy
from .hardware import UnsupportedDevice
from .irq_wiring import source_route
from .pulse_devices import PulseOutputs

PROFILE='wire-lens-relative-motor-constant-rate-unmeasured'


class LensRegisterMotor:
    native_dependencies=frozenset()
    def __init__(self,board,*,profile,pulse_source,ticks_per_pulse=1000,settle_ticks=400000):
        if profile!=PROFILE or pulse_source.board is not board or min(ticks_per_pulse,settle_ticks)<1:
            raise ValueError('Lens motor requires an explicit wire law, counter peer and clock')
        self.board,self.profile,self.pulses=board,profile,pulse_source
        self.ticks_per_pulse,self.settle_ticks=ticks_per_pulse,settle_ticks
        self.registers={};self.pending={};self.position=0;self.completed=0;self.active=False
    def contains(self,address,size):return False
    def receive(self,cpu,word):
        if cpu not in (0,1) or type(word) is not int or not 0<=word<65536:
            raise UnsupportedDevice('Lens motor requires a completed 16-bit bus word')
        self.active=True
        address,data=word&0xfc00,word&0x3ff
        bank=word>>14
        if address==0xd800 and data&1:
            self.pending.pop('focus',None)  # Physical stop command, no fabricated final IRQ.
        if bank in (0,1) and address&0x3fff==0x3c00 and data&0x200:
            axis='focus' if bank==0 else 'iris'
            if axis in self.pending:raise UnsupportedDevice('Lens axis restarted before its prior command ended')
            base=bank<<14
            quantity=self.registers.get(base+0x400,0) | self.registers.get(base+0x800,0)<<10
            if quantity>0x1fffe0 or quantity%32:
                raise UnsupportedDevice('Lens motor quantity exceeds the declared encoder class')
            count=quantity//32
            line=14 if axis=='focus' else 12
            route=source_route(self.board,line)
            now=self.board.virtual_ticks
            # A finite move completes on its last encoder edge. The response
            # delay models zero-quantity commands only; imposing it as a floor
            # on travel leaves a finished axis busy when the next move arrives.
            duration=count*self.ticks_per_pulse if count else self.settle_ticks
            self.pending[axis]=dict(cpu=cpu,line=line,route=route,quantity=quantity,pulses=count,
                delivered=0,monitor=0,sign=1 if data&0x40 else -1,started=now,due=now+duration,
                next_edge=now+self.ticks_per_pulse if axis=='focus' and count else None)
        self.registers[address]=data
    def next_event_tick(self,now):
        return min((min(p['due'],p['next_edge']) if p['next_edge'] is not None else p['due']
                    for p in self.pending.values()),default=None)
    def tick(self,board):
        changed=False
        for axis,p in list(self.pending.items()):
            now=board.virtual_ticks
            if p['next_edge'] is not None and now>=p['next_edge']:
                total=min(p['pulses'],(now-p['started'])//self.ticks_per_pulse)
                extra=total-p['delivered'];monitor=total//4-p['monitor']
                if extra:self.pulses.add_counter_edges(4,extra,source=PulseOutputs.COUNTER_LENS_PROFILE)
                if monitor:self.pulses.add_counter_edges(0,monitor,source=PulseOutputs.COUNTER_LENS_PROFILE)
                self.position+=p['sign']*extra
                p.update(delivered=total,monitor=total//4,
                    next_edge=p['started']+(total+1)*self.ticks_per_pulse if total<p['pulses'] else None)
                changed=True
            if now>=p['due']:
                if source_route(board,p['line'])!=p['route']:
                    raise UnsupportedDevice('Lens motor interrupt routing changed during motion')
                del self.pending[axis];self.completed+=1
                board.queue_irq(p['route']['cpu'],p['line']);changed=True
        return changed
    def snapshot(self):return dict(profile=self.profile,active=self.active,relative_position=self.position,
        completed=self.completed,registers=dict(self.registers),pending=deepcopy(self.pending))
