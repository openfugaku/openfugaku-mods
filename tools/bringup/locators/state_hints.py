"""Stock state instruction proofs and search hints; RAM transitions confirm meaning."""
import struct

from capstone import CS_GRP_CALL, CS_GRP_JUMP, CS_GRP_RET, CS_GRP_INT, CS_GRP_IRET
from capstone.arm import ARM_OP_IMM, ARM_OP_MEM, ARM_SFT_LSL


_AARCH64_COMMIT_BYTES = 0xa0


def _aarch64_commit_candidate(corpus, entry):
    """The full proof needs three copies and a zero-register store before its first call."""
    loads = stores = 0
    clear = False
    for mnemonic, operands in corpus.instruction_text(entry, _AARCH64_COMMIT_BYTES):
        if mnemonic == 'bl':
            break
        if mnemonic == 'ldr':
            loads += 1
        elif mnemonic == 'str':
            stores += 1
            clear |= operands.startswith(('wzr,', 'xzr,'))
    return clear and loads >= 3 and stores >= 4


def aarch64_commit(corpus,entry):
    """Check the current/previous/older copies of a pending mode word and its clear."""
    loads={};copies={};clears=set()
    for ins,before,after in corpus.dataflow(entry,_AARCH64_COMMIT_BYTES):
        if ins.mnemonic=='bl':break
        ops=ins.operands
        if len(ops)!=2 or ops[1].type!=ARM_OP_MEM or ops[1].mem.index:continue
        base=before.get(corpus.register(ins,ops[1].mem.base))
        if base is None:continue
        address=base[0]+ops[1].mem.disp
        reg=corpus.register(ins,ops[0].reg)
        if ins.mnemonic=='ldr':loads[reg]=address
        elif ins.mnemonic=='str':
            if reg=='xzr':clears.add(address)
            elif reg in loads:copies[address]=loads[reg]
    found=[a for a,v in copies.items() if v==a+12 and a+12 in clears
           and copies.get(a+4)==a and copies.get(a+8)==a+4]
    if len(found)!=1:raise ValueError('Mode commit lacks checked current/previous/pending copies and pending clear')
    return found[0],dict(commit=entry,width=4)


def locate_aarch64_commit(corpus):
    """Find the one function that passes the mode commit check, for firmware
    whose family index carries no name for it."""
    from .service_session import inspect
    def scan():
        found={}
        for entry in sorted(inspect(corpus).functions):
            try:
                if _aarch64_commit_candidate(corpus, entry):
                    found[entry] = aarch64_commit(corpus, entry)
            except (ValueError,KeyError,IndexError):continue
        if len(found)!=1:raise ValueError(f'Unnamed mode commit: {len(found)} verified functions')
        return next(iter(found.values()))
    value,proof=corpus.cached('unnamed aarch64 mode commit',scan)
    corpus.diagnostics.append(dict(symbol='unnamed ui_commit_mode_change',value=value,**proof))
    return value,dict(proof,evidence='unique function with current/previous/older mode copies and pending clear')


