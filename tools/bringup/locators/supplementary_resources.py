"""Checked supplementary-text getter arithmetic and independent ID boundary."""
import hashlib
import json
from pathlib import Path
import struct

from .facts import fact
from .service_session import inspect


def constant(view, ins, operand, known):
    if operand.type == 2:
        return operand.imm
    if operand.type == 1:
        return known[view.register(ins, operand.reg)][0]
    raise ValueError('Non-scalar comparison operand')


def returns_zero(by_address, address):
    """A checked exit block: ``mov r0, #0`` then a return (pop pc or bx lr)."""
    first,second=by_address.get(address),by_address.get(address+4)
    if first is None or second is None:return False
    if (first.mnemonic,first.op_str)!=('mov','r0, #0'):return False
    return (second.mnemonic in ('pop','ldm') and 'pc' in second.op_str) or (
        (second.mnemonic,second.op_str)==('bx','lr'))


def guard_condition(tail, by_address):
    """Range-guard tail after ``cmp id-1, last``: the condition, or None.

    Accepted: a predicated zero (``movhi r0, #0``) then its branch or
    predicated return, or a plain ``bhi``/``bhs`` to a checked zero-return
    block (the same contract compiled without predication).
    """
    if not tail:return None
    first=tail[0]
    if first.op_str=='r0, #0' and len(tail)==2:
        condition={'movhi':'hi','movhs':'hs'}.get(first.mnemonic)
        if condition is None:return None
        second=tail[1]
        if second.mnemonic=='b'+condition or (second.mnemonic=='pop'+condition and 'pc' in second.op_str):
            return condition
        return None
    condition={'bhi':'hi','bhs':'hs'}.get(first.mnemonic)
    if condition and first.operands[0].type==2 and returns_zero(by_address,first.operands[0].imm):
        return condition
    return None


def boundary(view, code):
    flow=list(view.dataflow(code[0].address,len(code)*4))
    by_address={ins.address:ins for ins in code}
    hits=[]
    for n,(ins,before,_) in enumerate(flow[:-1]):
        if ins.mnemonic!='cmp' or ins.op_str.split(',')[0]!='r0':continue
        branch=code[n+1]
        if branch.mnemonic not in ('blo','bls'):continue
        first=constant(view,ins,ins.operands[1],before)+(branch.mnemonic=='bls')
        end=branch.operands[0].imm
        if end<=branch.address:continue
        guards=[]
        for j,(cmp,known,_) in enumerate(flow[:n]):
            if cmp.mnemonic!='cmp' or cmp.operands[0].type!=1:continue
            register=cmp.reg_name(cmp.operands[0].reg)
            previous=code[max(0,j-4):j]
            subtracts=[i for i in previous if i.mnemonic=='sub' and i.op_str==register+', r0, #1']
            if not subtracts:continue
            if any(cmp.address>i.address>subtracts[-1].address and
                   cmp.operands[0].reg in i.regs_access()[1] for i in previous):continue
            tail=code[j+1:j+3]
            condition=guard_condition(tail,by_address)
            if condition is None:continue
            guards.append(constant(view,cmp,cmp.operands[1],known)+(condition=='hi'))
        if len(guards)!=1:continue
        block=[i for i in code if branch.address<i.address<end]
        hits.append((first,guards[0],block,flow[n+1][2]))
    if len(hits)!=1:raise ValueError('No unique supplementary branch and range guard')
    return hits[0]


