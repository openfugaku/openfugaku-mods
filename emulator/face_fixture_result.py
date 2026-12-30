"""Explicit detector results, consumed by the stock Face task.

145A498 reads count600, descriptor610, x614 and y618. The stock kind3
size table is4160 (Q7 half extent32.5); box input origin64,20, extent65.
Descriptor upper tag255/front direction0 is declared, not a detected person;
the tag is not treated as detector confidence.
The empty profile declares no faces in the external scene. It still requires
the actual detector start and completes through the same result bank/IRQ.
Result diagnostics retain the latest 64 requests and lifetime counters;
valid repeated detector requests have no diagnostic-history operation limit.
Only MMIO result words and physical IRQ47 are supplied, never a software
face record, callback, queue message, exposure job or display rectangle.
"""
from copy import deepcopy
from types import MethodType
from .hardware import UnsupportedDevice
PROFILE='declared-face-one-kind3-box64-20-65-tag255-unmeasured'
CENTER_PROFILE='declared-face-one-kind3-box172-120-65-tag255-unmeasured'
EMPTY_PROFILE='declared-empty-face-results-for-virtual-scene-unmeasured'
RECENT_REQUESTS = 64
OUTPUT={0x600:1,0x610:(255<<16)|3,0x614:64*128,0x618:20*128}

def outputs(profile):
    if profile == EMPTY_PROFILE:return dict.fromkeys(OUTPUT,0)
    if profile == PROFILE:return dict(OUTPUT)
    if profile == CENTER_PROFILE:return dict(OUTPUT)|{0x614:172*128,0x618:120*128}
    raise UnsupportedDevice('Unknown declared detector result profile')

def validate(d):
    r=getattr(d,'fixture_face',None)
    if r is None:return None
    expected=outputs(r.get('profile'))
    if (r.get('outputs')!=expected
            or r.get('state') not in ('armed','pending','produced')
            or type(r.get('requested')) is not int or type(r.get('produced')) is not int
            or not 0<=r['produced']<=r['requested']
            or type(r.get('recent_requests')) is not list
            or len(r['recent_requests'])!=min(r['requested'],RECENT_REQUESTS)):
        raise UnsupportedDevice('Declared face result lost its sealed detector state')
    return r

def arm(d,profile=PROFILE):
    output=outputs(profile)
    if d.stream is None or hasattr(d,'fixture_face') or d.board.failure is not None:
        raise UnsupportedDevice('Declared detector results need explicit single admission on the continuous input bank')
    d.fixture_face=dict(profile=profile,outputs=output,state='armed',requested=0,produced=0,reads=0,due=None,recent_requests=[])
    d.tick = MethodType(_fixture_tick, d)
    # A retained start strobe is not a new request. Only a subsequent guest
    # start write can consume the newly selected external detector result.
    d.board.record('Declared detector result selected',profile=profile,outputs=output,limits=__doc__)
    return deepcopy(d.fixture_face)

def _fixture_tick(d,board):
    if board.failure is None:
        tick(d)

def request_endpoint(d):
    targets=[i for i,b in enumerate(d.board.interrupts.banks) if b.enabled&(1<<47)]
    if len(targets)!=1:raise UnsupportedDevice('Declared detector result requires one programmed IRQ47 owner')
    return targets[0]

def request(d,core):
    r=validate(d)
    if core!=0 or r['state']=='pending':
        raise UnsupportedDevice('Declared detector result lost its CPU0 request boundary')
    pointer=d.stream['words'].get(0x48,d.registers.get(0x48,0))
    if not (0x40000000<=pointer<0x60000000 and pointer%4==0):
        raise UnsupportedDevice('Declared detector result requires its actual bounded detector input pointer')
    owner=request_endpoint(d);r.update(state='pending',due=d.board.virtual_ticks+400000,requested=r['requested']+1,core=owner,input=pointer)
    r['recent_requests'].append(dict(request_tick=d.board.virtual_ticks,input=hex(pointer)))
    del r['recent_requests'][:-RECENT_REQUESTS]

def read(d,offset):
    r=validate(d)
    if r is None or offset not in OUTPUT:return None
    r['reads']+=1
    return r['outputs'][offset] if r['state']=='produced' else 0

def write(d,core,offset,value):
    r=validate(d)
    if r is None:return
    if offset==4 and value==1:request(d,core)
    elif offset==0 and value in (0,1) and r['state']=='pending':
        r.update(state='armed',due=None)

def tick(d):
    deadline=due(d)
    if deadline is None or d.board.virtual_ticks<deadline:return
    r=validate(d)
    if r is not None and r['state']=='pending' and d.board.virtual_ticks>=r['due']:
        # The request selected this endpoint. IRQ masks control CPU delivery,
        # not detector completion or the controller's pending latch.
        r.update(state='produced',due=None,produced=r['produced']+1)
        r['recent_requests'][-1]['produced_tick']=d.board.virtual_ticks
        d.board.queue_irq(r['core'],47)
        d.board.record('Declared detector result produced',profile=r['profile'],irq=47,outputs=r['outputs'],limits=__doc__)

def due(d):
    r=getattr(d,'fixture_face',None)
    return r['due'] if r is not None and r['state']=='pending' else None
