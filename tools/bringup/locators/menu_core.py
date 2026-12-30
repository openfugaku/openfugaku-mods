"""Recover checked stock menu enums from instruction and string shapes.

The enum walker depends only on mapped bytes and address aliases. Menu layout,
settings and control locators import these helpers without importing the full
menu layout locator and its unrelated resource and scene dependencies.
"""
from collections import OrderedDict
from copy import deepcopy
import hashlib
import re
import struct
import threading


# The native UILIB part-name chain spans more than 64 KiB, including pools.
MAX_ENUM_BYTES = 0x20000
_ENUM_NAMES = OrderedDict()
_ENUM_NAMES_LOCK = threading.Lock()
# Named menus by their UI_MENU_KIND entries; a menu kind is the menu's root id.
MENU_ROLE_KINDS = dict(shooting='UI_MENU_KIND_REC', setup='UI_MENU_KIND_SETUP',
                       playback='UI_MENU_KIND_PLAY', button_dial='UI_MENU_KIND_SETUP_BUTTON_SETTING',
                       save_data='UI_MENU_KIND_SETUP_SAVE', edit_quick_menu='UI_MENU_KIND_SETUP_Q_SET',
                       quick_menu='UI_MENU_KIND_QUICK')
# Checked frame-pointer string returns, including the XP4 ADD/POP form.
ENUM_EXITS = ([('add','sp, fp, #0'),('ldm','sp!, {fp}'),('bx','lr')],
              [('add','sp, fp, #0'),('pop','{fp}'),('bx','lr')],
              [('sub','sp, fp, #0'),('pop','{fp}'),('bx','lr')])


def digest(data):
    return hashlib.sha256(data).hexdigest()


def witness(corpus, address, size):
    return dict(unit=corpus.unit, address=address, size=size,
                sha256=digest(corpus.read(address, size)))


def require(code, *patterns):
    """Check complete operands, including registers, conditions and offsets."""
    text='\n'.join(i.mnemonic+' '+i.op_str for i in code)
    for pattern in patterns:
        if re.search(pattern, text, re.MULTILINE) is None:
            raise ValueError('Missing instruction contract: '+pattern)


def materialized(code):
    """MOVW/MOVT pairs, including predicated pairs, without merging conditions."""
    pending={}
    for ins in code:
        ops=ins.operands
        if (re.fullmatch(r'movw?(eq|ne|hs|lo|mi|pl|vs|vc|hi|ls|ge|lt|gt|le)?',ins.mnemonic)
                and len(ops)==2 and ops[1].type==2 and 0<=ops[1].imm<=0xffff):
            condition=ins.mnemonic[4:] if ins.mnemonic.startswith('movw') else ins.mnemonic[3:]
            pending[(ops[0].reg,condition)]=(ops[1].imm,ins.address)
        elif ins.mnemonic.startswith('movt'):
            low=pending.pop((ops[0].reg,ins.mnemonic[4:]),None)
            if low is not None:
                yield dict(value=low[0] | ops[1].imm<<16, register=ins.reg_name(ops[0].reg),
                           condition=ins.mnemonic[4:], sites=[low[1],ins.address])
        else:
            for reg in ins.regs_access()[1]:
                for key in list(pending):
                    if key[0]==reg:pending.pop(key)


def cstring(corpus, address):
    raw=bytearray()
    for offset in range(160):
        value=corpus.read(address+offset,1)[0]
        if not value:return raw.decode('ascii')
        if not 32<=value<127:raise ValueError('Not an ASCII enum name')
        raw.append(value)
    raise ValueError('Unterminated enum name')


def enum_exit(corpus, address):
    """True when `address` starts a checked frame-pointer return."""
    try:tail=corpus.instructions(address,12)
    except ValueError:return False
    return [(i.mnemonic,i.op_str) for i in tail] in ENUM_EXITS


def enum_block(corpus, block):
    """An out-of-line string return: MOVW/MOVT r0, then a branch to or fallthrough into the exit.

    Returns (pointer, exit, size).
    """
    code=corpus.instructions(block,12)
    if (len(code)<2 or (code[0].mnemonic,code[1].mnemonic)!=('movw','movt')
            or not code[0].op_str.startswith('r0, ') or not code[1].op_str.startswith('r0, ')):
        raise ValueError('Not an out-of-line string return')
    pointer=code[0].operands[1].imm | code[1].operands[1].imm<<16
    if enum_exit(corpus,block+8):return pointer,block+8,8
    if len(code)==3 and code[2].mnemonic=='b' and code[2].operands[0].type==2:
        return pointer,code[2].operands[0].imm,12
    raise ValueError('Out-of-line string return lacks its exit')