def arithmetic(view, code, *, text):
    """Propagate affine expressions only inside the checked fallthrough block.

    This is static address arithmetic, with unknown writes refused. No branch
    execution, device accesses or substitutions are involved.
    """
    first,guard,block,known=boundary(view,code)
    registers={r:(0,value[0]) for r,value in known.items()}
    registers['r0']=(1,0)
    loads=[];returned=False
    def operand(ins,op):
        if op.type==2:value=(0,op.imm)
        elif op.type==1:value=registers[view.register(ins,op.reg)]
        else:raise ValueError('Unknown affine operand')
        if op.shift.value:
            if op.shift.type!=2:raise ValueError('Only LSL affine operands supported')
            value=tuple(v<<op.shift.value for v in value)
        return value
    for ins in block:
        ops=ins.operands;name=ins.mnemonic
        if name in ('b','bx','pop','ldm'):
            if name=='b' or 'pc' in ins.op_str or (name=='bx' and ins.op_str=='lr'):
                returned=True;break
        result=None
        try:
            if name in ('mov','movw'):result=operand(ins,ops[1])
            elif name=='movt':
                old=registers[view.register(ins,ops[0].reg)]
                if old[0]:raise ValueError('MOVT overwrites an index')
                result=(0,(old[1]&0xffff)|(ops[1].imm<<16))
            elif name in ('add','sub'):
                a,b=operand(ins,ops[1]),operand(ins,ops[2]);sign=1 if name=='add' else -1
                result=(a[0]+sign*b[0],a[1]+sign*b[1])
            elif name=='lsl':
                a=operand(ins,ops[1]);result=tuple(v<<ops[2].imm for v in a)
            elif name=='mul':
                a,b=operand(ins,ops[1]),operand(ins,ops[2])
                if a[0] and b[0]:raise ValueError('Nonlinear record arithmetic')
                if b[0]:a,b=b,a
                result=(a[0]*b[1],a[1]*b[1])
            elif name=='ldr' and ops[1].type==3 and ins.reg_name(ops[1].mem.base)=='pc':
                result=(0,view.words(ins.address+8+ops[1].mem.disp,1)[0])
            elif name in ('ldrh','ldrsh') and ins.op_str.startswith('r0, '):
                mem=ops[1].mem;base=registers[view.register(ins,mem.base)]
                index=(0,0)
                if mem.index:
                    index=registers[view.register(ins,mem.index)]
                    if ops[1].shift.value:
                        if ops[1].shift.type!=2:raise ValueError('Unknown load index shift')
                        index=tuple(v<<ops[1].shift.value for v in index)
                loads.append((base[0]+index[0],base[1]+index[1]+mem.disp))
            elif name in ('nop',):continue
            else:raise ValueError('Unsupported supplementary arithmetic: '+name+' '+ins.op_str)
        except KeyError as error:raise ValueError('Unknown register in supplementary arithmetic') from error
        for register in ins.regs_access()[1]:registers.pop(view.register(ins,register),None)
        if result is not None:registers[view.register(ins,ops[0].reg)]=result
    if not returned:raise ValueError('Supplementary branch lacks a checked exit')
    if text:
        stride,offset=registers['r0']
        if loads:raise ValueError('Text getter loads data rather than returning its address')
    else:
        if len(loads)!=1:raise ValueError('Scalar getter lacks one halfword load')
        stride,offset=loads[0]
    if not 0<first<=guard<0x10000 or not 2<=stride<=4096:
        raise ValueError('Unbounded supplementary arithmetic')
    return dict(first_id=first,guard_last=guard,stride=stride,origin=offset+first*stride)


def classifier(view,entry):
    code=inspect(view).code(entry);flow=list(view.dataflow(entry,len(code)*4));hits=[]
    for n,(ins,before,_) in enumerate(flow[:-4]):
        if ins.mnemonic!='cmp' or ins.op_str.split(',')[0]!='r0':continue
        branch,call,narrow,ret=code[n+1:n+5]
        if branch.mnemonic not in ('bhi','bhs') or call.mnemonic!='bl':continue
        if ((narrow.mnemonic,narrow.op_str)!=('uxtb','r0, r0')
                or ret.mnemonic not in ('pop','ldm') or 'pc' not in ret.op_str):continue
        if branch.operands[0].imm<=ret.address:continue
        callees=view.families.find('ov48b_resource_variants',firmware=view.entry['id'],unit=view.unit)
        if call.operands[0].imm not in {m['key']['address'] for m in callees}:continue
        last=constant(view,ins,ins.operands[1],before)-(branch.mnemonic=='bhs')
        hits.append(last)
    if len(set(hits))!=1:raise ValueError('No independent text classification boundary')
    return hits[0],dict(entry=entry,unit=view.unit,
        sha256=hashlib.sha256(view.read(entry,len(code)*4)).hexdigest())


def classification_boundary(corpus):
    try:
        return corpus.verified_any_unit('ov48b_any_resource_variants',classifier)
    except ValueError:
        from tools import firmware_registry as registry
        hits=[];seen=set()
        for unit in registry.unit_names(corpus.entry):
            view=corpus.in_unit(unit)
            # A complete function index is needed to establish uniqueness,
            # even for a unit without this instruction pair.
            export=registry.unit_path(corpus.entry,'corpus',unit)/'export.json'
            try:receipt=json.loads(Path(export).read_text())
            except (OSError,ValueError) as error:raise ValueError(f'{unit}: missing complete corpus') from error
            functions=Path(export).parent/'functions.tsv'
            try:table_hash=hashlib.sha256(functions.read_bytes()).hexdigest()
            except OSError as error:raise ValueError(f'{unit}: missing function index') from error
            if (receipt.get('status')!='complete' or receipt.get('function_limit',0)!=0
                    or receipt.get('firmware_id')!=corpus.entry['id']
                    or receipt.get('firmware_sha256')!=corpus.entry['source']['sha256']
                    or receipt.get('unit', 'main')!=unit
                    or receipt.get('assembly_validation',{}).get('result')!='ok'
                    or receipt.get('lookup_index',{}).get('source_sha256',{}).get('functions.tsv')!=table_hash):
                raise ValueError(f'{unit}: incomplete corpus')
            if not corpus.families.find(firmware=corpus.entry['id'],unit=unit):
                raise ValueError(f'{unit}: absent from family index')
            for site in inspect(view).patterns(struct.pack('<II',0xe6ef0070,0xe8bd8800)):
                try:entry,_=view.function_at(site)
                except ValueError:continue
                if (unit,entry) in seen:continue
                seen.add((unit,entry))
                hits.append(dict(key=dict(unit=unit,address=entry),family='classifier-instructions'))
        # Several checked routines may classify the same range. The result is
        # the boundary, so agreeing independent witnesses are not ambiguous.
        return corpus.verify_candidates('supplementary structural classifier',hits,classifier)