def ui_mode(corpus):
    if corpus.arch=='aarch64':
        try:
            return corpus.verified('ui_commit_mode_change',lambda entry:aarch64_commit(corpus,entry))
        except ValueError as error:
            if '0 candidates' not in str(error):raise
            return locate_aarch64_commit(corpus)
    def probe(entry):
        code=corpus.instructions(entry,0x80)
        candidates=[]
        for load,address in corpus.load_references(entry,0x80):
            if load.mnemonic not in ('ldr','ldrb'):continue
            reg=load.reg_name(load.operands[0].reg)
            following=[i for i in code if load.address<i.address<=load.address+16]
            if any((i.mnemonic=='cmp' and i.op_str in (f'{reg}, #3',f'{reg}, #5'))
                   or (i.mnemonic=='sub' and len(i.operands)==3 and i.reg_name(i.operands[1].reg)==reg
                       and i.operands[2].type==2 and i.operands[2].imm==3) for i in following):
                candidates.append((address,dict(entry=entry,load_instruction=load.address,load_bytes=load.bytes.hex(),
                                                width=1 if load.mnemonic=='ldrb' else 4)))
        unique={(a,d['width']):(a,d) for a,d in candidates}
        if len(unique)==1:return next(iter(unique.values()))
        registers = {}
        for ins in corpus.instructions(entry, 0x34):
            ops = ins.operands
            if ins.mnemonic in ('movw', 'movt'):
                reg, value = ops[0].reg, ops[1].imm
                registers[reg] = value if ins.mnemonic == 'movw' else registers.get(reg, 0) | value << 16
            elif ins.mnemonic in ('ldr', 'ldrb') and ins.reg_name(ops[0].reg) == 'r0' \
                    and ops[1].type == ARM_OP_MEM:
                mem = ops[1].mem
                if mem.base not in registers or mem.index and mem.index not in registers:
                    raise ValueError('Unresolved UI mode load')
                address = registers[mem.base] + registers.get(mem.index, 0) + mem.disp
                return address, dict(entry=entry, load_instruction=ins.address,
                                     load_bytes=ins.bytes.hex(),
                                     width=1 if ins.mnemonic == 'ldrb' else 4)
        raise ValueError('UI mode family lacks its expected current-mode load')
    try:
        return corpus.verified('ui_hdmi_allowed_in_current_mode', probe)
    except ValueError as error:
        if corpus.entry.get('id') == 'xa3-222':
            from .xa3_ui_state import ui_mode as xa3_ui_mode
            return xa3_ui_mode(corpus)
        if corpus.entry.get('generation', {}).get('processor') in ('EXR Processor', 'EXR Processor Pro'):
            # The EXR Processor commits the same way (X100 2.11 0x776614).
            pending, proof = corpus.cached('exrpro current mode commit',
                lambda: locate_pending_mode(corpus, expected_width=4))
            return proof['current_mode'], dict(proof, pending_mode=pending)
        if corpus.entry.get('generation', {}).get('processor') == 'X-Processor Pro' and '0 candidates' in str(error):
            # The X-Pro2 5.11 predicate tests playback alone, so its family has no name.
            pending, proof = corpus.cached('xpp current mode commit',
                lambda: locate_pending_mode(corpus, expected_width=1))
            return proof['current_mode'], dict(proof, pending_mode=pending)
        if corpus.entry['id'] not in ('xt30-201', 'xt30ii-204'):
            raise
        pending, proof = _xt30_current_mode_commit(corpus)
        proof = dict(proof, pending_mode=pending,
                     evidence='unique byte-sized current/previous/pending copy and pending clear')
        corpus.diagnostics.append(dict(symbol='X-T30 current/pending UI mode bytes', **proof))
        return proof['current_mode'], proof

def locate_aarch64_cursor(corpus):
    """The row index is a word with a three-instruction getter that a small
    navigator both loads and stores after stepping it by one in each direction
    and scaling it to a 16-byte row."""
    from .service_session import inspect
    def scan():
        getters,navigators={},[]
        for start,row in sorted(inspect(corpus).functions.items()):
            try:
                low,high=(int(part,16) for part in row['body_ranges'].split(',')[0].split('-'))
                size=high+1-start
                if size>0x500 or low!=start:continue
                code = list(corpus.instruction_text(start, size))
                if (len(code) == 3 and code[0][0] == 'adrp' and code[1][0] == 'ldr'
                        and code[1][1].startswith('w0') and code[-1][0] == 'ret'):
                    for ins,address in corpus.load_references(start,size):
                        if ins.mnemonic=='ldr' and ins.reg_name(ins.operands[0].reg)=='w0':
                            getters.setdefault(address,[]).append(start)
                if all(instruction in code for instruction in (('ubfiz', 'x0, x0, #4, #0x20'),
                                                               ('add', 'w0, w0, #1'),
                                                               ('sub', 'w0, w0, #1'))):
                    navigators.append((start,size))
            except (ValueError,KeyError,IndexError,OSError):continue
        accepted={}
        for start,size in navigators:
            loaded,stored=set(),set()
            for ins,before,after in corpus.dataflow(start,size):
                ops=ins.operands
                if (ins.mnemonic not in ('ldr','str') or len(ops)!=2 or ops[1].type!=ARM_OP_MEM
                        or ops[1].mem.index or not ins.reg_name(ops[0].reg).startswith('w')):continue
                base=before.get(corpus.register(ins,ops[1].mem.base))
                if base is None:continue
                (loaded if ins.mnemonic=='ldr' else stored).add(base[0]+ops[1].mem.disp)
            for address in loaded&stored&set(getters):
                accepted[address]=dict(getters=getters[address],navigator=start)
        if len(accepted)!=1:raise ValueError(f'Unnamed menu cursor: {len(accepted)} checked index/getter/navigator results')
        return next(iter(accepted.items()))
    address,proof=corpus.cached('unnamed aarch64 menu cursor',scan)
    corpus.diagnostics.append(dict(symbol='unnamed menu_cursor_set_node',value=address,**proof))
    return address,dict(proof,evidence='row index word read by a getter and stepped by a navigator')


