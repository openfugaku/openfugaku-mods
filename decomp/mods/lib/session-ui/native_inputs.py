"""Native UI event extent, pinned through callback registration and producer."""
from hashlib import sha256
from pathlib import Path

ROOT=Path(__file__).resolve().parents[4]
from tools import stock_facts
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs,StockInputError
from decomp.tools import strict_json
from decomp.tools import stock_code

FACTS='ui-event-producer.json'
ROLES=('registration','producer','wrapper')


def facts_path(firmware):
    """The firmware's checked registration, producer and wrapper bodies."""
    return stock_facts.ledger_file(firmware,FACTS)


def checked_firmwares():
    return stock_facts.firmwares_with(FACTS)


def proofs(firmware):
    """Complete (address, size, sha256) bodies; no instruction fragments qualify."""
    path=facts_path(firmware)
    if not path.is_file():
        raise StockInputError('No checked UI event packet contract for '+firmware)
    facts=strict_json.load(path)
    if facts.get('schema')!=1 or facts.get('firmware_id')!=firmware:
        raise StockInputError(str(path.relative_to(ROOT))+' is not this firmware\'s schema 1 facts')
    return tuple((int(facts[role]['address'],16),facts[role]['size'],facts[role]['sha256'])
                 for role in ROLES)


def ui_hold_offset(stock):
    """frame_policy's UI hold byte: the one stock's UI loop tests before it dispatches
    (X70 +0x605c, X-E2S +0x5854). The loop loads frame_policy with MOVW/MOVT, then
    MOVW rN, #offset; LDRB rN, [base, rN]; CMP rN, zero."""
    loop=stock.symbol('ui_record_dispatch_loop_candidate')
    policy=stock.symbol('frame_policy')
    code=[stock_code.instruction(stock.read,loop+at) for at in range(0,0x68,4)]
    low,high=f'#{policy&0xffff:#x}',f'#{policy>>16:#x}'
    bases={one.op_str.split(', ')[0] for one,two in zip(code,code[1:])
           if (one.mnemonic,two.mnemonic)==('movw','movt') and one.op_str.split(', ')[1]==low
           and two.op_str==one.op_str.split(', ')[0]+', '+high}
    zeros={'#0'}|{one.op_str.split(', ')[0] for one in code if one.mnemonic=='mov' and one.op_str.endswith(', #0')}
    found=set()
    for offset,load,test in zip(code,code[1:],code[2:]):
        if (offset.mnemonic,load.mnemonic,test.mnemonic)!=('movw','ldrb','cmp'):
            continue
        register,value=offset.op_str.split(', ')
        compared,zero=test.op_str.split(', ')
        if load.op_str in {f'{register}, [{base}, {register}]' for base in bases} and compared==register and zero in zeros:
            found.add(int(value.removeprefix('#'),0))
    if len(found)!=1:
        raise StockInputError('UI loop hold test differs')
    return found.pop()


def event_contract(firmware):
    registration,producer,wrapper_proof=proofs(firmware)
    stock=StockInputs(firmware)
    for address,size,expected in (registration,producer,wrapper_proof):
        if sha256(stock.read(address,size)).hexdigest()!=expected:
            raise StockInputError('Complete UI event role changed at '+hex(address))
    entry=registration[0]
    slot=stock_code.mov_pointer(stock.read,entry+8)
    handler=stock_code.mov_pointer(stock.read,entry+16)
    wrapper=stock.symbol('dispatch_device_notification')
    wrapper_slot=stock_code.mov_pointer(stock.read,wrapper+8)
    if (wrapper!=wrapper_proof[0] or not slot or slot[:2]!=('mov-pair-14','3') or not handler
            or handler[:2]!=('mov-pair-14','2') or handler[3]!=producer[0]
            or not wrapper_slot or wrapper_slot[:2]!=('mov-pair-14','3')
            or wrapper_slot[3]!=slot[3]):
        raise StockInputError('UI event producer is not the registered native callback')
    begin=producer[0]
    declaration=stock_code.instruction(stock.read,begin+0x48)
    store=stock_code.instruction(stock.read,begin+0x4c)
    copy=stock_code.instruction(stock.read,begin+0xcc)
    send=stock_code.instruction(stock.read,begin+0xdc)
    if (declaration.mnemonic!='mov' or not declaration.op_str.startswith('r3, #')
            or (store.mnemonic,store.op_str)!=('str','r3, [fp, #-0x14]')
            or copy.mnemonic!='mov' or not copy.op_str.startswith('r2, #')
            or send.mnemonic!='bl'
            or int(send.op_str.removeprefix('#'),0)!=stock.symbol('dispatch_send_message')):
        raise StockInputError('UI event length/copy/send contract differs')
    size=int(declaration.op_str.split('#')[1],0)
    if not 8<=size<=128 or int(copy.op_str.split('#')[1],0)!=size-8:
        raise StockInputError('UI event payload does not cover its two header words')
    record=dict(firmware=firmware,event_bytes=size,ui_hold_offset=ui_hold_offset(stock),callback_slot=slot[3],
        registration=dict(address=entry,size=registration[1],sha256=registration[2]),
        producer=dict(address=begin,size=producer[1],sha256=producer[2]),
        wrapper=dict(address=wrapper,size=wrapper_proof[1],sha256=wrapper_proof[2]))
    path=facts_path(firmware)
    stock.inputs[str(path.relative_to(ROOT))]=sha256(path.read_bytes()).hexdigest()
    stock.inputs[str(Path(__file__).relative_to(ROOT))]=sha256(Path(__file__).read_bytes()).hexdigest()
    return record,stock.inputs
