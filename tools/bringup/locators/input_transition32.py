"""ARM32 direct transition inputs: checked ROM graph and GPIO phase decoder.

This is static host analysis. Runtime guards and native UI delivery are left
entirely to the guest; a located electrical cycle is not execution evidence.
"""
from hashlib import sha256
import struct

from tools.code_shape import Shape, matches

# input_find_pair at X70 1.10 0x942928, 0x10c bytes. Internal control flow,
# GPIO packing and bounded inverse lookup are exact; BL targets are checked
# separately for the reachable GPIO path. Analog-only callees remain opaque.
GPIO_PAIR_WORDS = Shape(67, (14, 17, 27, 30, 34, 39), '896170364dd86d72d80987ddb37e40d767bf9bdcfb59b06c52e00fc102f3a4e9')


def proof(corpus,address,size):
    return dict(address=address,size=size,sha256=sha256(corpus.read(address,size)).hexdigest())


def sampler(corpus,entry,gpio):
    actual=corpus.words(entry,len(GPIO_PAIR_WORDS))
    if not matches(GPIO_PAIR_WORDS, actual):
        raise ValueError('ARM32 pair sampler GPIO packing or bounded inverse lookup differs')
    for index in GPIO_PAIR_WORDS.open:
        if actual[index]>>24!=0xeb:raise ValueError('ARM32 pair sampler call changed')
    for offset in (0x38,0x44):
        word=actual[offset//4];displacement=((word&0xffffff)^0x800000)-0x800000
        if entry+offset+8+4*displacement not in gpio:raise ValueError('ARM32 pair sampler has a different GPIO reader')
    return proof(corpus,entry,len(actual)*4)


def cycle_events(values,transitions,resets):
    """Derive event polarity for all four starting contact phases."""
    gray=(0,1,3,2);result={}
    for direction in (-1,1):
        events=[]
        for origin in range(4):
            previous=values.index(origin);latched=False;emitted=[]
            for step in range(1,5):
                phase=gray[(gray.index(origin)+direction*step)%4]
                current=values.index(phase)
                if resets[current]:latched=False
                event=transitions[4*current+previous]
                if event and not latched:emitted.append(event);latched=True
                previous=current
            if len(emitted)!=1:raise ValueError('ARM32 transition cycle does not emit exactly one event')
            events.extend(emitted)
        if len(set(events))!=1:raise ValueError('ARM32 transition event depends on the initial contact phase')
        result[direction]=events[0]
    if set(result.values())!={1,2}:raise ValueError('ARM32 transition cycles do not distinguish both native events')
    return result


def edge_events(values, transitions):
    """Prove the smallest supported Gray-edge detent from every starting phase."""
    if (sorted(values) != [0,1,2,3] or len(transitions) != 16
            or any(event not in (0,1,2) for event in transitions)):
        raise ValueError('Transition input is not a four-state two-event decoder')
    gray=(0,1,3,2)
    for edges in (2,4):
        polarity={}
        for direction in (-1,1):
            emitted=[]
            for origin in range(4):
                previous=values.index(gray[origin]);events=[]
                for step in range(1,edges+1):
                    current=values.index(gray[(origin+direction*step)%4])
                    event=transitions[4*current+previous]
                    if event:events.append(event)
                    previous=current
                if len(events)!=1:break
                emitted.extend(events)
            if len(emitted)!=4 or len(set(emitted))!=1:break
            polarity[direction]=emitted[0]
        if len(polarity)==2 and set(polarity.values())=={1,2}:
            return edges,polarity
    raise ValueError('Gray edges do not produce one distinct native event per detent')


def locate(corpus,gpio):
    from .control_inputs import members
    dispatchers={}
    for entry in members(corpus,'input_kind_dispatch'):
        code=corpus.instructions(entry,0x80)
        for index in range(len(code)-4):
            part=code[index:index+5]
            if [i.mnemonic+' '+i.op_str for i in part[:3]]!=[
                    'ldr r0, [r0, #0x24]','ldrb r1, [ip, #4]','mov r2, #0xff']:
                continue
            if part[3].mnemonic!='bl' or part[4].mnemonic!='pop':continue
            try:checked=sampler(corpus,part[3].operands[0].imm,gpio)
            except ValueError:continue
            dispatchers[entry]=dict(**proof(corpus,entry,part[-1].address+4-entry),sampler=checked)
    if not dispatchers:return {}
    accepted=[]
    for entry in members(corpus,'input_initialize_state'):
        try:
            code=corpus.instructions(entry,0x180)
            if len(code)<39:raise ValueError('ARM32 transition initializer is truncated')
            texts=[i.mnemonic+' '+i.op_str for i in code]
            constants=list(corpus.constants(entry,0x5c))
            def constant(register):
                found=[v['value']for v in constants if v['register']==register]
                if len(found)!=1:raise ValueError('ARM32 transition initializer has ambiguous table inputs')
                return found[0]
            count_address=constant('r2');base=constant('r8')
            if constant('r7')!=count_address:raise ValueError('ARM32 transition loop has different native count inputs')
            required={6:'ldr r1, [r2]',7:'str r1, [r3, #4]',8:'mov r2, #0',
                25:None,26:'cmp r3, #1'}
            row=code[24].reg_name(code[24].operands[0].reg)
            index=code[23].reg_name(code[23].operands[1].reg)
            descriptor=code[28].reg_name(code[28].operands[0].reg)
            required.update({23:f'rsb {row}, {index}, {index}, lsl #3',24:f'add {row}, r8, {row}, lsl #2',
                25:f'ldrb r3, [{row}, #9]',28:f'ldr {descriptor}, [{row}, #0xc]',29:f'ldr r3, [{descriptor}]',
                30:f'strh r3, [{row}, #0x12]',38:f'ldr r3, [{descriptor}, #0x20]'})
            if any(texts[n]!=want for n,want in required.items()):raise ValueError('ARM32 transition record ABI differs')
            calls=[i for i in code if i.mnemonic=='bl' and i.operands[0].imm in dispatchers]
            if len(calls)!=1:raise ValueError('ARM32 transition initializer lacks its checked sampler dispatcher')
            count=corpus.words(count_address,1)[0]
            if not 1<=count<=32:raise ValueError('ARM32 transition record count is outside the supported bound')
            groups={};result={}
            for offset in range(count):
                address=base+28*offset;raw=corpus.read(address,28)
                physical,flags=struct.unpack_from('<2I',raw)
                if flags or raw[9]!=1:continue
                pointer=struct.unpack_from('<I',raw,12)[0];event=struct.unpack_from('<H',raw,16)[0]
                d=corpus.words(pointer,10)
                # Callback-owned and analog sources have different contracts.
                if d[0]!=1 or d[1]!=4 or d[4] or d[6] or d[7] or d[8]!=0:continue
                if event not in (1,2):raise ValueError('ARM32 direct transition has an unsupported event')
                values_address,kind,sources=corpus.words(d[9],3)
                if kind!=0:continue
                values=list(corpus.read(values_address,4));transitions=list(corpus.read(d[2],16));resets=list(corpus.words(d[3],4))
                if sorted(values)!=[0,1,2,3] or any(v not in (0,1,2)for v in transitions) or any(v not in (0,1)for v in resets):
                    raise ValueError('ARM32 GPIO transition tables differ from a four-state input')
                pins=corpus.words(sources,2)
                if len(set(pins))!=2 or any(p>>16>31 or p&0xffff>31 for p in pins):raise ValueError('ARM32 GPIO transition pin pair is invalid')
                polarity=cycle_events(values,transitions,resets)
                cycle_sign=next(sign for sign,value in polarity.items()if value==event)
                groups.setdefault(pointer,[]).append((physical,event,raw[8]))
                result[physical]=[dict(kind='gpio_quadrature',pins=[dict(port=p>>16,pin=p&0xffff)for p in pins],
                    cycle_sign=cycle_sign,proof=dict(initializer=proof(corpus,entry,0x180),
                        dispatcher=dispatchers[calls[0].operands[0].imm],record=proof(corpus,address,28),
                        descriptor=proof(corpus,pointer,40),request=proof(corpus,d[9],12),
                        values=proof(corpus,values_address,4),transitions=proof(corpus,d[2],16),reset=proof(corpus,d[3],16),
                        sources=proof(corpus,sources,8),guard=d[5],
                        limits='ROM-derived electrical cycle; native guards, sampling and event delivery still require execution evidence'))]
            for rows in groups.values():
                if len(rows)!=2 or {r[1]for r in rows}!={1,2} or len({r[2]for r in rows})!=1:
                    raise ValueError('ARM32 direct transition lacks both events in one native group')
            if result:accepted.append(result)
        except (ValueError,KeyError,IndexError) as error:
            corpus.diagnostics.append(dict(locator='controls.input_transition32',entry=entry,rejected=str(error)))
    if len(accepted)>1:raise ValueError('ARM32 transition initializer is ambiguous')
    return accepted[0]if accepted else {}
