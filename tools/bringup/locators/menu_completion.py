"""Checked EXR II RAM layout for passive menu-frame completion observations."""
from hashlib import sha256
from functools import lru_cache

from .firmware_image import FirmwareImage
from .instruction_contract import matched_routine, source_image
from .kernel_data import locate as kernel_layout
from tools import firmware_registry as registry


def stage_switch(view):
    """Prove the complete six-entry stage switch, including its jump table."""
    prefix=source_image().read(0x972a58,24)
    matches=[]
    for base,raw in view.regions:
        offset=0
        while (found:=raw.find(prefix,offset))>=0:
            offset=found+4;address=base+found;values=[]
            try:
                for target in view.pointers(address+24,6):
                    if not address+48<=target<address+100:break
                    instruction=view.instructions(target,4)[0]
                    if (instruction.mnemonic!='mov'or instruction.op_str.split(',')[0]!='r0'
                            or instruction.operands[1].type!=2):break
                    values.append(instruction.operands[1].imm)
            except (ValueError,IndexError):continue
            if values==[1,2,0,3,4,5]:
                matches.append(dict(address=address,size=104,sha256=sha256(view.read(address,104)).hexdigest()))
    if len(matches)!=1:raise ValueError('Menu completion requires one checked render-stage switch')
    return matches[0]


@lru_cache(maxsize=None)
def display_wait_layout(firmware_id):
    """Locate the stock callback's next-edge queue using checked instructions."""
    view = FirmwareImage(firmware_id)
    event, event_proof = matched_routine(view, view.regions, 0x973a6c, 24)
    callback, callback_proof = matched_routine(view, view.regions, 0x973c2c, 64,
        scalar_fields={12:('movw','r3',{event & 0xffff}),16:('movt','r3',{event >> 16})})
    targets = {row['value'] for row in view.constants(callback, 64) if row['register'] == 'r3'}
    if targets != {event}:
        raise ValueError('Post-display callback does not schedule the checked flag poster')
    call = view.instructions(callback + 0x34, 4)[0]
    if call.mnemonic != 'bl':
        raise ValueError('Post-display callback does not call the checked scheduler')
    target = call.operands[0].imm
    schedule, schedule_proof = matched_routine(view, [(target,view.read(target,80))], 0x95fab0, 80)
    store_address = schedule + 0x194
    stores, stores_proof = matched_routine(view, [(store_address,view.read(store_address,20))], 0x95fc44, 20)
    if stores != schedule + 0x194:
        raise ValueError('Post-display scheduler request layout differs')
    # The exact LDR r3,[pc,#0x304] lies at schedule+0x64. Its literal
    # selects normal[1], four 16-byte records: handle, priority, target, flags.
    queue_load = view.instructions(schedule + 0x64, 4)[0]
    reference = source_image().instructions(0x95fb14, 4)[0]
    # The literal-pool offset moves with the surrounding function, so compare
    # the load and the queue choice it feeds instead of the encoded offset.
    if (queue_load.mnemonic != reference.mnemonic
            or queue_load.op_str.split(',')[0].strip() != 'r3'
            or not queue_load.op_str.startswith('r3, [pc,')):
        raise ValueError('Post-display scheduler queue load differs')
    following = [(ins.mnemonic, ins.op_str) for ins in view.instructions(schedule + 0x68, 12)]
    if following != [('sub', 'r8, r3, #0x40'), ('cmp', 'r1, #0'), ('moveq', 'r8, r3')]:
        raise ValueError('Post-display scheduler queue choice differs')
    constants = view.constants(schedule + 0x64, 4)
    if len(constants) != 1 or constants[0]['register'] != 'r3':
        raise ValueError('Post-display scheduler queue is unresolved')
    queue = constants[0]['value']
    if not 0 < queue < 0x20000000 - 64 or queue & 3:
        raise ValueError('Post-display scheduler queue is outside RAM')
    bases = {row['value'] for row in view.constants(schedule,80) if row['register']=='r3'}
    if len(bases)!=1:raise ValueError('Post-display request sequence is unresolved')
    counter = next(iter(bases)) + 12  # checked prefix loads next_handle at base+12
    return dict(queue=queue, event=event, counter=counter, proofs=dict(callback=callback_proof,
        event=event_proof, scheduler=schedule_proof, stores=stores_proof,
        queue_load=dict(address=queue_load.address, size=4,
            sha256=sha256(bytes(queue_load.bytes)).hexdigest(), queue=queue)))


