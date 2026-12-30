"""Native RESET action field, proved at its stock button-renderer call."""
import hashlib
from tools.bringup.locators.firmware_image import FirmwareImage
from tools.bringup.locators.instruction_contract import matched_routine, source_image

SOURCE_ENTRY=0x19ed260
SIZE=276
# Bodies whose RESET renderer renumbers stock operands: offset -> (X70 word,
# target word). X30 1.03 overlay47 0x01a14880 moves the scene-state words one
# slot (+0x1b8 -> +0x1bc), selects scene 0x41 and palette 0x33b, and renumbers
# resources 0x915.. by -0x36. X100T 1.11 overlay48 0x019d4ed8 moves the same
# words, selects scene 0x42 and palette 0x338, and renumbers the resources by
# -0x4a. X-T10 1.31 overlay48 0x01a0d2f0 draws the same background artwork
# under its own ID, 0xff0003b3 for X70 0xff0003e0 (the only X-T10 resource with
# that payload). Unlisted words follow matched_routine's masks.
DECLARED_WORDS={
    'x30-103':{0x20:(0xe59331b8,0xe59331bc),0x3c:(0xe59331bc,0xe59331c0),
               0x48:(0xe3a00049,0xe3a00041),0x9c:(0xe3a02e3e,0xe300233b),
               0xa8:(0xe3000915,0xe30008df),0xc0:(0xe3000917,0xe30008e1),
               0xc8:(0xe3000918,0xe30008e2),0xf0:(0xe300291b,0xe30028e5),
               0xf4:(0xe300391c,0xe30038e6),0xfc:(0xe300091d,0xe30008e7)},
    'x100t-111':{0x20:(0xe59331b8,0xe59331bc),0x3c:(0xe59331bc,0xe59331c0),
                 0x48:(0xe3a00049,0xe3a00042),0x9c:(0xe3a02e3e,0xe3a02fce),
                 0xa8:(0xe3000915,0xe30008cb),0xc0:(0xe3000917,0xe30008cd),
                 0xc8:(0xe3000918,0xe30008ce),0xf0:(0xe300291b,0xe30028d1),
                 0xf4:(0xe300391c,0xe30038d2),0xfc:(0xe300091d,0xe30008d3)},
    'xt10-131':{0x9c:(0xe3a02e3e,0xe30023b3)},
}

def _declared_routine(view,entry,declared,field):
    """Check the selected body word by word against X70 plus declared changes."""
    expected=list(source_image().words(SOURCE_ENTRY,SIZE//4))
    masks=[0xffffffff]*len(expected)
    for n,word in enumerate(expected):
        if n+1<len(expected) and word&0xfff00000==0xe3000000:
            high=expected[n+1]
            if high&0xfff0f000==0xe3400000|(word&0xf000):
                masks[n]=masks[n+1]=0xfff0f000
        if word>>24==0xeb:masks[n]=0xff000000
    masks[field//4]=0
    for offset,(source,target) in declared.items():
        if expected[offset//4]!=source:
            raise ValueError(f'Declared RESET source word changed at +{offset:#x}')
        expected[offset//4]=target;masks[offset//4]=0xffffffff
    words=view.words(entry,SIZE//4)
    if not all(a&m==b&m for a,b,m in zip(words,expected,masks)):
        raise ValueError(f'Instruction contract {SOURCE_ENTRY:#x}: declared body differs')
    return dict(address=entry,size=SIZE,sha256=hashlib.sha256(view.read(entry,SIZE)).hexdigest(),
                declared={hex(offset):hex(target) for offset,(_,target) in declared.items()})

def action_layout(stock,view=None):
    from decomp.mods.lib.resources.stock_choice_inputs import StockInputError
    row=stock.rows.get('overlay_render_secondary_message_915')
    if row is None:
        # A body whose map lacks the renderer has no checked RESET action field.
        raise StockInputError(f'{stock.firmware_id}: eligible stock choice symbol unavailable: '
                              'overlay_render_secondary_message_915')
    view=view or FirmwareImage(stock.firmware_id,unit=row.get('other_unit','main'))
    entry=stock.symbol('overlay_render_secondary_message_915') if row.get('other_unit','main')=='main' else int(row['other_address'],0)
    instruction,=view.instructions(entry+0xdc,4)
    if (instruction.mnemonic!='movw' or instruction.op_str.split(',')[0]!='r3'
            or instruction.operands[1].type!=2 or instruction.operands[1].imm%4):
        raise ValueError('RESET action field lacks its aligned native offset')
    offset=instruction.operands[1].imm
    declared=DECLARED_WORDS.get(stock.firmware_id)
    if declared is None:
        _,proof=matched_routine(view,[(entry,view.read(entry,SIZE))],SOURCE_ENTRY,SIZE,
            scalar_fields={0xdc:('movw','r3',{offset})})
    else:
        proof=_declared_routine(view,entry,declared,0xdc)
    pointers=view.constants(entry+0xd0,8)
    if len(pointers)!=1 or pointers[0]['value']!=stock.symbol('ov48_parameters'):
        raise ValueError('RESET action field uses an unexpected parameter pointer')
    # The whole routine proves LDR r2,[pointer], LDR r3,[r2,r3], STR r3,[sp]
    # and its use as argument five of the native two-button renderer.
    return offset,dict(function=proof,parameters=pointers[0]['value'],offset=offset)
