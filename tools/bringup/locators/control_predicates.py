"""Checked scanner observations and ADC predicates; metadata for host inputs only."""
import hashlib
import struct
from collections.abc import Callable
from typing import NamedTuple

from tools.code_shape import Shape, matches

from .service_session import inspect


def movw_immediate(word):
    return (word&0xfff)|((word>>4)&0xf000)


def arm_call(address, word):
    if word >> 24 != 0xeb:
        raise ValueError('Expected an unconditional ARM call')
    displacement = ((word & 0xffffff) ^ 0x800000) - 0x800000
    return address + 8 + displacement * 4


def callback_extent(corpus,entry):
    """Bounded reachable instructions, including return blocks after RET."""
    from .service_session import control_edges
    pending,seen = [entry],set()
    while pending:
        pc = pending.pop()
        if pc in seen:continue
        if not entry <= pc < entry+0x400:
            raise ValueError('Input callback branches outside its inspection window')
        ins = corpus.instructions(pc,4)
        if len(ins) != 1:raise ValueError('Undecodable input callback')
        seen.add(pc)
        pending.extend(control_edges(ins)[pc])
    return max(seen)+4-entry


def scanner_observer(corpus,scan):
    """Locate a passive stable-key read; its offset is host observation data."""
    if corpus.arch != 'arm32' or scan['stride'] not in (28,32):return None
    if scan['stride']==32:
        expected=Shape(15, (2, 5, 6), 'c365376c6e471ebdbd2d04919c13835a871a0ada5b0859cf0d23d1a760efe357')
        stable=25
    else:
        expected=Shape(16, (2, 5, 6), 'b8c5b871f1d1f0c2b7df8fc603bb6f573ecd8816c71669c0d494eaf796791302')
        stable=21
    found=[];view=inspect(corpus)
    candidates = {r['function'] for r in view.incoming(scan['lookup']) if r['function'] is not None}
    if not candidates:
        # Without an exported xref table, derive the same candidates from
        # the observer's BL at +8. The entire routine is checked below.
        candidates = {site - 8 for site in corpus.direct_call_sites(scan['lookup'])}
    for entry in candidates:
        try:
            size=len(expected)*4
            raw=corpus.read(entry,size);words=struct.unpack('<'+'I'*len(expected),raw)
            if not matches(expected, words):continue
            if arm_call(entry+8,words[2]) != scan['lookup']:continue
            if words[5]&0xfff0f000 != 0xe3003000 or words[6]&0xfff0f000 != 0xe3403000:continue
            if movw_immediate(words[5])|movw_immediate(words[6])<<16 != scan['base']:continue
            found.append(dict(stable_offset=stable,reader=entry,size=size,sha256=hashlib.sha256(raw).hexdigest()))
        except (ValueError,KeyError):continue
    return found[0] if len(found)==1 else None


