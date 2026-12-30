"""Checked UI pending-operation layout and observational readiness reads."""
from capstone.arm import ARM_OP_IMM, ARM_OP_MEM, ARM_REG_PC


def constant_reads(code, *, read_literal=None, thumb=False):
    """Resolve constant load addresses; unknown register writes invalidate."""
    # PC reads as two instructions ahead, word aligned for a literal load.
    pipeline = 4 if thumb else 8
    known={}
    for ins in code:
        ops=ins.operands
        value=None
        mnemonic=ins.mnemonic.removesuffix('.w')
        if mnemonic in ('mov','movw') and len(ops)==2:
            value=ops[1].imm if ops[1].type==ARM_OP_IMM else known.get(ops[1].reg)
        elif mnemonic=='movt' and ops[0].reg in known:
            value=(known[ops[0].reg]&0xffff)|(ops[1].imm<<16)
        elif mnemonic in ('add','sub') and len(ops)==3 and ops[1].reg in known:
            second=ops[2].imm if ops[2].type==ARM_OP_IMM else known.get(ops[2].reg)
            if second is not None:
                value=known[ops[1].reg]+(second if mnemonic=='add' else -second)
        if mnemonic in ('ldr','ldrd') and ops[-1].type==ARM_OP_MEM:
            mem=ops[-1].mem
            if (read_literal is not None and mnemonic == 'ldr'
                    and mem.base == ARM_REG_PC and not mem.index):
                value = read_literal((ins.address + pipeline & ~3) + mem.disp)
            elif mem.base in known and (not mem.index or mem.index in known) and not ops[-1].shift.value:
                yield dict(address=known[mem.base]+known.get(mem.index,0)+mem.disp,
                           size=8 if mnemonic=='ldrd' else 4,pc=ins.address)
        for reg in ins.regs_access()[1]:
            known.pop(reg,None)
        if value is not None:
            known[ops[0].reg]=value
        if mnemonic in ('bl','blx'):
            known={reg:v for reg,v in known.items() if ins.reg_name(reg) not in ('r0','r1','r2','r3','ip','lr')}