def _state_constant_pairs(corpus,instructions):
    """MOVW/MOVT pairs that load one 32-bit constant, as (index, register, value)."""
    for index in range(len(instructions)-1):
        low,high=instructions[index],instructions[index+1]
        if (low.mnemonic=='movw' and high.mnemonic=='movt'
                and low.operands[0].reg==high.operands[0].reg
                and low.operands[1].type==ARM_OP_IMM and high.operands[1].type==ARM_OP_IMM):
            yield index,corpus.register(low,low.operands[0].reg),(
                low.operands[1].imm|(high.operands[1].imm<<16))


def _state_field(corpus,ins,register,displacement,*,index=None,shift=0):
    """The destination register of an LDR from [register+displacement], or None."""
    if ins.mnemonic!='ldr' or len(ins.operands)!=2 or ins.operands[1].type!=ARM_OP_MEM:
        return None
    mem=ins.operands[1].mem
    if (corpus.register(ins,mem.base)!=register or mem.disp!=displacement
            or bool(mem.index)!=(index is not None)):
        return None
    if index is not None and (corpus.register(ins,mem.index)!=index
                              or ins.operands[1].shift.value!=shift):
        return None
    return corpus.register(ins,ins.operands[0].reg)


def _loads_constant(corpus,value):
    """A test for ARM words that can start a load of `value`: a MOVW of its low
    half, or an LDR from the PC that reads it."""
    def test(address,word):
        if word&0x0ff00000==0x03000000:
            return (word>>4&0xf000|word&0xfff)==value&0xffff
        if word&0x0c5f0000!=0x041f0000:return False
        offset=0 if word&0x02000000 else word&0xfff
        try:return corpus.words(address+8+(offset if word&0x00800000 else -offset),1)[0]==value
        except ValueError:return False
    return test


def _loads_row(address,word):
    """Whether an ARM word is LDR Rt, [Rn, Rm, LSL #3], the read of an 8-byte row."""
    return word&0x0e500ff0==0x06100180


