"""Per-core kernel state identities from checked target ABI witnesses."""
import hashlib
from .instruction_contract import matched_routine

from tools import firmware_registry as registry


CONTRACTS = {f'kernel{core}_{role}':f'kernel{core}' for core in (0,1)
             for role in ('task_table','running_task','interrupt_nesting')}
CONTRACTS['kernel0_flag_waits']='kernel0'
CONTRACTS['diagnostic_trace_tick_register']='main'
# event_flag_wait (kernel0 0x487c0 on the canonical source): the running task's
# flag-wait record, &g_flag_waits[running->config->slot - 1], 24 bytes each.
FLAG_WAIT = (0x487c0, 0x2b4, 0x104)
# The older X100S/X20 kernel keeps the same flag-wait record block but a shorter
# surrounding routine, so the complete routine cannot be the shared contract.
FLAG_WAIT_RECORD = (0x488c4, 0x28)
FLAG_WAIT_INDEX = [('ldr','r2, [r2]'),('ldr','r2, [r2, #8]'),('ldr','r2, [r2, #0x20]'),('sub','r2, r2, #1'),
                   ('add','r2, r2, r2, lsl #1'),('add','r2, r3, r2, lsl #3')]


def digest(raw):
    return hashlib.sha256(raw).hexdigest()


def wide(code, register):
    if ([i.mnemonic for i in code] != ['movw','movt']
            or any(i.op_str.split(',')[0] != register for i in code)):
        raise ValueError('Kernel address lacks adjacent unconditional halves')
    return code[0].operands[1].imm | code[1].operands[1].imm << 16


def sites(data, marker, base):
    offset = data.find(marker)
    while offset >= 0:
        if (base+offset) % 4 == 0:
            yield base+offset
        offset = data.find(marker,offset+1)


def witness(view, address, size):
    return dict(address=address,size=size,sha256=digest(view.read(address,size)))


def table_abi(view, base, raw):
    """Check both 56-byte initialization and inverse current-task indexing."""
    initializers = []
    # RSB r0,r4,r4,LSL#3; ADD r0,r5,r0,LSL#3 computes base+index*56.
    variants = [
        ('840164e0800185e0', [('rsb','r0, r4, r4, lsl #3'),('add','r0, r5, r0, lsl #3'),
          ('add','r3, r4, r4, lsl #2'),('add','r3, r6, r3, lsl #3')],40),
        ('8431a0e1030064e0800185e0', [('lsl','r3, r4, #3'),('rsb','r0, r4, r3'),
          ('add','r0, r5, r0, lsl #3'),('add','r3, r3, r4'),('add','r3, r6, r3, lsl #2')],36),
    ]
    for marker_bytes,prefix,auxiliary_stride in variants:
      for marker in sites(raw,bytes.fromhex(marker_bytes),base):
        start=marker-24; length=88+len(prefix)*4
        if start < base or start+length > base+len(raw): continue
        code=view.instructions(start,length)
        if len(code)!=length//4: continue
        try:
            table=wide(code[0:2],'r5'); auxiliary=wide(code[2:4],'r6')
            count_address=wide(code[4:6],'r7')
        except ValueError: continue
        owner_index=10+len(prefix)
        if (code[owner_index].mnemonic!='mov' or code[owner_index].operands[-1].type!=2
                or code[owner_index].operands[-1].imm not in (1,2)): continue
        owner_tag=code[owner_index].operands[-1].imm
        wanted=prefix+[
            ('str','r3, [r0, #8]'),('ldrb','r3, [r0, #0xe]'),('bfc','r3, #0, #1'),
            ('strb','r3, [r0, #0xe]'),('mov',f'r3, #{owner_tag}'),('str','r3, [r0, #0x20]'),
            ('mov','r3, #0'),('str','r3, [r0, #0x28]'),('str','r3, [r0, #0x24]'),
            ('str','r3, [r0, #0x2c]'),('str','r3, [r0, #0x30]')]
        call=6+len(wanted)
        if [(i.mnemonic,i.op_str) for i in code[6:call]]!=wanted: continue
        if (code[call].mnemonic!='bl' or not base<=code[call].operands[0].imm<base+len(raw)
                or [(i.mnemonic,i.op_str) for i in code[call+1:call+4]] != [
                    ('add','r4, r4, #1'),('ldr','r3, [r7]'),('cmp','r3, r4')]
                or code[call+4].mnemonic!='bhi' or code[call+4].operands[0].imm!=marker): continue
        if not base<=count_address<base+len(raw)-3: continue
        count=view.words(count_address,1)[0]; alias=registry.number(view.entry['cpu']['uncached_alias'])
        if not (0<count<=256 and alias<=table<table+count*56<alias*2
                and alias<=auxiliary<auxiliary+count*auxiliary_stride<alias*2): continue
        initializers.append(dict(address=table,count=count,stride=56,owner_tag=owner_tag,
            auxiliary=auxiliary,auxiliary_stride=auxiliary_stride,count_word=witness(view,count_address,4),
            loop=witness(view,start,length)))
    matches = []
    # RSB r3,r3,r2; ASR r3,r3,#3 followed by the inverse of7, then +1.
    for marker in sites(raw,bytes.fromhex('023063e0c331a0e1'),base):
        start = marker-20
        if start < base or start+48 > base+len(raw):
            continue
        code = view.instructions(start,48)
        if len(code) != 12:
            continue
        try:
            running = wide(code[:2],'r3')
            table = wide(code[3:5],'r3')
            multiplier = wide(code[7:9],'r2')
        except ValueError:
            continue
        if (multiplier != 0xb6db6db7 or (code[2].mnemonic,code[2].op_str) != ('ldr','r2, [r3]')
                or [(i.mnemonic,i.op_str) for i in code[5:7]] != [
                    ('rsb','r3, r3, r2'),('asr','r3, r3, #3')]
                or [(i.mnemonic,i.op_str) for i in code[9:]] != [
                    ('mul','r2, r2, r3'),('add','r2, r2, #1'),('str','r2, [r0]')]):
            continue
        for initializer in initializers:
            if initializer['address'] == table:
                matches.append(initializer | dict(running_task=running,getter=witness(view,start,48)))
    if len(matches) != 1:
        raise ValueError('No unique checked kernel task-table ABI')
    return matches[0]