def enum_case(corpus, address, constants=None, *, nominate=False):
    """Recognize a comparison/conditional string return, not nearby strings."""
    code=corpus.instructions(address,32)
    if len(code)<3 or code[0].mnemonic!='cmp' or code[0].op_str.split(',')[0]!='r0':
        raise ValueError('Not an enum comparison')
    operand=code[0].operands[1]
    if operand.type==2:key=operand.imm
    elif (operand.type==1 and not operand.shift.value
          and operand.reg in (constants or {})):key=constants[operand.reg]
    elif nominate and operand.type==1:key=None
    else:raise ValueError('Enum key is not a checked constant')
    exit=None
    if ([(i.mnemonic,i.op_str) for i in code[3:5]]==[('moveq','r0, r3'),('movne','r0, #0')]
            and code[1].mnemonic=='movw' and code[2].mnemonic=='movt'
            and code[1].op_str.startswith('r3, ') and code[2].op_str.startswith('r3, ')):
        pointer=code[1].operands[1].imm | code[2].operands[1].imm<<16
        branch=None;size=20
        if code[5].mnemonic=='b' and code[5].operands[0].type==2:
            exit=code[5].operands[0].imm;size=24
    elif code[1].mnemonic=='ldreq' and code[1].reg_name(code[1].operands[0].reg)=='r0':
        mem=code[1].operands[1].mem
        if code[1].reg_name(mem.base)!='pc' or mem.index:raise ValueError('Not a literal string return')
        literal=code[1].address+8+mem.disp
        pointer=corpus.words(literal,1)[0]
        branch=code[2]
        size=12
    elif (code[1].mnemonic=='movweq' and code[2].mnemonic=='movteq'
          and code[1].op_str.startswith('r0, ') and code[2].op_str.startswith('r0, ')):
        pointer=code[1].operands[1].imm | code[2].operands[1].imm<<16
        branch=code[3]
        size=16
    elif code[1].mnemonic=='beq' and code[1].operands[0].type==2:
        # X-Processor Pro: the equal path branches to an out-of-line return.
        pointer,exit,_=enum_block(corpus,code[1].operands[0].imm)
        branch=None;size=8
    elif ([(i.mnemonic,i.op_str) for i in code[2:3]]==[('movne','r0, #0')]
          and code[1].mnemonic=='moveq' and len(code[1].operands)==2
          and code[1].operands[0].type==1 and code[1].reg_name(code[1].operands[0].reg)=='r0'
          and code[1].operands[1].type==1 and not code[1].operands[1].shift.value):
        # X-Processor Pro's last case: the string was built in a checked
        # temporary before the comparison.
        if code[1].operands[1].reg not in (constants or {}):
            raise ValueError('Enum string register is not a checked constant')
        pointer=constants[code[1].operands[1].reg]
        branch=code[2];size=12
        if len(code)>3 and code[3].mnemonic=='b' and code[3].operands[0].type==2:
            # Both paths branch to the exit after the default null return.
            exit=code[3].operands[0].imm;size=16
    else:raise ValueError('Not a checked conditional string return')
    if exit is not None:pass
    elif branch is None:exit=address+size
    elif (branch.mnemonic,branch.op_str)==('movne','r0, #0'):exit=branch.address+4
    elif branch.mnemonic=='beq':exit=branch.operands[0].imm
    else:raise ValueError('String return lacks equality exit')
    if not enum_exit(corpus,exit):
        raise ValueError('Enum exit does not return its string unchanged')
    return key,cstring(corpus,pointer),exit,size