def calibration_reader(corpus,entry):
    """Prove LE u16 reads within an unchanged configuration-offset domain."""
    def checked(address,pattern):
        raw=corpus.read(address,len(pattern)*4);words=struct.unpack('<'+'I'*len(pattern),raw)
        if not matches(pattern, words):
            raise ValueError('Unrecognized calibration reader')
        return words,dict(address=address,size=len(raw),sha256=hashlib.sha256(raw).hexdigest())
    if struct.unpack('<I', corpus.read(entry+8, 4))[0] == 0xe1a05000:
        word, word_proof = checked(entry, Shape(10, (3, 6), '5558905776ab532448856d5e1bb41e078e1b56fc3dfb4d1de70dcf6b6cbc5c68'))
        byte = arm_call(entry+12, word[3])
        if arm_call(entry+24, word[6]) != byte:
            raise ValueError('Calibration u16 reads use different byte readers')
        words, byte_proof = checked(byte, (0xe92d4830,0xe28db00c,None,None,
            0xe5934000,None,0xe7d40000,0xe8bd8830))
        if words[2]&0xfff0f000 != 0xe3003000 or words[3]&0xfff0f000 != 0xe3403000:
            raise ValueError('Calibration byte reader lacks its base-pointer address')
        pointer = movw_immediate(words[2]) | movw_immediate(words[3]) << 16
        remap = arm_call(byte+20, words[5])
        # An alternate remap also leaves every u16 offset unchanged. Check
        # the decoded comparisons, two bypass branches and shared diagnostic.
        decoded = corpus.instructions(remap, 64)
        semantic = {
            0: ('push', '{r4, r5, fp, lr}'), 1: ('add', 'fp, sp, #0xc'),
            2: ('mov', 'r4, r0'), 3: ('sub', 'r3, r0, #0x720000'),
            4: ('cmp', 'r3, #0x21800'), 6: ('sub', 'r2, r0, #0x760000'),
            7: ('movw', 'r3, #0xffbf'), 8: ('movt', 'r3, #2'),
            9: ('cmp', 'r2, r3'), 14: ('mov', 'r0, r4'),
            15: ('pop', '{r4, r5, fp, pc}')}
        def branch(index, operation, target=None):
            ins = decoded[index]
            return (ins.mnemonic == operation and len(ins.operands) == 1 and
                    ins.operands[0].type == 2 and
                    (target is None or ins.operands[0].imm == target))
        if (len(decoded) == 16 and
                all((decoded[n].mnemonic, decoded[n].op_str) == want for n, want in semantic.items()) and
                branch(5, 'blo', remap + 52) and branch(10, 'bhi', remap + 56) and
                branch(12, 'b', remap + 56) and branch(11, 'bl') and branch(13, 'bl')):
            if decoded[11].operands[0].imm != decoded[13].operands[0].imm:
                raise ValueError('Calibration offset gates call different diagnostics')
            raw = corpus.read(remap, 64)
            gate_proof = dict(address=remap, size=64, sha256=hashlib.sha256(raw).hexdigest())
            return dict(reader=entry, location=dict(kind='pointer', address=pointer),
                        offset_limit=0x10000,
                        proof=dict(word=word_proof, byte=byte_proof, offsets=[gate_proof]))
        gate, gate_proof = checked(remap, Shape(18, (13, 15), '68c557d4d24808e4c2073554a23ec319a10cb64e3c934413e7c72f34af223b31'))
        if arm_call(remap+52, gate[13]) != arm_call(remap+60, gate[15]):
            raise ValueError('Calibration offset gates call different diagnostics')
        # For offsets [0, 0x420000), both unsigned subtractions exceed
        # their bounds. Both branches bypass the diagnostic calls and reach
        # MOV r0,r4 / POP. The second byte must remain in this domain too.
        return dict(reader=entry, location=dict(kind='pointer', address=pointer),
                    offset_limit=0x420000,
                    proof=dict(word=word_proof,byte=byte_proof,offsets=[gate_proof]))
    word,word_proof=checked(entry,Shape(10, (3, 6), '99b76f79e3e940334b5c1232eb1e5538758d7f473a8c92ebf9df03091c65dc33'))
    wrapper=arm_call(entry+12,word[3])
    if arm_call(entry+24,word[6])!=wrapper:raise ValueError('Calibration u16 reads use different byte readers')
    direct_pattern=(0xe52db004,0xe28db000,None,None,0xe5933000,
                    0xe7d30000,0xe28bd000,0xe8bd0800,0xe12fff1e)
    direct=struct.unpack('<9I',corpus.read(wrapper,36))
    if matches(direct_pattern, direct):
        from .control_interfaces import address_pair,proof
        pointer=address_pair(corpus,wrapper+8,3)
        return dict(reader=entry,location=dict(kind='pointer',address=pointer),
                    proof=dict(word=word_proof,byte=proof(corpus,wrapper,36)))
    words,wrapper_proof=checked(wrapper,(0xe92d4800,0xe28db004,None,0xe8bd8800))
    byte=arm_call(wrapper+8,words[2])
    words,byte_proof=checked(byte,(0xe92d4818,0xe28db00c,None,None,0xe5934000,None,0xe7d40000,0xe8bd8818))
    if words[2]&0xfff0f000 != 0xe3003000 or words[3]&0xfff0f000 != 0xe3403000:
        raise ValueError('Calibration byte reader lacks its base-pointer address')
    pointer=movw_immediate(words[2])|movw_immediate(words[3])<<16
    remap=arm_call(byte+20,words[5])
    if struct.unpack('<I', corpus.read(remap+12, 4))[0] == 0xe240283e:
        # X-T10: banks at 0x3e0000 and 0x400000. For offsets below 0x3e0000
        # both unsigned subtractions exceed their bounds, and the second
        # branch reaches the POP with r0 unchanged.
        _,first=checked(remap,Shape(8, (), 'a3e040cf7291568b40df8060fb56aa0499d25b2a1d8a4dcf48aac7ec0a114765'))
        _,second=checked(remap+0x40,(0xe2403501,0xe3530cfd,0x2a00000e))
        _,end=checked(remap+0x88,(0xe8bd8818,))
        return dict(reader=entry,location=dict(kind='pointer',address=pointer),
            offset_limit=0x3e0000,
            proof=dict(word=word_proof,wrapper=wrapper_proof,byte=byte_proof,offsets=[first,second,end]))
    # For every u16 offset (and offset+1), unsigned subtraction takes both
    # checked branches directly to the unchanged-r0 return. Other domains are
    # deliberately outside this calibration-reader proof.
    _,first=checked(remap,(0xe92d4818,0xe28db00c,0xe1a04000,0xe2403a19,0xe3530c3f,0x2a000007))
    _,second=checked(remap+0x38,(0xe240383e,0xe3530ca6,0x2a00000d))
    _,end=checked(remap+0x7c,(0xe8bd8818,))
    return dict(reader=entry,location=dict(kind='pointer',address=pointer),
        proof=dict(word=word_proof,wrapper=wrapper_proof,byte=byte_proof,offsets=[first,second,end]))