def prove_table(source, target, base, raw, address, owner_tag):
    if source.arch != target.arch or source.arch != 'arm32':
        raise ValueError('Unsupported kernel data architecture')
    unit='kernel'+str(owner_tag-1)
    source_base,source_raw=registry.regions(source.entry,unit)[0]
    left=table_abi(source,source_base,source_raw)
    right=table_abi(target,base,raw)
    if left['address']!=address or right['owner_tag']!=owner_tag:
        raise ValueError('Canonical source table or target ABI differs')
    return dict(unit='main',address=right['address'],reference_address=address,
                kind='data',grade='reference-verified'), dict(
        source_kernel=dict(address=source_base,size=len(source_raw),sha256=digest(source_raw)),
        kernel=dict(address=base,size=len(raw),sha256=digest(raw)),source=left,target=right,
        limit='Static kernel data identity; no kernel function export or execution confirmation')


def locate(corpus):
    """All eight canonical data identities, independently checked on this body."""
    from .firmware_image import FirmwareImage
    def unit_view(unit):
        return corpus.in_unit(unit) if hasattr(corpus,'in_unit') else FirmwareImage(corpus.entry['id'],unit=unit)
    result={}; proofs={}
    for core in (0,1):
        unit=f'kernel{core}';view=unit_view(unit);regions=registry.regions(corpus.entry,unit)
        if len(regions)!=1:raise ValueError('Expected one declared kernel image')
        base,raw=regions[0];abi=table_abi(view,base,raw)
        if abi['owner_tag']!=core+1:raise ValueError('Kernel owner tag differs')
        getters=[]
        for source_entry,size in ((0x4cca0,40),(0x4cdec,44)):
            entry,proof=matched_routine(view,regions,source_entry,size)
            address=wide(view.instructions(entry+8,8),'r3');getters.append((address,proof))
        if getters[0][0]!=getters[1][0]:raise ValueError('Interrupt context getters disagree')
        values=dict(task_table=abi['address'],running_task=abi['running_task'],interrupt_nesting=getters[0][0])
        for role,address in values.items():result[f'kernel{core}_{role}']=address
        proofs[unit]=dict(image=dict(address=base,size=len(raw),sha256=digest(raw)),table=abi,
                          interrupt_getters=[p for _,p in getters])
        if core==0:
            # One record per task slot: the slot is a task configuration's, so the task count bounds it.
            source_entry,size,offset=FLAG_WAIT
            try:
                entry,proof=matched_routine(view,regions,source_entry,size)
                code=view.instructions(entry+offset,40)
            except ValueError:
                # X100S/X20 use a shorter event_flag_wait routine with the same
                # record block. Match that block directly instead of borrowing
                # the newer routine's surrounding bytes.
                entry,proof=matched_routine(view,regions,*FLAG_WAIT_RECORD)
                code=view.instructions(entry,40)
            waits=wide(code[0:2],'r3');running=wide(code[2:4],'r2')
            if running!=abi['running_task'] or [(i.mnemonic,i.op_str) for i in code[4:10]]!=FLAG_WAIT_INDEX:
                raise ValueError('Flag-wait record indexing differs')
            alias=registry.number(view.entry['cpu']['uncached_alias'])
            if not alias<=waits<waits+abi['count']*24<alias*2:raise ValueError('Flag-wait records out of range')
            result['kernel0_flag_waits']=waits
            proofs['flag_waits']=dict(routine=proof,address=waits,stride=24,count=abi['count'])
    entry,proof=matched_routine(corpus,corpus.regions,0x9c64fc,0x78)
    tick=wide(corpus.instructions(entry+0x58,8),'r3')
    result['diagnostic_trace_tick_register']=tick
    proofs['trace']=proof
    return dict(symbols=result,proofs=proofs)


def resolve(resolver, name, address):
    left=resolver.source.cached('kernel state identities',lambda:locate(resolver.source))
    right=resolver.target.cached('kernel state identities',lambda:locate(resolver.target))
    if left['symbols'][name]!=address:raise ValueError('Canonical source kernel identity differs')
    result=dict(unit='main',address=right['symbols'][name],reference_address=address,
                kind='data',grade='reference-verified')
    resolver.target.diagnostics.append(dict(locator='kernel_data.locate',symbol=name,
        reference_address=address,value=result,proof=right['proofs']))
    return result