def enum_chain(corpus, entry, exit):
    """Follow the complete nonmatching path, including register-built keys.

    Predicated string returns leave the input and scalar temporaries unchanged
    on this path. Only checked constant operations and forward literal-pool
    skips may occur between comparisons; unknown writes and calls refuse.
    """
    if not 0<exit-entry<=MAX_ENUM_BYTES:raise ValueError('Unbounded enum chain')
    # Out-of-line returns sit between the chain and its exit; the walk ends
    # at the default return and never enters them.
    prologue=corpus.instructions(entry,8)
    if [(i.mnemonic,i.op_str) for i in prologue]!=[
            ('str','fp, [sp, #-4]!'),('add','fp, sp, #0')]:
        raise ValueError('Enum chain lacks its checked frame')
    constants={};cases={};proof=[];visited=set();pc=entry+8
    def temporary(ins, operand):
        return operand.type==1 and ins.reg_name(operand.reg) in {
            'r1','r2','r3','r4','r5','r6','r7','r8','r9','r10','ip'}
    while pc<exit:
        if pc in visited:raise ValueError('Enum chain revisits code')
        visited.add(pc)
        code=corpus.instructions(pc,4)
        if len(code)!=1:raise ValueError('Enum chain has undecodable code')
        ins=code[0];ops=ins.operands;mnemonic=ins.mnemonic
        if mnemonic=='cmp':
            key,name,end,size=enum_case(corpus,pc,constants)
            if end!=exit:raise ValueError('Enum cases have different exits')
            if key in cases.values() or name in cases:raise ValueError('Ambiguous enum cases')
            cases[name]=key;proof.append(witness(corpus,pc,size))
            body=corpus.instructions(pc,size)
            if body[1].mnemonic=='beq' and size==8:
                block=body[1].operands[0].imm
                _,_,block_size=enum_block(corpus,block)
                proof.append(witness(corpus,block,block_size))
            pc+=size
            if body[-1].mnemonic=='b':pc=end  # the default return's branch to the exit
            if pc==exit and ('movne','r0, #0') not in [(i.mnemonic,i.op_str) for i in body]:
                raise ValueError('Enum chain lacks its default null return')
            continue
        if (mnemonic,ins.op_str)==('mov','r0, #0') and pc+4==exit:
            pc=exit;break
        if mnemonic=='b' and len(ops)==1 and ops[0].type==2:
            target=ops[0].imm
            if not pc<target<exit or target%4:raise ValueError('Enum chain has an invalid forward skip')
            pc=target;continue
        value=None
        if len(ops)==2 and temporary(ins,ops[0]) and not ops[1].shift.value:
            if mnemonic in ('mov','movw'):
                if ops[1].type==2:value=ops[1].imm
                elif ops[1].type==1:value=constants.get(ops[1].reg)
            elif mnemonic=='movt' and ops[1].type==2 and ops[0].reg in constants:
                value=constants[ops[0].reg]&0xffff | ops[1].imm<<16
            elif mnemonic=='ldr' and ops[1].type==3:
                mem=ops[1].mem
                if ins.reg_name(mem.base)=='pc' and not mem.index and not ins.writeback:
                    value=corpus.words(pc+8+mem.disp,1)[0]
        elif (mnemonic in ('add','sub') and len(ops)==3 and temporary(ins,ops[0])
              and ops[1].type==1 and ops[1].reg in constants
              and ops[2].type==2 and not ops[2].shift.value):
            value=constants[ops[1].reg]+(ops[2].imm if mnemonic=='add' else -ops[2].imm)
        if value is None:raise ValueError(f'Unchecked enum instruction at {pc:#x}: {mnemonic} {ins.op_str}')
        constants[ops[0].reg]=value&0xffffffff;pc+=4
    if pc!=exit or len(cases)<2:raise ValueError('Incomplete enum chain')
    return cases,dict(entry=entry,exit=exit,cases=proof,
                      function=witness(corpus,entry,exit+12-entry))


