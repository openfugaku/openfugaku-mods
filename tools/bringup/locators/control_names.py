"""Read checked ARM32 key-name comparison chains without executing guest code."""
import hashlib
import struct

from .control_predicates import movw_immediate


def key_names(corpus, entry):
    if corpus.arch != 'arm32':
        raise ValueError('Unsupported key-name comparison architecture')
    def word(address):
        if address % 4 or not entry <= address < entry+0x10000:
            raise ValueError('Key-name chain escapes its inspection bound')
        return struct.unpack('<I',corpus.read(address,4))[0]
    def branch(address, instruction, prefix):
        if instruction >> 24 != prefix:
            raise ValueError('Key-name chain has an unexpected branch')
        offset=((instruction&0xffffff)^0x800000)-0x800000
        target=address+8+offset*4
        word(target)
        return target
    def immediate(instruction):
        rotate=((instruction>>8)&15)*2
        value=instruction&255
        return ((value>>rotate)|(value<<(32-rotate)))&0xffffffff
    registers={}
    def constant(address, register):
        low=word(address)
        if low&0xfffff000 == 0xe3a00000|register<<12:
            registers[register]=immediate(low)
            return registers[register],address+4
        if low&0xfffff000 == 0xe2800000|register<<16|register<<12:
            if register not in registers:raise ValueError('Key-name increment has no constant input')
            registers[register]=(registers[register]+immediate(low))&0xffffffff
            return registers[register],address+4
        if low&0xfff0f000 != 0xe3000000|register<<12:
            raise ValueError(f'Key-name constant is not a checked ARM immediate at {address:#x}: {low:#x}')
        value=movw_immediate(low);address+=4
        high=word(address)
        if high&0xfff0f000 == 0xe3400000|register<<12:
            value|=movw_immediate(high)<<16;address+=4
        registers[register]=value
        return value,address
    def string(address):
        data=bytearray()
        for offset in range(128):
            byte=corpus.read(address+offset,1)[0]
            if byte==0:
                value=data.decode('ascii')
                if not value or any(not 32<=b<127 for b in data):
                    raise ValueError(f'Key-name result is not a key string at {address:#x}: {value!r}')
                return value
            data.append(byte)
        raise ValueError('Unterminated key-name result')
    if (word(entry),word(entry+4)) != (0xe52db004,0xe28db000):
        raise ValueError('Unrecognized key-name chain entry')
    pc=entry+8;seen=set();rows=[];returned=None
    def epilogue(address):
        if tuple(word(address+4*i) for i in range(3)) != (0xe28bd000,0xe8bd0800,0xe12fff1e):
            raise ValueError('Key-name branch does not reach the checked return')
    for _ in range(2048):
        if pc in seen:raise ValueError('Cyclic key-name comparison chain')
        seen.add(pc);instruction=word(pc)
        if instruction>>24 == 0xea:
            target=branch(pc,instruction,0xea)
            if target<=pc:raise ValueError('Key-name chain jumps backward')
            pc=target;continue
        if instruction==0xe3a00000:
            epilogue(pc+4)
            if returned!=pc+4:raise ValueError('Key-name defaults use a different return')
            break
        if instruction&0xfffff000 == 0xe3500000:
            key=immediate(instruction);pc+=4
        else:
            if instruction&0xfffffff0==0xe1500000:
                register=instruction&15
                if register not in registers:raise ValueError('Key-name comparison has no constant operand')
                key=registers[register]
            else:
                register=(instruction>>12)&15
                if register not in (2,3):raise ValueError('Key-name comparison uses an unrecognized register')
                key,pc=constant(pc,register)
                if word(pc)!=0xe1500000|register:raise ValueError('Key-name comparison is not against its input')
            pc+=4
        instruction=word(pc)
        if instruction&0xfff0f000 == 0x03000000:
            pointer=movw_immediate(instruction);high=word(pc+4)
            if high&0xfff0f000 != 0x03400000:raise ValueError('Incomplete conditional key-name address')
            pointer|=movw_immediate(high)<<16;pc+=8
        elif instruction&0xfffff000 in (0x059f0000,0x051f0000):
            literal=pc+8+(1 if instruction&(1<<23) else -1)*(instruction&0xfff)
            pointer=struct.unpack('<I',corpus.read(literal,4))[0];pc+=4
        else:
            pointer,pc=constant(pc,3)
            if word(pc)!=0x01a00003:raise ValueError('Key-name result is not conditionally returned')
            pc+=4
        if key in {row['event'] for row in rows}:raise ValueError('Duplicate key-name comparison')
        rows.append(dict(event=key,name=string(pointer),string_address=pointer))
        instruction=word(pc)
        if instruction==0x13a00000:
            epilogue(pc+4)
            if returned!=pc+4:raise ValueError('Key-name final case uses a different return')
            break
        target=branch(pc,instruction,0x0a);epilogue(target)
        if returned is not None and returned!=target:raise ValueError('Key-name cases use different returns')
        returned=target;pc+=4
    else:raise ValueError('Key-name comparison chain exceeds its case bound')
    if len(rows)<16 or returned is None:raise ValueError('Key-name chain has too few checked cases')
    size=returned+12-entry
    return dict(rows=rows,reader=entry,size=size,
                sha256=hashlib.sha256(corpus.read(entry,size)).hexdigest())