def _ui_task_entry(view):
    """The UI task entry, by its loop prefix or else by its task creator.

    Bodies recompiled with other register allocation keep the creator
    (X70 0x103ac90, 120 bytes) word for word except the task-ID range limit
    at +0x14 (X70 0x5c, X30 0x54); the entry is its movw/movt at +0x54."""
    try:
        return matched_routine(view,view.regions,0xf87a9c,64)
    except ValueError as error:
        prefix_error=error
    try:
        creator,proof=matched_routine(view,view.regions,0x103ac90,0x78,
            scalar_fields={0x14:('mov','r3',{0x5c,0x54})})
    except ValueError as error:
        raise ValueError(f'UI task entry: {prefix_error}; creator: {error}') from error
    entries={row['value']for row in view.constants(creator+0x54,8)if row['register']=='r3'}
    if len(entries)!=1:raise ValueError('UI task creator has no unique entry constant')
    entry,=entries
    if view.function_ranges(entry)[0][0]!=entry:
        raise ValueError('UI task creator entry does not start a complete function')
    return entry,dict(proof,entry=entry,kind='task-creator')


def _overlay_task_entry(firmware_id,view):
    """The UILIB task entry in the one mapped unit holding it (X70 0x19d77d4).

    The bank differs per body: X70 keeps it in main, X-T1 in overlay46, and
    the XE2/X30 families in their own overlay banks."""
    units=registry.unit_names(view.entry)
    matches=[]
    for image in [view]+[FirmwareImage(firmware_id,unit=unit)for unit in units
                         if unit.startswith('overlay')]:
        try:matches.append(matched_routine(image,image.regions,0x19d77d4,24))
        except ValueError:continue
    if len(matches)!=1:raise ValueError(f'UILIB task entry: {len(matches)} overlay matches')
    return matches[0]


def locate(firmware_id):
    """No CPU execution, memory writes, device observations or model history."""
    view=FirmwareImage(firmware_id)
    if view.entry['generation']['processor']!='EXR Processor II':
        raise ValueError('Menu completion has no checked processor layout')
    kernel=kernel_layout(view);proofs=dict(kernel=kernel['proofs']);entries={}
    reference={row['name']:row['sha256']for row in source_image().entry['unpack']['raw_units']}
    if any(kernel['proofs'][unit]['image']['sha256']!=reference[unit]for unit in ('kernel0','kernel1')):
        raise ValueError('Menu completion lacks checked kernel task-state semantics')
    entries['main_ui'],proofs['main_ui']=_ui_task_entry(view)
    entries['vglib'],proofs['vglib']=matched_routine(view,view.regions,0x973008,424)
    # The reference overlay is part of its main map; peer overlays may be
    # independently registered banks. Select the bank holding the task.
    entries['uilib'],proofs['uilib']=_overlay_task_entry(firmware_id,view)
    next_buffer,proofs['next_buffer']=matched_routine(view,view.regions,0x972a24,52)
    bases={item['value']for item in view.constants(next_buffer,52)if item['register']=='r3'}
    if len(bases)!=1:raise ValueError('Menu completion lacks one render-state base')
    render_base,=bases
    # These whole instruction spans independently pin the current-source
    # load, surface-object lookup, object buffer +0x1c and buffer flip +0x160.
    for name,address,size in [('current_source',0x97358c,20),('surface_object',0x9735a8,160),
                              ('dual_surfaces',0x973710,40),('buffer_flip',0x97385c,28),
                              ('display_wait',0x973888,56)]:
        _,proofs[name]=matched_routine(view,view.regions,address,size)
    proofs['stage_switch']=stage_switch(view)
    selection,proofs['display_selection']=matched_routine(view,view.regions,0x967f04,0x5c)
    group,proofs['display_shadow']=matched_routine(view,view.regions,0x9628e4,0xdc)
    def one_base(address,size,register):
        values={row['value']for row in view.constants(address,size)
                if row['register']==register and 0x100000<=row['value']<0x20000000}
        if len(values)!=1:raise ValueError('Menu completion has no unique checked display RAM base')
        return next(iter(values))
    phase=display_wait_layout(firmware_id)
    proofs['display_phase']=phase['proofs']
    selector=one_base(selection,0x5c,'r3')
    shadow=one_base(group,0xdc,'r3')
    return dict(firmware_id=firmware_id,firmware_sha256=view.entry['source']['sha256'],
        tasks=dict(entries=entries,tables=[dict(core=core,base=kernel['proofs']['kernel'+str(core)]['table']['address'],
            count=kernel['proofs']['kernel'+str(core)]['table']['count'],stride=56)for core in (0,1)],
            descriptor_offset=8,entry_offset=8,status_offset=12,queue_wait=0x12),
        display=dict(saved_bank=shadow,lcd_selector=selector+0x10,bridge_mode=selector+0x2c,
                     queue=phase['queue'],event=phase['event'],counter=phase['counter']),
        render=dict(base=render_base,current_source=128,current_buffer=352,surface_objects=192,
                    object_buffer=28,transition_active=60),proofs=proofs)