def calibrated_adc_reader(corpus,samplers):
    """Recover the u16 reader from the checked ARM32 calibrated-key branch."""
    if corpus.arch != 'arm32':return None
    expected = Shape(15, (3, 4, 5, 12), 'c8a795ff24c4b32087fcdc9deee78b44105eccc11d9722f0a699314cb511c7c5')
    found = {}
    for entry in samplers:
        address = entry + 0xec
        wide = struct.unpack('<13I', corpus.read(address, 52))
        expected_wide = Shape(13, (1, 2, 3, 10), '7aadc2136cb544cb573d92fb432be650098bd370cc26b00868a223d00e97de1a')
        if (matches(expected_wide, wide)
                and wide[2]&0xfff0f000 == 0xe3002000
                and wide[3]&0xfff0f000 == 0xe3402000):
            try:
                first = arm_call(address+4, wide[1])
                if arm_call(address+40, wide[10]) == first:
                    found[first] = calibration_reader(corpus, first)
            except ValueError:
                pass
        inline_expected=Shape(20, (3, 4, 5, 12), 'f746d5c61c668068f9cc1c937be361e77967b250dcb284a4f70e639d6f8ff57b')
        raw=corpus.read(entry+0xe8,80)
        inline=struct.unpack('<20I',raw)
        if matches(inline_expected, inline):
            try:
                first=arm_call(entry+0xf4,inline[3])
                if arm_call(entry+0x118,inline[12])==first:found[first]=calibration_reader(corpus,first)
            except ValueError:pass
        # X-T3: the same two-bound check with the table base held in a callee-saved
        # register, so the shape is matched by opcode with any register choice.
        body = struct.unpack('<256I', corpus.read(entry, 0x400))
        for i in range(len(body)-10):
            w = body[i:i+11]
            if not (w[0] & 0xffff0fff == 0xe5940010 and w[1] >> 24 == 0xeb
                    and w[2] & 0xffff0fff == 0xe594000c and w[3] & 0xffff0ff0 == 0xe1a00080
                    and w[4] & 0xfff00ff0 == 0xe19000b0 and w[5] & 0xfff0fff0 == 0xe1500000
                    and w[6] == 0x8a000003 and w[7] & 0xffff0fff == 0xe5940014
                    and w[8] >> 24 == 0xeb and w[9] & 0xfff0fff0 == 0xe1500000
                    and w[10] == 0x9a000007):
                continue
            try:
                first = arm_call(entry+(i+1)*4, w[1])
                if arm_call(entry+(i+8)*4, w[8]) == first:
                    found[first] = calibration_reader(corpus, first)
            except ValueError:
                pass
        address = entry + 0xac
        words = struct.unpack('<15I',corpus.read(address,60))
        if not matches(expected, words):continue
        if words[4] & 0xfff0f000 != 0xe3003000 or words[5] & 0xfff0f000 != 0xe3403000:continue
        try:
            first = arm_call(address+3*4,words[3])
            if arm_call(address+12*4,words[12]) == first:found[first]=calibration_reader(corpus,first)
        except ValueError:continue
    return next(iter(found.values())) if len(found) == 1 else None