def equal_branches(corpus, block):
    """Comparisons whose BEQ, within an enum's reach before `block`, targets it."""
    sites=[]
    for start in range(max(0,block-MAX_ENUM_BYTES),block,0x1000):
        size=min(0x1000,block-start)
        try:words=corpus.words(start,size//4)
        except ValueError:continue
        for index,word in enumerate(words):
            if word&0xff000000!=0x0a000000:continue
            address=start+index*4
            if address+8+(((word&0xffffff)^0x800000)-0x800000)*4==block:
                sites.append(address-4)
    return sites


# AArch64 (X-Processor 5) enum string functions are leaf compare chains: a
# `cbz w0` guard to the zero case (absent when keys start above zero), then
# `cmp w0, #k` (or `mov wN, #k ; cmp w0, wN`) and `b.eq` per case, a final `adrp x1 ; add x1 ; cmp ; csel x0, x1, xzr,
# eq ; b ret`, the zero case and the shared `ret`. Each case returns its string
# through `adrp x0 ; add x0` and that `ret`.
A64_KEY_BOUND = 0x10000


def a64_block_pointer(view, address, register):
    """The checked ADRP/ADD string address materialized into ``register``."""
    code = view.instructions(address, 8)
    if (len(code) != 2 or code[0].mnemonic != 'adrp' or code[1].mnemonic != 'add'
            or code[0].op_str.split(',')[0] != register
            or code[1].op_str.split(', ')[:2] != [register, register]
            or code[1].operands[2].type != 2):
        raise ValueError('String return lacks an ADRP/ADD pointer')
    return code[0].operands[1].imm + code[1].operands[2].imm


def a64_comparison_key(view, ins, pc):
    """Read a bounded key from ``cmp w0, ...`` and its optional constant load."""
    if ins.mnemonic != 'cmp' or ins.op_str.split(',')[0] != 'w0':
        raise ValueError('Enum chain lacks a CMP against w0')
    operand = ins.operands[1]
    if operand.type == 2:
        value = operand.imm << operand.shift.value
        if 0 <= value < A64_KEY_BOUND:
            return value
        raise ValueError('Enum key is outside the supported range')
    if operand.type != 1:
        raise ValueError('Enum comparison has no bounded key')
    register = ins.reg_name(operand.reg)
    if not register.startswith('w') or register == 'w0':
        raise ValueError('Enum comparison uses an unexpected register')
    setup = view.instructions(pc - 4, 4)
    if len(setup) != 1:
        raise ValueError('Enum constant has no instruction')
    setup = setup[0]
    if (setup.mnemonic not in ('mov', 'movz')
            or setup.op_str.split(',')[0] != register
            or setup.operands[1].type != 2):
        raise ValueError('Enum constant is not a checked MOV/MOVZ')
    value = setup.operands[1].imm << setup.operands[1].shift.value
    if 0 <= value < A64_KEY_BOUND:
        return value
    raise ValueError('Enum key is outside the supported range')


def a64_case_name(view, target, end):
    """Read the name from an out-of-line case return and check its exit."""
    pointer = a64_block_pointer(view, target, 'x0')
    if target + 8 != end:
        branch = view.instructions(target + 8, 4)
        if (len(branch) != 1 or branch[0].mnemonic != 'b'
                or branch[0].operands[0].imm != end):
            raise ValueError('Enum cases have different returns')
    return cstring(view, pointer)


def a64_guard(view, pc, word):
    """(end, zero block) of a `cbz w0` guard whose zero case returns a string."""
    if word & 0xff00001f != 0x34000000:  # CBZ Wt, Rt == 0
        return None
    immediate = (word >> 5) & 0x7ffff
    zero_block = pc + ((immediate ^ 0x40000) - 0x40000) * 4
    try:
        code = view.instructions(zero_block, 12)
        if len(code) < 3 or code[0].mnemonic != 'adrp' or code[1].mnemonic != 'add':
            return None
        a64_block_pointer(view, zero_block, 'x0')
        if (code[2].mnemonic, code[2].op_str) == ('ret', ''):
            return zero_block + 8, zero_block
        if code[2].mnemonic == 'b' and code[2].operands[0].type == 2:
            end = code[2].operands[0].imm
            if [(i.mnemonic, i.op_str) for i in view.instructions(end, 4)] == [('ret', '')]:
                return end, zero_block
    except (ValueError, IndexError):
        pass
    return None


def a64_unguarded(view, pc):
    """The shared return of a chain without a zero case that starts at ``pc``:
    its first comparison branches to the case block just before that return,
    and the previous instruction ends another function."""
    try:
        first = view.instructions(pc, 4)
        if len(first) != 1 or first[0].mnemonic not in ('cmp', 'mov', 'movz'):
            return None
        cmp_pc = pc if first[0].mnemonic == 'cmp' else pc + 4
        a64_comparison_key(view, view.instructions(cmp_pc, 4)[0], cmp_pc)
        branch = view.instructions(cmp_pc + 4, 4)
        if len(branch) != 1 or branch[0].mnemonic != 'b.eq':
            return None
        block = branch[0].operands[0].imm
        a64_block_pointer(view, block, 'x0')
        if [(i.mnemonic, i.op_str) for i in view.instructions(block + 8, 4)] != [('ret', '')]:
            return None
        before = view.instructions(pc - 4, 4)
        if len(before) != 1 or before[0].mnemonic not in ('ret', 'b'):
            return None
        return block + 8
    except (ValueError, IndexError):
        return None


def a64_chain(view, entry, end, zero_block):
    """Every case of the chain at ``entry``, through its final CSEL case.
    ``zero_block`` is the zero case a CBZ guard at ``entry`` reaches, or None
    when ``entry`` is the first comparison."""
    cases = {}
    pc = entry + 4 if zero_block is not None else entry
    final = False
    case_ends = [end + 4, entry + 4]
    for _ in range(A64_KEY_BOUND):
        if pc >= end:
            break
        try:
            final_pointer = a64_block_pointer(view, pc, 'x1')
        except ValueError:
            final_pointer = None
        if final_pointer is not None:
            name = cstring(view, final_pointer)
            first = view.instructions(pc + 8, 4)
            if len(first) != 1:
                raise ValueError('Final enum case is truncated')
            if first[0].mnemonic in ('mov', 'movz'):
                cmp_ins = view.instructions(pc + 12, 4)
                if len(cmp_ins) != 1:
                    raise ValueError('Final enum case is truncated')
                key = a64_comparison_key(view, cmp_ins[0], pc + 12)
                cmp_pc = pc + 12
            else:
                key = a64_comparison_key(view, first[0], pc + 8)
                cmp_pc = pc + 8
            if key in cases.values() or name in cases:
                raise ValueError('Duplicate final enum name or key')
            csel = view.instructions(cmp_pc + 4, 4)
            branch = view.instructions(cmp_pc + 8, 4)
            if (len(csel) != 1 or (csel[0].mnemonic, csel[0].op_str)
                    != ('csel', 'x0, x1, xzr, eq')):
                raise ValueError('Final enum case lacks its checked CSEL')
            if (len(branch) != 1 or (branch[0].mnemonic, branch[0].op_str)
                    != ('b', f'#{end:#x}')):
                raise ValueError('Final enum case lacks its common return')
            if cmp_pc + 12 != end - 8:
                raise ValueError('Final enum case does not precede the zero return')
            cases[name] = key
            final = True
            pc = end
            break

        ins = view.instructions(pc, 4)
        if len(ins) != 1:
            raise ValueError('Enum chain has undecodable code')
        ins = ins[0]
        if ins.mnemonic == 'cmp':
            key = a64_comparison_key(view, ins, pc)
            cmp_pc = pc
        elif (ins.mnemonic in ('mov', 'movz') and len(ins.operands) == 2
              and ins.operands[1].type == 2):
            following = view.instructions(pc + 4, 4)
            if len(following) != 1:
                raise ValueError('Enum constant has no comparison')
            key = a64_comparison_key(view, following[0], pc + 4)
            cmp_pc = pc + 4
        else:
            raise ValueError(f'Unexpected enum instruction at {pc:#x}: '
                             f'{ins.mnemonic} {ins.op_str}')
        branch = view.instructions(cmp_pc + 4, 4)
        if len(branch) != 1 or branch[0].mnemonic != 'b.eq':
            raise ValueError(f'Enum case at {pc:#x} lacks a conditional branch at '
                             f'{cmp_pc + 4:#x}: {ins.mnemonic} {ins.op_str}')
        target = branch[0].operands[0].imm
        name = a64_case_name(view, target, end)
        if name in cases or key in cases.values():
            raise ValueError('Duplicate enum name or key')
        cases[name] = key
        case_ends.append(target + 12)
        pc = cmp_pc + 8
    if not final or pc != end:
        raise ValueError('Enum chain did not consume its final case')
    if zero_block is not None:
        zero_name = cstring(view, a64_block_pointer(view, zero_block, 'x0'))
        if zero_name in cases or 0 in cases.values():
            raise ValueError('Enum chain zero case repeats a case')
        cases[zero_name] = 0
    if len(cases) < 2:
        raise ValueError('Enum chain is incomplete')
    high = max(case_ends)
    return cases, dict(entry=entry, exit=end, function=witness(view, entry, high - entry))


def a64_enum_names(view, anchor):
    """`enum_names` for AArch64: guards within reach of the anchor's string
    loads, each proved by walking its whole chain."""
    guards = set()
    for pointer in view.strings(anchor):
        for register in (0, 1):
            add = 0x91000000 | (pointer & 0xfff) << 10 | register << 5 | register
            for site in view.patterns(struct.pack('<I', add)):
                try:
                    if a64_block_pointer(view, site - 4, f'x{register}') != pointer:
                        continue
                except (ValueError, IndexError):
                    continue
                for start in range(max(0, site - MAX_ENUM_BYTES), site, 0x1000):
                    try:
                        words = view.words(start, min(0x1000, site - start) // 4)
                    except ValueError:
                        continue
                    for index, word in enumerate(words):
                        pc = start + index * 4
                        found = a64_guard(view, pc, word)
                        if found is not None:
                            guards.add((pc, *found))
                        elif word & 0xff00001f == 0x54000000:  # B.EQ: a first comparison?
                            for entry in (pc - 4, pc - 8):
                                end = a64_unguarded(view, entry)
                                if end is not None:
                                    guards.add((entry, end, None))
    accepted = {}
    for guard, end, zero_block in sorted(guards, key=lambda item: item[:2]):
        try:
            cases, proof = a64_chain(view, guard, end, zero_block)
        except (ValueError, IndexError):
            continue
        if anchor in cases:
            accepted[guard] = (cases, dict(anchor=anchor, **proof))
    if len(accepted) != 1:
        raise ValueError(f'{anchor}: {len(accepted)} verified enum chains')
    return next(iter(accepted.values()))


def enum_names(corpus, anchor):
    """Recover an enum through its own string returns, including unanalysed code.

    Some frozen exports omit these literal-heavy functions altogether. Literal
    references and MOVW/MOVT pairs locate candidates; the common return and every
    comparison are checked directly instead of trusting function boundaries.
    AArch64 bodies use their own compare-chain shape (a64_enum_names).
    """
    def locate():
        # Enum recovery depends only on mapped bytes and address aliases.
        # Separate generators use independent Corpus objects over those same bytes.
        identity = tuple(corpus.regions), tuple(corpus.aliases), anchor
        with _ENUM_NAMES_LOCK:
            cached = _ENUM_NAMES.get(identity)
        if cached is not None:
            result, diagnostic = deepcopy(cached)
            corpus.diagnostics.append(diagnostic)
            return result

        def publish(result, proof):
            diagnostic = dict(locator='menu_layout.enum_names',**proof)
            with _ENUM_NAMES_LOCK:
                if len(_ENUM_NAMES) >= 8:
                    _ENUM_NAMES.popitem(last=False)
                _ENUM_NAMES[identity] = deepcopy((result, diagnostic))
            corpus.diagnostics.append(diagnostic)
            return result

        if getattr(corpus, 'arch', None) == 'aarch64':
            return publish(*a64_enum_names(corpus, anchor))
        p=corpus
        sites=set()
        for pointer in p.strings(anchor):
            for literal in p.patterns(struct.pack('<I',pointer)):
                for address in range(max(0,literal-4104),literal+4100,4):
                    try:word=corpus.words(address,1)[0]
                    except ValueError:continue
                    if word & 0x0f7ff000 != 0x051f0000:continue
                    target=address+8+(word&4095)*(1 if word&0x800000 else -1)
                    if target==literal:sites.add(address-4)
            # Conditional MOVW is not found by Inspection.immediate_sites.
            low=pointer & 0xffff
            for reg in range(1):  # the checked enum ABI returns its string in r0
                word=0x03000000 | (low&0xf000)<<4 | (low&0xfff) | reg<<12
                for address in p.patterns(struct.pack('<I',word)):
                    sites.add(address-4)
                # An out-of-line return (X-Processor Pro) is reached by the
                # BEQ of its comparison; nominate that comparison.
                for block in p.patterns(struct.pack('<I',word|0xe0000000)):
                    sites.update(equal_branches(corpus,block))
        accepted={}
        for site in sites:
            # A CMP against an incremented key register can nominate a string
            # return without knowing that key locally. The full chain below
            # must still prove its value from the actual function entry.
            try:key,text,exit,size=enum_case(corpus,site,nominate=True)
            except ValueError:continue
            if text!=anchor:continue
            # Walk from the actual frame through every comparison to its default
            # return. Scanning isolated immediate comparisons silently lost keys.
            for entry in p.patterns(struct.pack('<II',0xe52db004,0xe28db000)):
                if not max(0,site-MAX_ENUM_BYTES)<=entry<site:continue
                try:cases,proof=enum_chain(corpus,entry,exit)
                except (ValueError,IndexError):continue
                if anchor not in cases or key is not None and cases[anchor]!=key:continue
                if not any(case['address']==site for case in proof['cases']):continue
                accepted[entry]=(cases,dict(anchor=anchor,**proof))
        if len(accepted)!=1:raise ValueError(f'{anchor}: {len(accepted)} verified enum chains')
        return publish(*next(iter(accepted.values())))
    return corpus.cached('menu enum '+anchor,locate)