def locate(corpus):
    def categories(entry):
        code=corpus.instructions(entry,0x140)
        encodings=[pair for pair in ((0x1000000,0x2000000),(0x1000,0x2000))
                   if all(any(i.mnemonic=='cmp' and i.op_str==f'r0, #{value:#x}' for i in code)
                          for value in pair)]
        if len(encodings)!=1:
            raise ValueError('Category encoding is ambiguous')
        encoding=encodings[0]
        addresses=[]
        for category in encoding:
            matches=[n for n,i in enumerate(code) if i.mnemonic=='cmp' and i.op_str==f'r0, #{category:#x}']
            if len(matches)!=1:
                raise ValueError('Category switch is ambiguous')
            n=matches[0]
            branch=code[n+1] if category==encoding[0] else code[n+2]
            if branch.mnemonic!=('beq' if category==encoding[0] else 'b'):
                raise ValueError('Unexpected category switch branch')
            block=corpus.instructions(branch.operands[0].imm,0x20)
            reads=list(constant_reads(block))
            if len(reads)!=1 or reads[0]['size']!=8 or not any(i.op_str=='r2, r2, r4' and i.mnemonic=='bic' for i in block):
                raise ValueError('Category block lacks the checked 64-bit mask load')
            addresses.append(reads[0]['address'])
        return dict(banks=addresses,codes=encoding),{}
    category,_=corpus.verified('ui_category_has_bits_outside_mask',categories)
    banks=category['banks']
    def pending(entry):
        code=corpus.instructions(entry,0x130)
        def unique(predicate, description):
            matches=[i for i in code if predicate(i)]
            if len(matches)!=1:
                raise ValueError('Pending predicate lacks one '+description)
            return matches[0]
        targets={i.operands[0].imm:i.address for i in code if i.mnemonic=='bl'}
        def called(name):
            def check(address):
                if address not in targets:raise ValueError('Pending predicate does not call candidate')
                return address,{}
            return corpus.verified(name,check)[0]
        outside=called('ui_category_has_bits_outside_mask')
        bitmask=called('ui_code_high_half_to_bit_mask')
        bitset=called('ui_category_code_bit_is_set')
        extracts=[i for i in corpus.instructions(bitmask,0x40)
                  if i.mnemonic=='ubfx' and i.op_str.startswith('r0, r0, #')]
        if len(extracts)!=1:
            raise ValueError('Pending bit-mask function lacks one checked bit-index extraction')
        shift,width=(op.imm for op in extracts[0].operands[2:])
        def index(value):return value>>shift & ((1<<width)-1)
        first_call=next(i for i in code if i.mnemonic=='bl')
        initial=next(corpus.call_arguments(entry,first_call.address-entry+4),None)
        if (initial is None or initial[1]!=bitset or 'r0' not in initial[2]
                or index(initial[2]['r0'])!=9
                or initial[2]['r0']>>(shift+width)!=category['codes'][0]>>(shift+width)):
            raise ValueError('Pending predicate lacks the initial category-1 bit-9 check')
        arguments=[i.operands[0].reg for i in code if i.address<initial[0]
                   and i.mnemonic=='mov' and len(i.operands)==2 and i.op_str.split(', ')[1]=='r0']
        if len(arguments)!=1:
            raise ValueError('Pending predicate lacks a retained selector argument')
        argument=arguments[0]
        split_candidates=[i for i in code if i.mnemonic=='sub' and len(i.operands)==3
                          and i.operands[1].reg==argument and i.operands[2].type==ARM_OP_IMM]
        if split_candidates:
            if len(split_candidates)!=1:raise ValueError('Ambiguous pending selector range')
            split=split_candidates[0]
            selector=split.operands[2].imm
            boundary=unique(lambda i:i.mnemonic=='cmp' and i.operands[0].reg==argument
                            and i.operands[1].type==ARM_OP_IMM and i.operands[1].imm==selector+1,
                            'selector boundary').address
        else:
            split=unique(lambda i:i.mnemonic=='cmp' and i.operands[0].reg==argument
                         and i.operands[1].type==ARM_OP_IMM,'single selector comparison')
            selector=split.operands[1].imm
            boundary=targets[outside]
        mask=0
        mask_calls=0
        for n,ins in enumerate(code):
            if ins.address>=boundary:break
            if ins.mnemonic=='bl' and ins.operands[0].imm==bitmask:
                previous=code[n-1]
                if previous.mnemonic not in ('mov','movw','movt') or previous.op_str.split(',')[0]!='r0':
                    raise ValueError('Pending mask lacks its checked category code')
                value=previous.operands[1].imm << (16 if previous.mnemonic=='movt' else 0)
                mask|=1<<index(value)
                mask_calls+=1
        if not mask_calls or mask.bit_count()!=mask_calls:
            raise ValueError('Pending selector lacks distinct checked exclusion bits')
        reads=[r for r in constant_reads(code) if r['pc']>targets[outside]]
        if not reads or reads[0]['size']!=4:
            raise ValueError('Pending predicate lacks its override word')
        override=reads[0]
        after=next(n for n,i in enumerate(code) if i.address==override['pc'])
        if code[after+1].op_str!='r3, #1' or code[after+1].mnemonic!='cmp':
            raise ValueError('Pending override is not compared with one')
        first=next(n for n,i in enumerate(code) if i.mnemonic=='bl')
        early=[i for i in code[first+1:] if i.address<split.address and i.mnemonic=='bl']
        field=None
        inline=[r for r in constant_reads(code) if r['pc']<code[first].address]
        if inline:
            if len(inline)!=1 or inline[0]['size']!=4:raise ValueError('Ambiguous initial pending field')
            position=next(n for n,i in enumerate(code) if i.address==inline[0]['pc'])
            load=code[position]
            if (code[position+1].mnemonic!='cmp'
                    or code[position+1].op_str!=load.reg_name(load.operands[0].reg)+', #0'
                    or code[position+2].mnemonic!='movne' or code[position+2].op_str!='r0, #1'
                    or code[position+3].mnemonic!='popne' or 'pc' not in code[position+3].op_str):
                raise ValueError('Initial pending field lacks a checked nonzero return')
            field=inline[0]['address']
        if early:
            if field is not None:raise ValueError('Multiple additional pending checks')
            if len(early)!=1:raise ValueError('Ambiguous additional pending check')
            loads=list(constant_reads(corpus.instructions(early[0].operands[0].imm,0x2c)))
            if len(loads)!=1 or loads[0]['size']!=4:raise ValueError('Pending field getter is ambiguous')
            field=loads[0]['address']
        return dict(category_one=banks[0],category_two=banks[1],input_pending=field,
                    override=override['address'],excluded_mask=mask,selector=selector),{}
    return corpus.verified('ui_record_parameter_has_pending_change',pending)[0]


def state(read,layout):
    def word(address,size=4):return int.from_bytes(read(address,size),'little')
    one,two=word(layout['category_one'],8),word(layout['category_two'],8)
    field=word(layout['input_pending']) if layout['input_pending'] is not None else 0
    override=word(layout['override'])
    pending=bool(one&(1<<9) or field or two&~layout['excluded_mask']
                 or override!=1 and two&layout['excluded_mask'])
    result=dict(pending=pending,category_one=one,category_two=two,input_pending=field,override=override)
    if 'operation_alert_timer' in layout:
        timer=word(layout['operation_alert_timer'])
        # The alert timer blocks admission on its own; requests_pending excludes it.
        result.update(operation_alert_timer=timer,requests_pending=pending,pending=pending or bool(timer))
    return result


def transition_state(read,layout):
    """Wait for every category-one request while entering another UI mode.

    The REC parameter predicate permits unrelated category-one operations.
    A mode-entry key must also wait for asynchronous output preparation.
    It also admits keys while a still request is open (excluded_mask:
    UI_EVTID_REC_SINGLE and UI_EVTID_REC_CONTINUOUS) once a burst's review
    page is up. A picker opened there never takes RIGHT, so a mode-entry key
    waits for that request to close.
    This is a passive probe policy, not a different firmware predicate.
    """
    result=state(read,layout)
    result['pending']=(result['pending'] or bool(result['category_one']&~CALENDAR_REFERENCE)
                       or bool(result['category_two']&layout['excluded_mask']))
    return result


# A calendar write's token 0x0103xxxx (group one, index 3) is never released:
# AVOUT forwards only the token's low half (X70 avout_write_calendar 0x10de190,
# X-E2S 0x1103af0: ldrh [r0,#8]), so the 0x816 reply releases (sequence, 0x816),
# which matches no group. Stock's own writer (X70 0x10763fc, X-E2S 0x109a5bc)
# holds it the same way; stock's REC predicate never reads it.
CALENDAR_REFERENCE=1<<3