def callback_adc_intervals(corpus,entry,adc,reader):
    """Recognize a complete short-circuit union of calibrated ADC intervals.

    Every instruction, comparison, return and branch destination is checked.
    Other callbacks keep their unresolved conditions instead of receiving an
    inferred band. The reader must be the scanner's own calibrated-key reader.
    """
    if corpus.arch != 'arm32' or reader is None:return None
    size = callback_extent(corpus,entry)
    if size == 124:
        return wide_callback_adc_union(corpus,entry,adc,reader)
    count,remainder = divmod(size//4-5,15)
    if size%4 or remainder or not 1 <= count <= 8:return None
    raw = corpus.read(entry,size);words = struct.unpack('<'+'I'*(size//4),raw)
    if words[:2] != (0xe92d4818,0xe28db00c) or words[-2:] != (0xe3a00000,0xe8bd8818):return None
    def load(index):
        low,high,sample,tag,call,compare = words[index:index+6]
        if low&0xfff0f000 != 0xe3003000 or high&0xfff0f000 != 0xe3403000:return None
        if sample&0xfffff0f0 != 0xe1d340b0 or tag&0xfff0f000 != 0xe3000000 or compare != 0xe1540000:return None
        if arm_call(entry+(index+4)*4,call) != reader['reader']:return None
        base = movw_immediate(low)|movw_immediate(high)<<16
        offset = (sample&15)|((sample>>4)&0xf0)
        if base not in adc or offset%2 or offset>=64:return None
        return base+offset,movw_immediate(tag)
    intervals=[];source=None
    try:
        for index in range(count):
            start=2+index*15
            lower,upper=load(start),load(start+7)
            if lower is None or upper is None or lower[0]!=upper[0]:return None
            if source is not None and source != lower[0]:return None
            source=lower[0]
            last=index==count-1
            branch=words[start+6]
            destination=entry+(len(words)-2 if last else start+15)*4
            displacement=((branch&0xffffff)^0x800000)-0x800000
            if branch>>24 != 0x3a or entry+(start+6)*4+8+displacement*4 != destination:return None
            returns=words[start+13:start+16 if last else start+15]
            if returns != ((0x83a00000,0x93a00001,0xe8bd8818) if last else (0x93a00001,0x98bd8818)):return None
            intervals.append(dict(kind='configuration_u16',lower=lower[1],upper=upper[1]))
    except ValueError:return None
    candidates=[(source-base)//2 for base in adc if 0<=source-base<64 and (source-base)%2==0]
    if len(candidates)!=1:return None
    return dict(kind='adc',channel=candidates[0],intervals=intervals,via_callback=entry,
        predicate_proof=dict(address=entry,size=size,sha256=hashlib.sha256(raw).hexdigest(),reader=reader['reader']))


def retained_three_band_adc(corpus, entry, adc):
    """Prove three inclusive calibration bands over one retained ADC sample.

    Check decoded operations, all paths and branch targets, rather than a
    byte signature. A shared proved reader supplies each comparison operand.
    """
    if corpus.arch != 'arm32' or callback_extent(corpus, entry) != 148:
        return None
    code = corpus.instructions(entry, 148)
    if len(code) != 37:
        return None
    fixed = {
        0: ('push', '{r4, r5, fp, lr}'), 1: ('add', 'fp, sp, #0xc'),
        7: ('cmp', 'r4, r0'), 11: ('cmp', 'r4, r0'),
        15: ('cmp', 'r4, r0'), 19: ('cmp', 'r4, r0'),
        23: ('cmp', 'r4, r0'), 29: ('cmp', 'r4, r0'),
        25: ('mov', 'r0, #0'), 26: ('pop', '{r4, r5, fp, pc}'),
        30: ('movhi', 'r0, #0'), 31: ('movls', 'r0, #1'),
        32: ('pop', '{r4, r5, fp, pc}'),
        33: ('mov', 'r0, #1'), 34: ('pop', '{r4, r5, fp, pc}'),
        35: ('mov', 'r0, #1'), 36: ('pop', '{r4, r5, fp, pc}'),
    }
    if any((code[n].mnemonic, code[n].op_str) != expected for n, expected in fixed.items()):
        return None
    for n, operation, target in ((8, 'blo', 13), (12, 'bls', 33),
                                  (16, 'blo', 21), (20, 'bls', 35), (24, 'bhs', 27)):
        ins = code[n]
        if (ins.mnemonic != operation or len(ins.operands) != 1 or
                ins.operands[0].type != 2 or ins.operands[0].imm != entry + target * 4):
            return None
    def immediate(ins, operation, register):
        if (ins.mnemonic != operation or len(ins.operands) != 2 or
                ins.operands[0].type != 1 or ins.reg_name(ins.operands[0].reg) != register or
                ins.operands[1].type != 2):
            raise ValueError('Unexpected immediate instruction')
        return ins.operands[1].imm
    try:
        base = immediate(code[2], 'movw', 'r3') | immediate(code[3], 'movt', 'r3') << 16
        sample = code[4]
        if (sample.mnemonic != 'ldrh' or len(sample.operands) != 2 or
                sample.operands[0].type != 1 or sample.reg_name(sample.operands[0].reg) != 'r4' or
                sample.operands[1].type != 3 or sample.reg_name(sample.operands[1].mem.base) != 'r3' or
                sample.operands[1].mem.index != 0 or sample.writeback):
            return None
        offset = sample.operands[1].mem.disp
        if base not in adc or offset < 0 or offset % 2 or offset >= 64:
            return None
        calls = []
        keys = []
        for n in (5, 9, 13, 17, 21, 27):
            keys.append(immediate(code[n], 'movw', 'r0'))
            ins = code[n+1]
            if ins.mnemonic != 'bl' or len(ins.operands) != 1 or ins.operands[0].type != 2:
                return None
            calls.append(ins.operands[0].imm)
        if len(set(calls)) != 1:
            return None
        proof = calibration_reader(corpus, calls[0])
        if any(key < 0 or key + 1 >= proof.get('offset_limit', 0x10000) for key in keys):
            return None
    except (ValueError, IndexError, AttributeError):
        return None
    raw = corpus.read(entry, 148)
    return dict(kind='adc', channel=offset // 2, via_callback=entry,
                intervals=[dict(kind='configuration_u16', lower=keys[n], upper=keys[n+1])
                           for n in (0, 2, 4)], calibration=proof,
                predicate_proof=dict(address=entry, size=148,
                    sha256=hashlib.sha256(raw).hexdigest(), reader=calls[0]))


def callback_adc_conjunction(corpus, entry, adc, reader):
    """Prove a two-sample, four-bound conjunction; preserve both channels."""
    if corpus.arch != 'arm32' or reader is None:
        return None
    if callback_extent(corpus,entry) != 136:
        return None
    raw = corpus.read(entry,136)
    words = struct.unpack('<34I',raw)
    expected = Shape(34, (2, 3, 4, 5, 6, 11, 12, 17, 18, 19, 20, 21, 22, 27, 28, 29), '146428d66619295543feb986b84c9da842097bb5c75f9912073def151b8ea1f2')
    if not matches(expected, words):
        return None
    channels = []
    for index in (2,17):
        low,high,sample = words[index:index+3]
        if (low&0xfff0f000 != 0xe3003000 or high&0xfff0f000 != 0xe3403000
                or sample&0xfffff0f0 != 0xe1d340b0):
            return None
        base = movw_immediate(low) | movw_immediate(high)<<16
        offset = (sample&15) | ((sample>>4)&0xf0)
        if base not in adc or offset%2 or offset >= 64:
            return None
        channels.append(offset//2)
    if channels[0] == channels[1]:
        return None
    keys = []
    try:
        for index,wide in ((5,False),(11,False),(20,True),(27,True)):
            low = words[index]
            if low&0xfff0f000 != 0xe3000000:
                return None
            key = movw_immediate(low)
            if wide:
                high = words[index+1]
                if high&0xfff0f000 != 0xe3400000:
                    return None
                key |= movw_immediate(high)<<16
            call = index + (2 if wide else 1)
            if (key+1 >= reader.get('offset_limit',0x10000)
                    or arm_call(entry+call*4,words[call]) != reader['reader']):
                return None
            keys.append(key)
    except ValueError:
        return None
    return dict(kind='adc_conjunction',via_callback=entry,
        terms=[dict(channel=channels[0],interval=dict(kind='configuration_u16',
                   lower=keys[1],upper=keys[0])),
               dict(channel=channels[1],interval=dict(kind='configuration_u16',
                   lower=keys[2],upper=keys[3]))],
        predicate_proof=dict(address=entry,size=136,sha256=hashlib.sha256(raw).hexdigest(),
                             reader=reader['reader']))


def wide_callback_adc_union(corpus, entry, adc, reader):
    """Complete two-band ARM predicate with a retained sample and u32 keys."""
    raw = corpus.read(entry,124)
    words = struct.unpack('<31I',raw)
    expected = Shape(31, (2, 3, 4, 5, 6, 7, 10, 11, 12, 15, 16, 17, 22, 23, 24), 'c29171553fb8e4d48f3a10af4d6a335093424a28c011084c3fbd4d318580da6c')
    if not matches(expected, words):
        return None
    if (words[2]&0xfff0f000 != 0xe3003000
            or words[3]&0xfff0f000 != 0xe3403000
            or words[4]&0xfffff0f0 != 0xe1d340b0):
        return None
    base = movw_immediate(words[2]) | movw_immediate(words[3]) << 16
    offset = (words[4]&15) | ((words[4]>>4)&0xf0)
    if base not in adc or offset%2 or offset >= 64:
        return None
    keys = []
    try:
        for index in (5,10,15,22):
            low,high,call = words[index:index+3]
            if low&0xfff0f000 != 0xe3000000 or high&0xfff0f000 != 0xe3400000:
                return None
            key = movw_immediate(low) | movw_immediate(high) << 16
            if key+1 >= reader.get('offset_limit',0x10000):
                return None
            if arm_call(entry+(index+2)*4,call) != reader['reader']:
                return None
            keys.append(key)
    except ValueError:
        return None
    return dict(kind='adc',channel=offset//2,via_callback=entry,
        intervals=[dict(kind='configuration_u16',lower=keys[n],upper=keys[n+1]) for n in (0,2)],
        predicate_proof=dict(address=entry,size=124,sha256=hashlib.sha256(raw).hexdigest(),
                             reader=reader['reader']))


def literal_callback_adc_intervals(corpus,entry,adc):
    """Prove the complete ARM three-band literal predicate, without execution."""
    if corpus.arch!='arm32':return None
    size=callback_extent(corpus,entry)
    if size!=92:return None
    code=corpus.instructions(entry,size)
    if len(code)!=23:return None
    expected=['str','add','movw','movt','ldrh','sub','sub','uxth','sub','sub','uxth',
              'cmp','cmphi','movls','bls','sub','uxth','cmp','movhi','movls','add','ldm','bx']
    if [i.mnemonic for i in code]!=expected:return None
    fixed={0:'fp, [sp, #-4]!',1:'fp, sp, #0',13:'r0, #1',16:'r0, r0',
           18:'r0, #0',19:'r0, #1',20:'sp, fp, #0',21:'sp!, {fp}',22:'lr'}
    if any(code[index].op_str!=text for index,text in fixed.items()):return None
    if code[14].operands[0].imm!=entry+80:return None
    if any(code[index].op_str.split(',')[0]!='r3'for index in (2,3)):return None
    base=code[2].operands[1].imm|code[3].operands[1].imm<<16
    load=code[4];mem=load.operands[-1].mem
    if (load.op_str.split(',')[0]!='r0'or load.reg_name(mem.base)!='r3'or mem.index
            or base not in adc or mem.disp%2 or not 0<=mem.disp<24):return None
    intervals=[]
    for start,comparison in ((5,12),(8,11),(15,17)):
        first=code[start];ops=first.operands
        if (len(ops)!=3 or first.reg_name(ops[1].reg)!='r0'or ops[2].type!=2):return None
        register=first.reg_name(ops[0].reg);lower=ops[2].imm
        if start!=15:
            if register not in ('r2','r3'):return None
            second=code[start+1]
            if (second.op_str.split(', ')[:2]!=[register,register]or second.operands[-1].type!=2
                    or code[start+2].op_str!=register+', '+register):return None
            lower+=second.operands[-1].imm
        elif register!='r0':return None
        compare=code[comparison]
        if compare.op_str.split(',')[0]!=register or compare.operands[1].type!=2:return None
        upper=lower+compare.operands[1].imm
        if not 0<=lower<=upper<65536:return None
        intervals.append(dict(kind='literal',lower=lower,upper=upper))
    if code[5].operands[0].reg==code[8].operands[0].reg:return None
    return dict(kind='adc',channel=mem.disp//2,intervals=intervals,via_callback=entry,
        predicate_proof=dict(address=entry,size=size,sha256=hashlib.sha256(corpus.read(entry,size)).hexdigest()))


def _movw_pair(low, high, register):
    """Address loaded by an exact ``movw``/``movt`` pair into ``register``."""
    if low & 0xfff0f000 != 0xe3000000 | register << 12 or high & 0xfff0f000 != 0xe3400000 | register << 12:
        return None
    return movw_immediate(low) | movw_immediate(high) << 16


def movw_pair_words(address, register):
    """The ``movw``/``movt`` pair that loads ``address`` into ``register``."""
    low, high = address & 0xffff, address >> 16
    return (0xe3000000 | (low >> 12) << 16 | register << 12 | low & 0xfff,
            0xe3400000 | (high >> 12) << 16 | register << 12 | high & 0xfff)


def _r0_immediate(word):
    """Operand of ``movw r0, #imm`` or ``mov r0, #imm`` (rotated immediate)."""
    if word & 0xfff0f000 == 0xe3000000:
        return movw_immediate(word)
    if word & 0xfffff000 == 0xe3a00000:
        rotate = (word >> 8 & 15) * 2
        value = word & 0xff
        return (value >> rotate | value << (32 - rotate)) & 0xffffffff
    return None


def _checked_words(corpus, address, pattern):
    raw = corpus.read(address, len(pattern) * 4)
    words = struct.unpack('<' + 'I' * len(pattern), raw)
    if not matches(pattern, words):
        raise ValueError('Unrecognized conditional ADC routine')
    return words, dict(address=address, size=len(raw), sha256=hashlib.sha256(raw).hexdigest())


def configuration_u16_reader(corpus, entry):
    """Prove ``r0 = u16le(*pointer + r0)`` for every 16-bit configuration offset.

    The word reader calls one byte reader twice (offset, offset + 1). The byte
    reader loads the configuration pointer, remaps the offset and reads a byte.
    Both remap windows start at 0x1a0000 and 0x1c0000: for any offset below
    0x10000 the unsigned differences exceed both window sizes, so each BHI is
    taken, no call is made and the offset returns unchanged.
    """
    word, word_proof = _checked_words(corpus, entry, Shape(10, (3, 6), '5558905776ab532448856d5e1bb41e078e1b56fc3dfb4d1de70dcf6b6cbc5c68'))
    byte = arm_call(entry + 12, word[3])
    if arm_call(entry + 24, word[6]) != byte:
        raise ValueError('Configuration u16 halves use different byte readers')
    words, byte_proof = _checked_words(corpus, byte, (0xe92d4818, 0xe28db00c, None, None,
        0xe5934000, None, 0xe7d40000, 0xe8bd8818))
    pointer = _movw_pair(words[2], words[3], 3)
    if pointer is None:
        raise ValueError('Configuration byte reader lacks its pointer address')
    remap = arm_call(byte + 20, words[5])
    _, remap_proof = _checked_words(corpus, remap, Shape(18, (8, 15), '32d3a19c49a376b71340cea4c3ead0fbc90bd97618f148c3afc0662e352b17f0'))
    return dict(reader=entry, location=dict(kind='pointer', address=pointer),
                proof=dict(word=word_proof, byte=byte_proof, remap=remap_proof))


class _ConditionalLayout(NamedTuple):
    """One compiler layout of the four-row conditional ADC callback and its helpers.

    The shapes leave open the own-row cell, band offsets, table addresses and
    calls, which are decoded and checked below.
    """
    callback: Shape
    shift: int  # words the own-row guard adds before the first sample load
    sibling: Shape
    sibling_blocks: tuple
    release: Shape
    release_loads: tuple
    reader: Callable


# The own-row guard branches to a shared return.
_BRANCHING = _ConditionalLayout(
    Shape(60, (2, 3, 7, 8, 9, 10, 11, 14, 15, 16, 17, 18, 21, 22, 23, 24, 25, 28, 29, 30, 31, 32, 35, 36, 38, 42, 43, 44, 45, 52), '420ed6b0d1bfb665fb2eed027c34899d85b0320abe477a066ef671bca0103b96'),
    0,
    Shape(57, (3, 4, 9, 10, 18, 19, 23, 24, 26, 27, 30, 31, 35, 36, 38, 39, 42, 43, 47, 48, 50, 51), '6e490abb194d7dd0dbe43e46e695166d6c704c9d47231f0c886a750157cae93b'),
    (18, 30, 42),
    Shape(36, (2, 3, 4, 5, 6, 9, 10, 11, 12, 13, 16, 17, 18, 19, 20, 23, 24, 25, 26, 27), 'ada1fee796bbdcecca0a9846586d7767e4e9c97db97785739a853d81987ab554'),
    (2, 9, 16, 23),
    configuration_u16_reader)
# X-T10: the guard and the first release band return in place.
_EARLY_RETURN = _ConditionalLayout(
    Shape(59, (2, 3, 8, 9, 10, 11, 12, 15, 16, 17, 18, 19, 22, 23, 24, 25, 26, 29, 30, 31, 32, 33, 36, 37, 39, 43, 44, 45, 46, 53), '570c5b9894a5bd4044474baf5477054ae1e31a26b4f1c687272dea6e11c0bb0b'),
    1,
    Shape(56, (3, 4, 9, 10, 17, 18, 22, 23, 25, 26, 29, 30, 34, 35, 37, 38, 41, 42, 46, 47, 49, 50), '2830525ab83293a07193cf7fb4b1a2f50ea7272703eef7ab486faf6aa6e890ab'),
    (17, 29, 41),
    Shape(35, (2, 3, 4, 5, 6, 9, 10, 11, 12, 13, 17, 18, 19, 20, 21, 24, 25, 26, 27, 28), 'ae1baa0b206a3e37958cbe6c91c82321f7fc9aeabfdcfe9fd7da414c4cbda5ec'),
    (2, 9, 17, 24),
    calibration_reader)


def _sample(corpus, words, index, adc):
    base = _movw_pair(words[index], words[index + 1], 3)
    load = words[index + 2]
    if base is None or load & 0xfffff0f0 != 0xe1d340b0:
        return None
    address = base + ((load & 15) | (load >> 4 & 0xf0))
    return address if any(0 <= address - start < 64 and (address - start) % 2 == 0 for start in adc) else None


def _sibling_helper(corpus, entry, scan, layout):
    """Prove ``r0 = any(stable(row) for cell in cells if *cell != r0)``; returns the cells."""
    words, proof = _checked_words(corpus, entry, layout.sibling)
    cells = [_movw_pair(words[3], words[4], 2)]
    bases = [_movw_pair(words[9], words[10], 1)]
    for start in layout.sibling_blocks:
        cells.append(_movw_pair(words[start], words[start + 1], 2))
        # The last block reuses r3 for the table base once r0's copy is no longer needed.
        register = 3 if start == layout.sibling_blocks[-1] else 1
        bases.append(_movw_pair(words[start + 5], words[start + 6], register))
        index_add = 0xe0832102 if register == 3 else 0xe0812102
        if words[start + 8] != index_add or words[start + 9] != 0xe5d22015:
            raise ValueError('Conditional ADC sibling helper reads another state byte')
    if None in cells or len(set(cells)) != 4 or set(bases) != {scan['base']}:
        raise ValueError('Conditional ADC sibling helper reads another scanner table')
    return cells, proof


def _release_helper(corpus, entry, adc, reader, layout):
    """Prove ``r0 = sample in band A or sample in band B`` and return both bands."""
    words, proof = _checked_words(corpus, entry, layout.release)
    sources, offsets = set(), []
    for index in layout.release_loads:
        sources.add(_sample(corpus, words, index, adc))
        offsets.append(_r0_immediate(words[index + 3]))
        if arm_call(entry + (index + 4) * 4, words[index + 4]) != reader:
            raise ValueError('Conditional ADC release helper uses another reader')
    if len(sources) != 1 or None in sources or None in offsets or any(o >= 0xffff for o in offsets):
        raise ValueError('Conditional ADC release helper reads another sample')
    return sources.pop(), [dict(kind='configuration_u16', lower=offsets[0], upper=offsets[1]),
                           dict(kind='configuration_u16', lower=offsets[2], upper=offsets[3])], proof


def _cell_functions(corpus, cell):
    """Functions that load ``cell``: the exported references or, without an export, its MOVW/MOVT pairs."""
    view = inspect(corpus)
    functions = {r['function'] for r in view.incoming(cell)}
    if functions or view.path is not None and any((view.path/name).is_file() for name in ('index.sqlite', 'xrefs.tsv')):
        return functions
    # shortcut: finds adjacent unconditional pairs only, not a neighboring base plus an offset;
    # when a body's cell is reached that way, export its corpus.
    for register in range(15):
        pair = struct.pack('<2I', *movw_pair_words(cell, register))
        functions.update(corpus.function_at(site)[0] for site in corpus.patterns(pair))
    return functions


def _row_cell_initializer(corpus, cell, scan, readers):
    """Return the physical key whose scanner index the only writer stores in ``cell``."""
    view = inspect(corpus)
    functions = _cell_functions(corpus, cell)
    writers = functions - set(readers)
    if None in functions or len(writers) != 1:
        raise ValueError('Conditional ADC row cell has no unique initializer')
    writer = writers.pop()
    size = view.size(writer)
    words = struct.unpack('<%dI' % (size // 4), corpus.read(writer, size // 4 * 4))
    found = []
    for index in range(2, len(words) - 2):
        if _movw_pair(words[index], words[index + 1], 3) != cell:
            continue
        physical = _r0_immediate(words[index - 2])
        if (words[index + 2] != 0xe5830000 or physical is None or words[index - 1] >> 24 != 0xeb
                or arm_call(writer + (index - 1) * 4, words[index - 1]) != scan['lookup']):
            raise ValueError('Conditional ADC row cell is not a scanner lookup result')
        found.append((physical, dict(address=writer + (index - 2) * 4, size=20,
            sha256=hashlib.sha256(corpus.read(writer + (index - 2) * 4, 20)).hexdigest())))
    if len(found) != 1:
        raise ValueError('Conditional ADC row cell has several stores')
    return found[0]


def conditional_callback_adc_intervals(corpus, entry, adc, scan):
    """Prove the complete ARM sibling-guarded, held-release ADC callback.

    The callback reads its own scanner row from a cell R. A sample in either
    press band is active when no other row of the helper's four cells holds its
    stable pressed state; any other sample stays active while R's own row is
    held, except inside the two release bands. Every word, branch and called
    routine is checked; the cells must be the scanner's own lookup results.
    """
    if corpus.arch != 'arm32' or scan['stride'] != 28:
        return None
    layout = _conditional_layout(corpus, entry)
    if layout is None:
        return None
    words, proof = _checked_words(corpus, entry, layout.callback)
    shift = layout.shift
    own = _movw_pair(words[2], words[3], 3)
    if own is None or _movw_pair(words[35 + shift], words[36 + shift], 3) != own or _movw_pair(words[44 + shift], words[45 + shift], 2) != own:
        raise ValueError('Conditional ADC callback reads several own-row cells')
    if _movw_pair(words[42 + shift], words[43 + shift], 3) != scan['base']:
        raise ValueError('Conditional ADC callback reads another scanner table')
    reader = arm_call(entry + (11 + shift) * 4, words[11 + shift])
    sources, offsets = set(), []
    for index in (7 + shift, 14 + shift, 21 + shift, 28 + shift):
        sources.add(_sample(corpus, words, index, adc))
        offsets.append(_r0_immediate(words[index + 3]))
        if arm_call(entry + (index + 4) * 4, words[index + 4]) != reader:
            raise ValueError('Conditional ADC callback uses several configuration readers')
    if len(sources) != 1 or None in sources or None in offsets or any(o >= 0xffff for o in offsets):
        raise ValueError('Conditional ADC callback reads another sample')
    source = sources.pop()
    configuration = layout.reader(corpus, reader)
    helper = arm_call(entry + (38 + shift) * 4, words[38 + shift])
    cells, helper_proof = _sibling_helper(corpus, helper, scan, layout)
    if own not in cells:
        raise ValueError('Conditional ADC callback is not one of its helper rows')
    release = arm_call(entry + (52 + shift) * 4, words[52 + shift])
    release_source, released, release_proof = _release_helper(corpus, release, adc, reader, layout)
    if release_source != source:
        raise ValueError('Conditional ADC release helper reads another sample')
    rows, initializers = {}, []
    for cell in cells:
        callers = _cell_functions(corpus, cell)
        physical, store = _row_cell_initializer(corpus, cell, scan,
            [helper] + [f for f in callers if f is not None and _conditional_layout(corpus, f) is layout])
        matches = [index for index, row in enumerate(scan['rows']) if row['physical'] == physical]
        if len(matches) != 1:
            raise ValueError('Conditional ADC row cell names an absent or repeated scanner row')
        rows[cell] = matches[0]
        initializers.append(dict(cell=cell, physical=physical, store=store))
    siblings = sorted(rows[cell] for cell in cells if cell != own)
    press = [dict(kind='configuration_u16', lower=offsets[0], upper=offsets[1]),
             dict(kind='configuration_u16', lower=offsets[2], upper=offsets[3])]
    intervals = [dict(**band, when=dict(kind='rows_inactive', rows=siblings)) for band in press]
    # Press-band samples never reach the held test, so they are excluded too.
    intervals.append(dict(kind='literal', lower=0, upper=0xffff, when=dict(kind='self_active'),
                          unless=released + press))
    candidates = [(source - base) // 2 for base in adc if 0 <= source - base < 64 and (source - base) % 2 == 0]
    if len(candidates) != 1:
        raise ValueError('Conditional ADC sample has no unique channel')
    return dict(kind='adc', channel=candidates[0], intervals=intervals, via_callback=entry,
        own_row=rows[own], predicate_proof=dict(**proof, reader=reader, configuration=configuration,
            sibling_helper=helper_proof, release_helper=release_proof, rows=initializers))


def _conditional_layout(corpus, entry):
    for layout in (_BRANCHING, _EARLY_RETURN):
        try:
            _checked_words(corpus, entry, layout.callback)
            return layout
        except (ValueError, KeyError):
            continue
    return None
