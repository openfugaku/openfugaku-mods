"""Declared idle audio-transfer control bank; no PCM, DMA or IRQ supplied.

982410/982080 RMW +C/+8; transfer_state.h defines reset0, tx10, rx20,
notify40, status50 and packing100 for two banks. Reset self-clears; receive
and status start at zero. This permits control setup only; active audio DMA
and sample flow remain separately qualified inputs.
"""
from copy import deepcopy
from .hardware import UnsupportedDevice
PROFILE='declared-idle-audio-transfer-controls-without-samples-unmeasured'
MASKS={0:1,8:0x38003,0xc:0x10001,0x10:0xffffffff,0x20:0xffffffff,0x40:1,0x50:0xffffffff,0x100:3}
def arm(d):
    if hasattr(d,'transfer'):raise UnsupportedDevice('Audio transfer control requires explicit single selection')
    d.transfer=dict(profile=PROFILE,banks=[dict.fromkeys(MASKS,0),dict.fromkeys(MASKS,0)],writes=[])
    d.board.record('Declared audio transfer controls selected',profile=PROFILE,limits=__doc__)
    return deepcopy(d.transfer)
def access(d,operation,core,address,size,value=None):
    r=getattr(d,'transfer',None)
    if r is None:return False,None
    for bank,base in enumerate(d.BASES):
        offset=address-base
        if offset in MASKS:
            if core!=0 or size!=4 or (operation=='write' and value&~MASKS[offset]):
                raise UnsupportedDevice('Audio transfer register/width escapes recovered software field domains')
            if operation=='read':return True,r['banks'][bank][offset]
            if len(r['writes'])>=4096:raise UnsupportedDevice('Audio transfer setup ledger exhausted')
            r['writes'].append(dict(bank=bank,offset=hex(offset),value=hex(value),tick=d.board.virtual_ticks))
            r['banks'][bank][offset]=0 if offset==0 else value
            return True,value
    return False,None