def locate(corpus):
    def operation():
        results={}
        names=('width','height','cell_width','cell_height','style')
        for suffix in (*names,'catalog_text'):
            name='ov48b_'+('resource_'+suffix if suffix in names else suffix)
            def probe(view,entry):
                code=inspect(view).code(entry);value=arithmetic(view,code,text=suffix=='catalog_text')
                return value,dict(entry=entry,unit=view.unit,
                    sha256=hashlib.sha256(view.read(entry,len(code)*4)).hexdigest())
            results[suffix],_=corpus.verified_any_unit(name,probe)
        text=results.pop('catalog_text');table=text['origin'];stride=text['stride']
        offsets=[]
        for suffix in names:
            value=results[suffix]
            if any(value[k]!=text[k] for k in ('first_id','guard_last','stride')):
                raise ValueError('Supplementary getter domains disagree')
            offsets.append(value['origin']-table)
        if offsets!=list(range(offsets[0],offsets[0]+10,2)) or offsets[0]+10!=stride or offsets[0]%2:
            raise ValueError('Glyph and five metadata fields do not fill one record')
        last,_=classification_boundary(corpus)
        if not text['first_id']<=last or text['guard_last'] not in (last,last+1):
            raise ValueError('Classification and getter bounds disagree')
        from tools import firmware_registry as registry
        from tools.firmware_bytes import read_inverted
        from tools.sd_boot import locate as sd_locate
        from tools.sd_boot.image import source_bytes
        entry=corpus.entry;raw=read_inverted(registry.source_path(entry),sha256=entry['source']['sha256'],size=entry['source']['size'])
        plan=sd_locate.locate_arm32(entry,raw)['facts']['ram_plans']['value']['full']
        size=(last-text['first_id']+1)*stride;hits=[]
        for region in plan['regions']:
            spec=region['source']
            if spec['compression']!='raw':continue
            data=source_bytes(raw,spec);offset=table-region['address']
            if 0<=offset and offset+size<=len(data):hits.append(data[offset:offset+size])
        if len(hits)!=1:raise ValueError('Supplementary table lacks one bounded raw RAM mapping')
        corpus.diagnostics.append(dict(locator='supplementary_resources.locate',table=table,size=size,
            sha256=hashlib.sha256(hits[0]).hexdigest(),getter_last_allowance=text['guard_last']))
        return dict(table=table,first_id=text['first_id'],last_id=last,stride=stride,
                    glyph_words=offsets[0]//2,metadata_bytes=10)
    return corpus.cached('supplementary resources',operation)


def collect(corpus):
    try:return {'menu_supplementary_resources':fact(locate(corpus),'supplementary_resources.locate')},[]
    except (ValueError,KeyError,OSError) as error:
        return {'menu_supplementary_resources':fact(None,'supplementary_resources.locate')},[
            dict(locator='menu_supplementary_resources',reason=str(error))]


DATA_FIELDS = {
    'ov48b_supplementary_resources': ('menu_supplementary_resources','table'),
    'ov48b_final_bitmap_resource': ('menu_resources','final_table'),
}


def semantic_data(corpus,names):
    """Named data rows bound to independently located target and source tables."""
    from .corpus import Corpus
    from .menu_layout import resources
    from ..mod_target import decomp_tools
    mod,_,_,_=decomp_tools()
    source_symbols=mod.build.read_symbols('app')
    def reference():
        return Corpus('x70-110',families=corpus.families,index_path=corpus.index_path)
    source=None;output={}
    for name in sorted(set(names)&DATA_FIELDS.keys()):
        fact_name,field=DATA_FIELDS[name]
        operation=locate if fact_name=='menu_supplementary_resources' else resources
        try:
            value=operation(corpus)
            if source is None:source=reference()
            original=operation(source)[field]
            if source_symbols.get(name)!=original:raise ValueError('Canonical source symbol disagrees with getter')
            output[name]=dict(address=value[field],unit='main',reference_address=original,
                kind='data',grade='semantic-data',fact=fact_name,field=field)
            corpus.diagnostics.append(dict(locator='supplementary_resources.semantic_data',symbol=name,value=output[name]))
        except (ValueError,KeyError,OSError) as error:
            corpus.diagnostics.append(dict(locator='supplementary_resources.semantic_data',symbol=name,rejected=str(error)))
    return output