def _xp4_functions(corpus,needs=None):
    """The tracked contiguous prefix of every function eligible for a scan.

    Decoding every function takes most of a scan. `needs` tests a raw word, and
    a function where no word passes is skipped before it is decoded."""
    from .service_session import inspect
    for start,row in sorted(inspect(corpus).functions.items()):
        try:
            low,high=(int(part,16) for part in row['body_ranges'].split(',')[0].split('-'))
            size=high+1-start
            if low!=start or size<8 or size>0x2000:continue
            if needs is not None and not any(needs(start+4*index,word) for index,word
                                             in enumerate(corpus.words(start,size//4))):continue
            yield start,size,corpus.instructions(start,size)
        except (ValueError,KeyError,IndexError,OSError):
            continue


def locate_arm32_cursor(corpus):
    """X-Processor 4 has no named node setter. Its reviewed X-T30 navigation
    generalizes: a state word holds the node pointer at +0 and the cursor row
    index at +8, the node's 8-byte row list at +0x14 is indexed by that cursor,
    and the reviewed paths agree on one state base."""
    def scan():
        bases={}
        for start,size,instructions in _xp4_functions(corpus,_loads_row):
            for index,register,address in _state_constant_pairs(corpus,instructions):
                node=cursor=children=None
                for ins in instructions[index+2:index+10]:
                    if (loaded:=_state_field(corpus,ins,register,0)) is not None:
                        node=loaded
                    elif (loaded:=_state_field(corpus,ins,register,8)) is not None:
                        cursor=loaded
                    elif node is not None and (loaded:=_state_field(corpus,ins,node,0x14)) is not None:
                        children=loaded
                    elif (children is not None and cursor is not None
                          and _state_field(corpus,ins,children,0,index=cursor,shift=3) is not None):
                        bases.setdefault(address,[]).append(start)
                        break
        if len(bases)!=1:
            raise ValueError(f'Unnamed X-Processor 4 menu cursor: {len(bases)} state bases for cursor-indexed row lookups')
        return next(iter(bases.items()))
    address,functions=corpus.cached('unnamed arm32 menu cursor',scan)
    corpus.diagnostics.append(dict(symbol='unnamed menu_cursor_set_node',value=address+8,
                                   state_base=address,functions=functions))
    return address+8,dict(state_base=address,cursor_offset=8,functions=functions)


def locate_exrpro_cursor(corpus):
    """EXR Processor Pro has no named node setter and no X70 ``value_4``
    halfword. Its menu state holds the current node at +0 and the cursor row
    index at +4; a row read takes the node's 8-byte {key, child} list at
    node + 0x14 and indexes it by the +4 word. The state is addressed from a
    MOVW/MOVT base plus a register or immediate offset (X-Pro1 3.82:
    0x9cc040 + 0x5214), so every word load is resolved to its absolute
    address before the pattern is matched. The row reads must agree on one
    state base."""
    def scan():
        bases={}
        for start,size,_ in _xp4_functions(corpus,_loads_row):
            origin={}
            for ins,before,_ in corpus.dataflow(start,size):
                ops=ins.operands;value=None
                if ins.mnemonic=='ldr' and len(ops)==2 and ops[1].type==ARM_OP_MEM:
                    mem=ops[1].mem
                    base=corpus.register(ins,mem.base)
                    index=corpus.register(ins,mem.index) if mem.index else None
                    if (base in before and not ops[1].shift.value
                            and (index is None or index in before)):
                        value=('word',before[base][0]+mem.disp+(before[index][0] if index else 0))
                    elif index is None and mem.disp==0x14 and origin.get(base,('',))[0]=='word':
                        value=('rows',origin[base][1])
                    elif (index is not None and mem.disp==0 and ops[1].shift.type==ARM_SFT_LSL
                          and ops[1].shift.value==3 and origin.get(base,('',))[0]=='rows'
                          and origin.get(index)==('word',origin[base][1]+4)):
                        bases.setdefault(origin[base][1],[]).append(start)
                for reg in ins.regs_access()[1]:
                    origin.pop(corpus.register(ins,reg),None)
                if ins.group(CS_GRP_CALL):
                    origin.clear()
                if value is not None:
                    origin[corpus.register(ins,ops[0].reg)]=value
        if len(bases)!=1:
            raise ValueError(f'Unnamed EXR Processor Pro menu cursor: {len(bases)} state bases for cursor-indexed row lookups')
        address,functions=next(iter(bases.items()))
        return address,sorted(set(functions))
    address,functions=corpus.cached('unnamed exrpro menu cursor',scan)
    corpus.diagnostics.append(dict(symbol='unnamed menu_cursor_get_info',value=address+4,
                                   state_base=address,functions=functions))
    return address+4,dict(state_base=address,cursor_offset=4,children_offset=0x14,functions=functions)


def locate_arm32_menu_active(corpus,base,*,literals=False):
    """The reviewed X-T30 dispatcher flag generalizes: one reset path zero-fills
    the whole menu state, so its last word is the active flag. Find the unique
    zero-fill extent of the located state base. EXR Processor Pro loads that
    base from a literal pool (``literals``) instead of a MOVW/MOVT pair."""
    processor=getattr(corpus,'entry',{}).get('generation',{}).get('processor') or 'X-Processor 4'
    def scan():
        extents=set()
        for start,size,instructions in _xp4_functions(corpus,_loads_constant(corpus,base)):
            constants=({c['value'] for c in corpus.constants(start,size)} if literals else
                       {address for _,_,address in _state_constant_pairs(corpus,instructions)})
            if base not in constants:continue
            for pc,target,args in corpus.call_arguments(start,size):
                extent=args.get('r2') or 0
                if (args.get('r0')==base and args.get('r1')==0
                        and 0x20<=extent<=0x10000 and extent%4==0):
                    extents.add(extent)
        if len(extents)!=1:
            raise ValueError(f'Unnamed {processor} menu state: {len(extents)} reset extents for {base:#x}')
        return next(iter(extents))
    extent=corpus.cached('unnamed arm32 menu active',scan)
    corpus.diagnostics.append(dict(symbol='unnamed menu_active',value=base+extent-4,
                                   state_base=base,extent=extent))
    return base+extent-4,dict(state_base=base,extent=extent,active_offset=extent-4)


def functions_with(corpus, mask, encoding, *, largest=0x2000):
    """Entries of the tracked functions whose first range holds an instruction word
    with this ARM encoding: a cheap necessary condition to test before decoding."""
    from .service_session import inspect
    for entry, row in sorted(inspect(corpus).functions.items()):
        low, high = (int(part, 16) for part in row['body_ranges'].split(',')[0].split('-'))
        size = high + 1 - low
        if low != entry or not 8 <= size <= largest:
            continue
        try:
            words = struct.unpack(f'<{size // 4}I', corpus.read(entry, size & ~3))
        except ValueError:
            continue
        if any(word & mask == encoding for word in words):
            yield entry


def verified_unnamed(corpus, name, probe, *, mask, encoding, largest=0x2000):
    """Run a named locator's check on every tracked function that holds the
    instruction it needs, for firmware whose family index carries no name for it.
    All accepted functions must agree on one value."""
    def scan():
        accepted = {}
        for entry in functions_with(corpus, mask, encoding, largest=largest):
            try:
                value, proof = probe(entry)
            except (ValueError, KeyError, IndexError):
                continue
            accepted.setdefault(value, dict(proof, functions=[]))['functions'].append(entry)
        if len(accepted) != 1:
            raise ValueError(f'Unnamed {name}: {len(accepted)} verified results')
        value, proof = next(iter(accepted.items()))
        corpus.diagnostics.append(dict(symbol='unnamed ' + name, value=value, **proof))
        return value, proof
    return corpus.cached('unnamed ' + name, scan)


def cursor(corpus):
    def probe(entry):
        constants = corpus.constants(entry, 0x28)
        if len(constants) != 1:
            raise ValueError('Menu node setter lacks one state base')
        return constants[0]['value'] + 8, dict(constant=constants[0], cursor_offset=8)
    try:
        return corpus.verified('menu_cursor_set_node', probe)
    except ValueError as error:
        if corpus.arch == 'aarch64' and '0 candidates' in str(error):
            return locate_aarch64_cursor(corpus)
        if getattr(corpus, 'entry', {}).get('id') == 'xa3-222':
            from .xa3_ui_state import menu_cursor as xa3_menu_cursor
            return xa3_menu_cursor(corpus)
        if getattr(corpus, 'entry', {}).get('id') == 'xt30-201':
            from .xt30_201_menu_state import menu_cursor
            return menu_cursor(corpus)
        if corpus.arch != 'arm32':
            raise
        try:
            return corpus.verified('menu_cursor_get_info', lambda entry: row_index(corpus, entry))
        except ValueError as fallback:
            processor=corpus.entry.get('generation',{}).get('processor')
            if processor=='X-Processor 4':
                return locate_arm32_cursor(corpus)
            if processor in ('EXR Processor', 'EXR Processor Pro'):
                # The X100 2.11 menu state has the same layout (base 0xf4a080).
                return locate_exrpro_cursor(corpus)
            if processor=='X-Processor Pro' and '0 candidates' in str(fallback):
                # The check needs LDR Rt, [Rn, Rm, LSL #3].
                return verified_unnamed(corpus, 'menu_cursor_get_info', lambda entry: row_index(corpus, entry),
                                        mask=0x0ff00ff0, encoding=0x07900180)
            raise ValueError(f'{error}; {fallback}') from None


def row_index(corpus, entry):
    """X-Processor Pro has no node setter: the cursor word at state + 8 indexes the
    {key, child} row list of the current table at state + 0. The row list is at
    table + 0x10 (X-T20, X-T2), or table + 0x14 where the table carries one extra
    leading word (X-H1 2.15); the reader's own load gives the offset."""
    start, end = corpus.function_at(entry)
    size = min(end - entry, 0x400) if start == entry else 0x80
    absolute = {ins.address: address for ins, address in corpus.load_references(entry, size)
                if ins.mnemonic == 'ldr'}
    origin, matches = {}, []
    for ins in corpus.instructions(entry, size):
        ops = ins.operands
        value = None
        if ins.mnemonic == 'ldr' and len(ops) == 2 and ops[1].type == ARM_OP_MEM:
            mem = ops[1].mem
            if ins.address in absolute:
                value = ('word', absolute[ins.address])
            elif not mem.index and mem.disp in (0x10, 0x14) and origin.get(mem.base, ('',))[0] == 'word':
                value = ('rows', origin[mem.base][1], mem.disp)
            elif (mem.index and mem.disp == 0 and ops[1].shift.type == ARM_SFT_LSL and ops[1].shift.value == 3
                    and origin.get(mem.base, ('',))[0] == 'rows'
                    and origin.get(mem.index) == ('word', origin[mem.base][1] + 8)):
                matches.append((origin[mem.base][1], ins.address, origin[mem.base][2]))
        for reg in ins.regs_access()[1]:
            origin.pop(reg, None)
        if ins.group(CS_GRP_CALL):
            origin.clear()
        if value is not None:
            origin[ops[0].reg] = value
    if len({base for base, _, _ in matches}) != 1:
        raise ValueError('Menu row reader lacks one current-table row list indexed by state + 8')
    if len({rows for _, _, rows in matches}) != 1:
        raise ValueError('Menu row reader loads the row list from more than one table offset')
    base, _, rows_offset = matches[0]
    return base + 8, dict(entry=entry, node_offset=0, cursor_offset=8, rows_offset=rows_offset,
                          row_loads=[address for _, address, _ in matches])


def inspect_pending_mode(corpus, entry, current=None, *, size=0x90, expected_width=None):
    """Check the bounded current/previous/pending stores at one nominated entry."""
    loaded={};copies=[];copy_widths={};cleared=set();proof=[]
    for ins,before,after in corpus.dataflow(entry,min(size,0x90)):
        # Straight-line register provenance ends at every control transfer,
        # including returns and conditional/indirect calls. Never inspect the
        # next function's stores after a leaf's BX LR or POP {..., PC}.
        if (any(ins.group(group) for group in (CS_GRP_CALL,CS_GRP_JUMP,CS_GRP_RET,CS_GRP_INT,CS_GRP_IRET))
                or any(ins.reg_name(reg)=='pc' for reg in ins.regs_access()[1])):
            break
        ops=ins.operands
        source=None
        widths={'ldr':4,'ldrb':1,'ldrh':2,'str':4,'strb':1,'strh':2}
        if (ins.mnemonic in widths and len(ops)==2 and ops[1].type==ARM_OP_MEM
                and not ops[1].shift.value):
            mem=ops[1].mem
            base=before.get(corpus.register(ins,mem.base))
            index=before.get(corpus.register(ins,mem.index)) if mem.index else (0,[])
            if base is not None and index is not None:
                address=base[0]+index[0]+mem.disp
                register=corpus.register(ins,ops[0].reg)
                if ins.mnemonic.startswith('ldr'):source=(register,address,widths[ins.mnemonic])
                else:
                    if register in loaded:
                        source_address,source_width=loaded[register]
                        copies.append((address,source_address))
                        copy_widths[(address,source_address)]=(source_width,widths[ins.mnemonic])
                    value=before.get(register)
                    if register in ('xzr','wzr') or value is not None and value[0]==0:
                        cleared.add((address,widths[ins.mnemonic]))
                proof.append(dict(address=ins.address,bytes=ins.bytes.hex()))
        for reg in ins.regs_access()[1]:loaded.pop(corpus.register(ins,reg),None)
        if source is not None:loaded[source[0]]=(source[1],source[2])
    candidates=set()
    for dest,src in copies:
        source_width,store_width=copy_widths[(dest,src)]
        if (current is not None and dest!=current) or source_width!=store_width:
            continue
        if expected_width is not None and source_width!=expected_width:
            continue
        if ((src,source_width) not in cleared or not 0<src-dest<=0x40
                or src%source_width):
            continue
        previous_copy=any(source==dest and copy_widths[(other_dest,source)]==(source_width,source_width)
                          for other_dest,source in copies)
        if previous_copy:
            candidates.add((dest,src,source_width))
    if len(candidates)!=1:
        raise ValueError('Mode commit lacks checked current/previous/pending copies and a pending clear')
    current_mode,pending_mode,width=next(iter(candidates))
    return pending_mode,dict(commit=entry,current_mode=current_mode,width=width,copies=copies,proof=proof)


def locate_pending_mode(corpus, current=None, *, expected_width=None):
    """Locate a unique checked commit using tracked function boundaries."""
    from .service_session import inspect
    found = {}
    view = inspect(corpus)
    for entry, row in sorted(view.functions.items()):
        try:
            # A discontiguous function may contain data or another function
            # between its ranges. Only its entry's contiguous prefix is eligible.
            low, high = (int(part,16) for part in row['body_ranges'].split(',')[0].split('-'))
            if low!=entry or high<low:
                raise ValueError('Mode commit lacks a tracked contiguous entry range')
            value, proof = inspect_pending_mode(corpus, entry, current, size=high+1-entry,
                                                expected_width=expected_width)
        except (ValueError, KeyError, IndexError):
            continue
        found[entry] = (value, proof)
    if len(found) != 1:
        raise ValueError(f'Native mode commit: {len(found)} verified entries')
    return next(iter(found.values()))


def _xt30_current_mode_commit(corpus):
    return corpus.cached('xt30 current mode byte commit',
                         lambda: locate_pending_mode(corpus, expected_width=1))


def pending_mode(corpus):
    """Find the field copied into current mode and then cleared by its commit."""
    if corpus.entry.get('id') == 'xa3-222':
        from .xa3_ui_state import pending_mode as xa3_pending_mode
        return xa3_pending_mode(corpus)
    current = ui_mode(corpus)[0]
    symbol = 'ui_commit_mode_change' if corpus.arch == 'aarch64' else 'ui_commit_pending_frame_mode'
    try:
        return corpus.verified(symbol, lambda entry: inspect_pending_mode(corpus, entry, current))
    except ValueError as error:
        if corpus.arch == 'aarch64' and '0 candidates' in str(error):
            current, proof = locate_aarch64_commit(corpus)
            if current != ui_mode(corpus)[0]:
                raise ValueError('Unnamed mode commit disagrees with the current-mode word')
            return current + 12, dict(proof, current_mode=current)
        if corpus.entry['id'] not in ('xt30-201', 'xt30ii-204'):
            processor = corpus.entry.get('generation',{}).get('processor')
            if (processor in ('X-Processor 4','EXR Processor','EXR Processor Pro')
                    or processor == 'X-Processor Pro' and '0 candidates' in str(error)):
                return corpus.cached(f'mode commit of {current:#x}',lambda:locate_pending_mode(corpus,current))
            raise
        return _xt30_current_mode_commit(corpus)
