"""Pure source-bound selection for the shared A32 semantic CALL8 record."""
import struct


def call_site(sources,bindings,caller,callee,ordinal):
    from decomp.tools.mod_arm32_elf import branch_destination
    if caller not in bindings or callee not in bindings or type(ordinal) is not int or ordinal<1:
        raise ValueError('CALL requires named functions and a one-based ordinal')
    c,d=bindings[caller],bindings[callee]
    if c['kind']!='function' or d['kind']!='function':
        raise ValueError('CALL pair must name original functions')
    constraints=[item for item in c.get('call_constraints',[]) if item['callee']==callee]
    ranges=c.get('code_ranges',[])
    if len(constraints)!=1 or not ranges:
        raise ValueError('CALL lacks reviewed code intervals/pair count')
    count=constraints[0]['expected_count']
    if type(count) is not int or count<1:
        raise ValueError('CALL expected count must be positive')
    found=[];previous=c['address']
    for lo,hi in ranges:
        if (type(lo) is not int or type(hi) is not int or lo%4 or hi%4
                or not c['address']<=lo<hi<=c['address']+c['size'] or lo<previous):
            raise ValueError('CALL code intervals escape/overlap original body')
        previous=hi
        for address in range(lo,hi,4):
            word=struct.unpack('<I',sources.read(address,4))[0]
            # A32 BL only; BLX and non-link branches cannot authorize a CALL.
            if word&0x0f000000==0x0b000000 and word>>28!=15:
                if branch_destination(address,word)==d['address']:found.append((address,word))
    if len(found)!=count or ordinal>count:
        raise ValueError('CALL count/ordinal differs from reviewed original pair')
    address,word=found[ordinal-1]
    # Initial target subset is the actually reviewed AL call shape.
    if word>>28!=14:
        raise ValueError('initial CALL requires an AL direct BL')
    return dict(caller=caller,callee=callee,ordinal=ordinal,expected_count=count,
                address=address,old=word,caller_sha256=c['sha256'],callee_sha256=d['sha256'])


def call_word(site,destination):
    from decomp.tools.mod_arm32_elf import branch
    return branch(site['address'],destination)|0x01000000


def backend_policy(value=None):
    default=dict(hooks=[3,4],owned_state=False,immutable_address_imports=False)
    if value is None:return default
    if (not isinstance(value,dict) or set(value)!=set(default)
            or value['hooks'] not in ([3,4],[3,4,8])
            or type(value['owned_state']) is not bool or type(value['immutable_address_imports']) is not bool):
        raise ValueError('unsupported ARM32 emulator policy')
    return dict(value)


def encoded_call(sources,bindings,encoded_address,callee_address):
    callees=[b['name'] for b in bindings.values() if b['kind']=='function' and b['address']==callee_address]
    if len(callees)!=1:raise ValueError('CALL expected field is not an exact original callee entry')
    callee=callees[0];candidates=[]
    for caller,b in bindings.items():
        if b['kind']!='function':continue
        ordinal=encoded_address-b['address']
        specs=[c for c in b.get('call_constraints',[]) if c['callee']==callee]
        if len(specs)==1 and 1<=ordinal<=specs[0]['expected_count']:
            candidates.append(call_site(sources,bindings,caller,callee,ordinal))
    if len(candidates)!=1:raise ValueError('CALL caller/ordinal metadata is ambiguous or unreviewed')
    return candidates[0]
