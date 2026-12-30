"""Whole A32 instruction contracts with explicit relocations/scalar fields."""
from functools import lru_cache
import hashlib
import struct
from .firmware_image import FirmwareImage


@lru_cache(maxsize=1)
def source_image():return FirmwareImage('x70-110')


def scalar(ins,reference):
    """A scalar field's value: the immediate, or the displacement of a load or
    store whose base, index and writeback match the reference instruction."""
    operand,expected=ins.operands[1],reference.operands[1]
    if operand.type==2:return operand.imm
    if (operand.type==3 and expected.type==3 and operand.mem.base==expected.mem.base
            and not operand.mem.index and not expected.mem.index and not ins.writeback):
        return operand.mem.disp
    return None


def matched_routine(view,regions,source_entry,size,*,scalar_fields=None,masked_words=(),every_wide_pair=False):
    """The one address in regions holding the X70 routine's whole body.

    A MOVW+MOVT pair that builds one register is a relocation: its immediates
    may differ. With every_wide_pair, so is a pair under any condition code
    (MOVWNE+MOVTNE) and one whose low half is a MOV immediate, as compilers
    emit for a low half that fits one (`mov r0, #0x8000; movt r0, #0x256`).
    A scalar field names its mnemonic, first register and accepted values: an
    immediate, or a load/store displacement off the reference's base."""
    source=source_image(); expected=source.words(source_entry,size//4)
    masks=[0xffffffff]*(size//4); scalar_fields=scalar_fields or {}
    for n,word in enumerate(expected):
        if every_wide_pair:
            low=word&0x0ff00000==0x03000000 or word&0x0fff0000==0x03a00000
            condition=word&0xf0000000
        else:
            low=word&0xfff00000==0xe3000000
            condition=0xe0000000
        if n+1<len(expected) and low:
            high=expected[n+1]
            if high&0xfff0f000==condition|0x03400000|(word&0xf000):
                masks[n]=masks[n+1]=0xfff0f000
        if word>>24==0xeb:masks[n]=0xff000000
    for offset in scalar_fields:masks[offset//4]=0
    for offset in masked_words:masks[offset//4]=0
    runs=[];start=None
    for n,mask in enumerate(masks+[0]):
        if mask==0xffffffff:
            if start is None:start=n
        elif start is not None:runs.append((n-start,start));start=None
    length,offset=max(runs);needle=struct.pack('<'+'I'*length,*expected[offset:offset+length])
    matches=[]
    for base,raw in regions:
        position=-1
        while (position:=raw.find(needle,position+1))>=0:
            address=base+position-offset*4
            if address%4 or not base<=address or address+size>base+len(raw):continue
            words=view.words(address,size//4)
            if not all(a&m==b&m for a,b,m in zip(words,expected,masks)):continue
            valid=True
            for field,(mnemonic,register,values) in scalar_fields.items():
                ins=view.instructions(address+field,4)[0]
                if (ins.mnemonic!=mnemonic or len(ins.operands)!=2 or ins.op_str.split(',')[0]!=register
                        or scalar(ins,source.instructions(source_entry+field,4)[0]) not in values):valid=False;break
            if valid:matches.append((address,dict(address=address,size=size,
                sha256=hashlib.sha256(view.read(address,size)).hexdigest())))
    if len(matches)!=1:raise ValueError(f'Instruction contract {source_entry:#x}: {len(matches)} matches')
    return matches[0]
