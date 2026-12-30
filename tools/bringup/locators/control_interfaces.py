"""Checked ARM input interfaces outside the digital-key scanner table.

These are static firmware observations. No runtime device reads these records.
"""
import hashlib
import struct

from tools.code_shape import Shape

from .control_predicates import arm_call, movw_immediate
from .service_session import inspect


def proof(corpus, address, size):
    raw = corpus.read(address, size)
    return dict(address=address, size=size, sha256=hashlib.sha256(raw).hexdigest())


def window(corpus, entry, expected):
    """Relocatable ARM witness; open words are checked by the caller."""
    words = struct.unpack('<'+'I'*len(expected), corpus.read(entry, 4*len(expected)))
    if isinstance(expected, Shape):
        if not expected.matches(words):
            raise ValueError(f'Unrecognized ARM physical-input witness at {entry:#x}')
        return words
    for index,(want,got) in enumerate(zip(expected,words)):
        if want is not None and want != got:
            raise ValueError(f'Unrecognized ARM physical-input witness at {entry+index*4:#x}: {got:#010x}, expected {want:#010x}')
    return words


def address_pair(corpus, entry, register, condition=0xe):
    low, high = struct.unpack('<II', corpus.read(entry, 8))
    prefix = condition << 28
    if (low & 0xfff0f000 != prefix | 0x03000000 | register << 12
            or high & 0xfff0f000 != prefix | 0x03400000 | register << 12):
        raise ValueError('Physical-input address is not a checked MOVW/MOVT pair')
    return movw_immediate(low) | movw_immediate(high) << 16



def branch(corpus, address, target, condition=14):
    displacement=(target-address-8)//4
    expected=condition<<28 | 0x0a000000 | (displacement&0xffffff)
    window(corpus,address,(expected,))


def named_entry(corpus, name):
    from .control_inputs import members
    entries=members(corpus,name)
    if len(entries)!=1:raise ValueError('Physical interface requires one '+name+' candidate')
    return entries[0]


def arm_encoders(corpus, gpio):
    """Locate either checked ARM record decoder without assuming its register allocation."""
    from .input_transition32 import locate as direct_transitions

    try:
        return _arm_record_encoders(corpus, gpio)
    except ValueError:
        direct = direct_transitions(corpus, gpio)
        if direct:
            return direct
        raise


def _arm_record_encoders(corpus, gpio):
    from .control_inputs import members
    view = inspect(corpus)
    def initialize(entry):
        # Count, 28-byte stride, enabled byte, descriptor and initial samples.
        window(corpus, entry+0x18, (0xe5921000, 0xe5831004))
        window(corpus, entry+0x5c, (0xe0645184, 0xe0885105, 0xe5d53009,
            0xe3530001, None, 0xe595600c, 0xe5963000, 0xe1c531b2))
        window(corpus, entry+0x108, (0xe1a00006, 0xe3a01000, 0xe1a02001,
            None, 0xe6ef0070, 0xe5c50017, 0xe5c50015))
        branch(corpus,entry+0x6c,entry+0x124,1)
        count_address = address_pair(corpus, entry+0x10, 2)
        if address_pair(corpus, entry+0x54, 7) != count_address:
            raise ValueError('Encoder loop uses a different count')
        count = corpus.words(count_address, 1)[0]
        if not 1 <= count <= 32:raise ValueError('Encoder record count exceeds its bound')
        base = address_pair(corpus, entry+0x4c, 8)
        decoder = address_pair(corpus, entry+0x154, 2)
        if address_pair(corpus, decoder+0x30, 8) != base or address_pair(corpus,decoder+0xc,3) != count_address:
            raise ValueError('Encoder worker does not scan the initialized records')
        # The ordinary decoder compares transition[new * stride + old] to
        # the record event, resets its group latch at the declared phases,
        # and honors the descriptor guard before dispatching the record key.
        window(corpus,decoder+0x118,(0xe599200c,0xe7922103,0xe3520001,
            0x05d52008,0x02822002,0x03a01000,0x051b007c,0x07801102))
        window(corpus,decoder+0x14c,Shape(12, (6, 10), 'a1a3e7b6fc11a0ae362e98b5c276fc2124ccda35f4bba73ba10c1b1f65bab8ee'))
        branch(corpus,decoder+0x164,decoder+0x220,1)
        branch(corpus,decoder+0x174,decoder+0x17c,0)
        dispatcher = arm_call(entry+0x114, corpus.words(entry+0x114, 1)[0])
        words = window(corpus, dispatcher+0x30,
            (0xe5900024, 0xe5dc1004, 0xe3a020ff, None, 0xe8bd8800))
        sampler = arm_call(dispatcher+0x3c, words[3])
        words = window(corpus, sampler+0x30, (0xe5904008, 0xe5940000, None,
            0xe1a05000, 0xe5940004, None, 0xe6ef5075, 0xe1801085, 0xe2011003))
        if arm_call(sampler+0x38, words[2]) not in gpio or arm_call(sampler+0x44, words[5]) not in gpio:
            raise ValueError('Encoder does not sample two checked GPIO inputs')
        # The sampler looks up the raw pair in the four-state permutation.
        window(corpus, sampler+0xc0, Shape(11, (4, 5, 8), '5a95ee238efc41eda486b0ecd0da17f0f6c26f09124b1c3a83e97d8db0152d89'))
        branch(corpus,sampler+0xd0,sampler+0xe4,1)
        branch(corpus,sampler+0xd4,sampler+0xf8)
        branch(corpus,sampler+0xe0,sampler+0x100,0)
        result = {}
        for index in range(count):
            address = base + index*28
            raw = corpus.read(address, 28)
            if raw[9] != 1:continue
            event, kind = struct.unpack_from('<II', raw)
            descriptor = struct.unpack_from('<I', raw, 12)[0]
            key, stride, transitions, reset, init, guard, configure, notify, interface, request = corpus.words(descriptor, 10)
            # Other enabled descriptors (for example the MF transport) remain
            # distinct. Only a GPIO pair with ordinary transition events fits.
            if interface != 0 or kind != 0 or stride != 4 or notify or raw[20] == 255:continue
            phases, source_kind, sources = corpus.words(request, 3)
            if source_kind != 0:continue
            permutation = corpus.read(phases, 4)
            pins = corpus.words(sources, 2)
            table = corpus.read(transitions, 16)
            resets = corpus.words(reset, 4)
            if sorted(permutation) != [0,1,2,3] or any(p>>16 >= 16 or p&0xffff >= 16 for p in pins) or pins[0] == pins[1]:
                raise ValueError('Invalid GPIO quadrature descriptor')
            transition = struct.unpack_from('<H', raw, 16)[0]
            if transition not in (1,2) or not any(value == transition for value in table):
                raise ValueError('Relative event has no transition in its descriptor')
            source = dict(kind='gpio_quadrature', pins=[dict(port=p>>16,pin=p&0xffff) for p in pins],
                phase_map=list(permutation), transitions=list(table), reset=list(resets), event=transition,
                guard=guard, threshold=raw[20], proof=dict(initializer=proof(corpus,entry,view.size(entry)),
                    decoder=proof(corpus,decoder,view.size(decoder)),
                    sampler=proof(corpus,sampler,view.size(sampler)), count=proof(corpus,count_address,4),
                    record=proof(corpus,address,28), descriptor=proof(corpus,descriptor,40),
                    request=proof(corpus,request,12), pins=proof(corpus,sources,8),
                    phases=proof(corpus,phases,4), transitions=proof(corpus,transitions,16),
                    reset=proof(corpus,reset,16)))
            result[event] = [source]
        if not result:raise ValueError('No enabled GPIO quadrature event')
        return result
    return view.choose('input_initialize_state', members(corpus,'input_initialize_state'), initialize)


# Reviewed relocations of the analog encoder functions, keyed by the X-series
# digest above. X100T 1.11 (0x945648 sampler, 0x9453CC threshold initializer,
# 0x947AD0 calibration reader, 0x9455FC configure, 0x945894 notify) has the
# same sizes and logic: both channels through the identical ADC read and
# Schmitt comparator into a two-bit phase, centers and hysteresis from tag
# pairs, configure loading timeout (x10), edges per step and direction, and
# notify counting signed table transitions until the step count posts the key.
# Only call offsets and data addresses differ. Reviewed 2026-11-13.
RELOCATED_ANALOG = {
    # sample: X100T 1.11 0x945648
    '0bc04c73620a7b5e69ad9fa0801a5886126d2c554860b8b99e419a9618785fc7': ('0b15128ab15a01e9e10b4567583b58bb9374412deb5d5f86c54635137e42504c',),
    # initializer: X100T 1.11 0x9453cc
    '073462957b2d12f4df1ab33d5d9033630dbc907469a10b25e4da0d734362dc2b': ('70d7ff86af949567140de6c6e5547c8c19d04e578d732b1d875b419760f056e0',),
    # reader: X100T 1.11 0x947ad0
    '21e0488b96cb6472a56c3cdddcc921d521cdede2764dc39de301f0f2c8951031': ('8b82f2aeefb08dc4e20eee682bc01641ea30072e889aaabdc860f72e7716b50f',),
    # configure: X100T 1.11 0x9455fc
    '8f59ab38915a44610498ff8302e8d65dfd46cac27e6d4f1c2f06a4425a11ecdc': ('5d5467344f2109d08a57a087fcc0eb57f73d73554bb9eec391e6fa87d47eca1f',),
    # notify: X100T 1.11 0x945894
    '63c83a943f21f616814428da86b15704c0bf30dcb1bd4c335f01a76dfc8b5ac2': ('ffdfbc75412a100f4d67cf5922c70af61fbe98c018ab9d052d4765084c45f164',),
}


def analog_transition_source(corpus, descriptor, dispatcher, initializer):
    """Recognize the reviewed analog Schmitt/edge-accumulator implementation.

    These complete code identities prove the ADC MMIO reads, calibrated Schmitt
    comparisons, signed direction and edge-count notification. Other callback
    implementations remain unlocated rather than inheriting these semantics.
    """
    def checked(address,size,digest):
        value=proof(corpus,address,size)
        if value['sha256']!=digest and value['sha256'] not in RELOCATED_ANALOG.get(digest,()):
            raise ValueError('Analog encoder callback differs from its reviewed implementation')
        return value
    enabled,stride,table,init,guard,configure,notify,kind,request=corpus.words(descriptor,9)
    if (enabled,stride,init,guard,kind)!=(1,4,0,0,2):
        raise ValueError('Analog encoder descriptor has a different dispatch contract')
    sample=arm_call(dispatcher+0x5c,corpus.words(dispatcher+0x5c,1)[0])
    sample_proof=checked(sample,208,'0bc04c73620a7b5e69ad9fa0801a5886126d2c554860b8b99e419a9618785fc7')
    schmitt=arm_call(sample+0xa0,corpus.words(sample+0xa0,1)[0])
    schmitt_proof=checked(schmitt,84,'803487f2beee7efba16a06c9afb3bc12782e76e5c0118dcd93229b978645c40d')
    adc=arm_call(sample+0x74,corpus.words(sample+0x74,1)[0])
    adc_proof=checked(adc,56,'b4517ab4fbdfe591f1c330e33b3160aee983e5e9b9b8e9627ea2d5346d6a853a')
    initializer_proof=checked(initializer,380,'073462957b2d12f4df1ab33d5d9033630dbc907469a10b25e4da0d734362dc2b')
    reader=arm_call(initializer+0x40,corpus.words(initializer+0x40,1)[0])
    reader_proof=checked(reader,32,'21e0488b96cb6472a56c3cdddcc921d521cdede2764dc39de301f0f2c8951031')
    if arm_call(configure+0x14,corpus.words(configure+0x14,1)[0])!=reader:
        raise ValueError('Analog encoder configuration uses a different calibration source')
    # The descriptor configure callback loads the event counter and direction;
    # its matching initializer loads the two centers and hysteresis.
    configure_proof=checked(configure,76,'8f59ab38915a44610498ff8302e8d65dfd46cac27e6d4f1c2f06a4425a11ecdc')
    notify_proof=checked(notify,456,'63c83a943f21f616814428da86b15704c0bf30dcb1bd4c335f01a76dfc8b5ac2')
    phases,source_kind,sources,state=corpus.words(request,4)
    if source_kind!=1 or list(corpus.read(phases,4))!=[0,1,2,3]:
        raise ValueError('Analog encoder does not select the reviewed raw phase sampler')
    first,second,calibrated,tags,thresholds=corpus.words(sources,5)
    if calibrated!=1 or first==second or max(first,second)>11:
        raise ValueError('Analog encoder channels or calibrated source kind differ')
    offsets=corpus.words(tags,7)
    if offsets[1]!=offsets[0]+1 or offsets[3]!=offsets[2]+1 or offsets[5]!=offsets[4]+1:
        raise ValueError('Analog encoder calibration word offsets are not contiguous')
    # configure uses MOVW r0, #tag for timeout, count, then direction.
    count_tag=movw_immediate(corpus.words(configure+0x24,1)[0])
    direction_tag=movw_immediate(corpus.words(configure+0x30,1)[0])
    return dict(kind='adc_transition',channels=[first,second],
        phase_map=list(corpus.read(phases,4)),transitions=list(corpus.read(table,16)),
        calibration_offsets=dict(centers=[offsets[0],offsets[2]],offset=offsets[4],
            hysteresis=offsets[6],edges_per_step=count_tag,direction=direction_tag),
        proof=dict(sampler=sample_proof,schmitt=schmitt_proof,adc=adc_proof,
            threshold_initializer=initializer_proof,calibration_reader=reader_proof,
            configure=configure_proof,notify=notify_proof,descriptor=proof(corpus,descriptor,36),
            request=proof(corpus,request,16),sources=proof(corpus,sources,20),tags=proof(corpus,tags,28)))


def arm_transition_encoder(corpus, gpio):
    """Prove an unlatched record decoder whose events occur on Gray half-cycles."""
    from .control_inputs import members
    from .input_transition32 import sampler, edge_events
    view=inspect(corpus)
    def initialize(entry):
        window(corpus,entry,Shape(24, (2, 3, 4, 5, 11, 12, 13, 14), '5ac23f69bbe3fd569ccc601ac2cb615e79186c9f34cea3907430aed1d7f24069'))
        count_address=address_pair(corpus,entry+0x10,2)
        base=address_pair(corpus,entry+0x2c,8)
        if address_pair(corpus,entry+0x34,7)!=count_address:
            raise ValueError('Transition initializer has inconsistent record counts')
        window(corpus,entry+0x60,Shape(33, (14, 18, 21), '466d682c45a794e936e4593c1140a180b907e4c461575931d62771ff5c4329c4'))
        tail=window(corpus,entry+0xe4,Shape(11, (3,), '26037b6c79029228b6c3b8f734f2c07ffcc0226989ff2a8a6d09bc813bab6e0d'))
        dispatcher=arm_call(entry+0xf0,tail[3])
        dispatch=window(corpus,dispatcher,Shape(16, (14,), '03848e7734a59cc67342f1ac67eec96122288bb48375a8c37498a48228557245'))
        sample=arm_call(dispatcher+0x38,dispatch[14])
        sample_proof=sampler(corpus,sample,gpio)
        registration=window(corpus,entry+0x128,(0xe3a00001,0xe3a01002,None,None,None))
        worker=address_pair(corpus,entry+0x130,2)
        arm_call(entry+0x138,registration[4])
        window(corpus,worker,Shape(48, (3, 4, 12, 13, 14, 15, 17, 18, 39), '7c455d666bcacfa6a6859d420035b057515755a01f20e2921f3e9b995b823c2d'))
        if (address_pair(corpus,worker+0xc,3)!=count_address
                or address_pair(corpus,worker+0x30,8)!=base
                or address_pair(corpus,worker+0x44,6)!=count_address
                or arm_call(worker+0x9c,corpus.words(worker+0x9c,1)[0])!=dispatcher):
            raise ValueError('Transition worker does not scan the initialized records')
        window(corpus,worker+0xc0,Shape(69, (54,), '3ca407ef0ce85acda4c9b738bfb2a22b25678cf9d68652c9eab0304154645885'))
        arm_call(worker+0x198,corpus.words(worker+0x198,1)[0])
        count=corpus.words(count_address,1)[0]
        if not 1<=count<=32:raise ValueError('Transition record count exceeds its bound')
        result={};groups={}
        for index in range(count):
            address=base+28*index;raw=corpus.read(address,28)
            event,flags=struct.unpack_from('<II',raw)
            if flags or raw[9]!=1:continue
            descriptor=struct.unpack_from('<I',raw,12)[0]
            enabled,stride,table,init,guard,configure,notify,kind,request=corpus.words(descriptor,9)
            if kind==2:
                try:
                    initializer=arm_call(entry+0xb4,corpus.words(entry+0xb4,1)[0])
                    source=analog_transition_source(corpus,descriptor,dispatcher,initializer)
                except ValueError as error:
                    corpus.diagnostics.append(dict(locator='controls.analog_encoder',entry=descriptor,rejected=str(error)))
                    continue
                if raw[20]!=255:raise ValueError('Analog encoder no longer uses its notification callback')
                transition=struct.unpack_from('<H',raw,16)[0]
                if transition not in (1,2):raise ValueError('Analog encoder has no direction event')
                groups.setdefault(descriptor,[]).append((transition,raw[8]))
                source['event']=transition
                source['proof'].update(initializer=proof(corpus,entry,0x180),
                    worker=proof(corpus,worker,0x1d4),record=proof(corpus,address,28))
                result[event]=[source]
                continue
            if (enabled,stride,init,configure,notify,kind)!=(1,4,0,0,0,0):continue
            if raw[20]!=1:raise ValueError('Unlatched transition debounce is not one sample')
            window(corpus,guard,(0xe52db004,0xe28db000,0xe3a00000,
                0xe28bd000,0xe8bd0800,0xe12fff1e))
            phases,source_kind,sources=corpus.words(request,3)
            if source_kind!=0:continue
            values=list(corpus.read(phases,4));transitions=list(corpus.read(table,16))
            pins=corpus.words(sources,2)
            if pins[0]==pins[1] or any(pin>>16>=16 or pin&0xffff>=16 for pin in pins):
                raise ValueError('Transition GPIO pin pair is invalid')
            edges,polarity=edge_events(values,transitions)
            transition=struct.unpack_from('<H',raw,16)[0]
            if transition not in polarity.values():raise ValueError('Transition record has no detent event')
            groups.setdefault(descriptor,[]).append((transition,raw[8]))
            result[event]=[dict(kind='gpio_transition',pins=[dict(port=p>>16,pin=p&0xffff) for p in pins],
                phase_map=values,transitions=transitions,event=transition,guard=guard,threshold=1,
                proof=dict(initializer=proof(corpus,entry,0x180),dispatcher=proof(corpus,dispatcher,64),
                    sampler=sample_proof,worker=proof(corpus,worker,0x1d4),record=proof(corpus,address,28),
                    descriptor=proof(corpus,descriptor,36),request=proof(corpus,request,12),
                    phases=proof(corpus,phases,4),transitions=proof(corpus,table,16),
                    pins=proof(corpus,sources,8),guard=proof(corpus,guard,24),edges_per_step=edges))]
        if not groups or any(len(rows)!=2 or {row[0] for row in rows}!={1,2}
                or len({row[1] for row in rows})!=1 for rows in groups.values()):
            raise ValueError('Transition decoder lacks both events in one physical group')
        return result
    return view.choose('input_initialize_state',members(corpus,'input_initialize_state'),initialize)


def arm_touch(corpus):
    from .control_inputs import members
    view=inspect(corpus)
    def locate(task):
        # Successful semaphore acquisition leaves r0=0. The following call
        # reads eleven bytes from register zero; it is not an address guess.
        words=window(corpus,task+0x1fc,(0xe3500000,0x13e040fe,None,
            0xe3a0100b,0xe24b2030,None))
        branch(corpus,task+0x204,task+0x4d8,1)
        reader=arm_call(task+0x210,words[5])
        words=window(corpus,reader,Shape(23, (8, 11, 14, 15, 18), '9bf29ca490092fcf3ef9d098dce4bfb5dca01118da0327f3bd49e1aab2a819cd'))
        if words[8]&0xffffff00 != 0xe3a00000 or words[15]!=words[8]:
            raise ValueError('Touch register reader uses inconsistent bus endpoints')
        branch(corpus,reader+0x38,reader+0x54,1)
        endpoint=words[8]&255
        receive=arm_call(reader+0x48,words[18])
        window(corpus,receive+0x3c,(0xe0800080,None,None,0xe0835100))
        bus_table=address_pair(corpus,receive+0x40,3)
        endpoint_address=bus_table+endpoint*12
        address,mode,channel=corpus.words(endpoint_address,3)
        if address>=128 or channel>=2 or mode not in (0,1):raise ValueError('Invalid touch bus descriptor')
        # Report decoding proves both twelve-bit coordinate pairs and the
        # two-contact active masks; the firmware still performs the decoding.
        window(corpus,task+0x25c,Shape(13, (7, 12), '06b912207e8d6b657e8fed5c41e8694a3707b3c62f634abd806f2fd33c682d56'))
        # Calls are identified from the checked decoding window above.
        convert_x=arm_call(task+0x278,corpus.words(task+0x278,1)[0])
        convert_y=arm_call(task+0x28c,corpus.words(task+0x28c,1)[0])
        def coordinate(entry,offset):
            words=window(corpus,entry,(0xe52db004,0xe28db000,None,None,
                0xe1d333d0+offset,0xe0800003,0xe6bf0070,0xe1c00fc0,None,
                0xe1500002,0xa1a00002,0xe6ff0070,0xe28bd000,0xe8bd0800,0xe12fff1e))
            if words[8]&0xfff0f000 != 0xe3002000:raise ValueError('Touch coordinate bound is not literal')
            return movw_immediate(words[8])+1,address_pair(corpus,entry+8,3)
        width,state=coordinate(convert_x,0)
        height,other=coordinate(convert_y,1)
        if other!=state:raise ValueError('Touch coordinates use different calibration states')
        if address_pair(corpus,task+0x10,5)!=state:raise ValueError('Touch calibration writes a different state')
        window(corpus,task+0x228,(0xe55b3030,0xe3530002,None))
        branch(corpus,task+0x230,task+0x3e0,8)
        tags=[]
        for offset,field in ((0x5c,0x30),(0x68,0x31)):
            raw=corpus.words(task+offset,3)
            if raw[0]&0xfff0f000 != 0xe3000000 or raw[2] != 0xe5c50000|field:
                raise ValueError('Touch coordinate calibration is not a checked byte tag')
            if arm_call(task+offset+4,raw[1]) not in members(corpus,'read_cfgdata_byte'):
                raise ValueError('Touch calibration does not use the checked configuration reader')
            tags.append(movw_immediate(raw[0]))
        registration=arm_call(task+0xe4,corpus.words(task+0xe4,1)[0])
        window(corpus,registration,(0xe92d4800,0xe28db004,0xe2501000,None))
        branch(corpus,registration+0xc,registration+0x3c,1)
        words=window(corpus,registration+0x3c,(None,0xe59f2004,None,0xe8bd8800))
        if words[0]&0xffffff00 != 0xe3a00000:raise ValueError('Touch IRQ has no literal logical selector')
        logical=words[0]&255
        configure=arm_call(registration+0x44,words[2])
        window(corpus,configure+0x4c,(0xe0801080,0xe1a01101,0xe0832001,
            0xe7936001,0xe5927004,0xe5928008))
        irq_table=address_pair(corpus,configure+0x44,3)
        irq_address=irq_table+logical*12
        irq,priority,irq_mode=corpus.words(irq_address,3)
        if irq>=128 or priority>=16 or irq_mode>3:raise ValueError('Invalid touch IRQ descriptor')
        # The task clears one 28-byte decoded report with its state fill, then
        # stores each accepted report there: report byte 0 (the contact count),
        # and per contact an active byte and the converted 16-bit x and y.
        decoded=address_pair(corpus,task+0x4c,0)
        window(corpus,task+0x54,(0xe3a0201c,))
        if arm_call(task+0x58,corpus.words(task+0x58,1)[0])!=arm_call(task+0x24,corpus.words(task+0x24,1)[0]):
            raise ValueError('Touch report is not cleared by the task state fill')
        if address_pair(corpus,task+0x128,7)!=decoded:raise ValueError('Touch decoder writes a different report')
        window(corpus,task+0x23c,(0xe55b3030,0xe5c73000))
        for offset,store in ((0x290,0xe1c700bc),(0x2b4,0xe1c701b6),(0x2c8,0xe1c701b8),
                             (0x338,0xe5c7a008),(0x3bc,0xe5c79014)):
            window(corpus,task+offset,(store,))
        return dict(kind='prefixed_touch',address=address,channel=channel,mode=mode,register=0,
            report_bytes=11,contacts=2,coordinate_bits=12,width=width,height=height,offset_tags=tags,
            irq=irq,priority=priority,irq_mode=irq_mode,decoded=dict(address=decoded,count=0,
                contacts=[dict(active=8,x=10,y=12),dict(active=20,x=22,y=24)]),
            proof=dict(task=proof(corpus,task,view.size(task)),
                reader=proof(corpus,reader,view.size(reader)),bus=proof(corpus,receive,view.size(receive)),
                endpoint=proof(corpus,endpoint_address,12),registration=proof(corpus,registration,view.size(registration)),
                irq_dispatch=proof(corpus,configure,view.size(configure)),irq=proof(corpus,irq_address,12),
                x=proof(corpus,convert_x,view.size(convert_x)),y=proof(corpus,convert_y,view.size(convert_y))))
    return view.choose('touch_panel_task',members(corpus,'touch_panel_task'),locate)


def arm_power(corpus):
    from .control_inputs import members
    from . import serial_status
    view=inspect(corpus)
    def locate(entry):
        cached,mask=serial_status.predicate(corpus,entry)
        if mask!=1:raise ValueError('Power predicate does not test status bit 0')
        stores=serial_status.writers(corpus,cached)
        sources={(store['field'],store['reader']) for store in stores}
        if len(sources)!=1:raise ValueError('Power latch has no single checked field writer')
        (field,reader),=sources
        status=serial_status.field(corpus,field,reader)
        # Derive both callers from writes to this exact latch. Function
        # families can be absent even when both checked call sites exist.
        sites = {store['site'] for store in stores}
        def writer(offset):
            entries = [site-offset for site in sites if site-offset in view.functions]
            if len(entries) != 1:
                raise ValueError('No unique power latch writer at the expected offset')
            return entries[0]
        init = writer(8)
        poll = writer(0x50)
        if init == poll:
            raise ValueError('Power switch needs distinct initial and live samples')
        # GPIO 0.5 reloads the eight-sample hold counter. Its countdown
        # keeps the same serial latch current during shutdown.
        words = window(corpus, poll+8, Shape(18, (1, 4, 5, 9, 10, 14, 15), 'a54e5b545693fe5f74cf3d928aafb3a9e136671dd215b9547e5e8a801b6ddd5a'))
        hold = address_pair(corpus, poll+0x18, 3)
        if hold != address_pair(corpus, poll+0x2c, 3) or hold != address_pair(corpus, poll+0x40, 2):
            raise ValueError('Different power sample counters')
        # Boot variants have different mode tables. Both end with the
        # same saved GPIO check, relative to the end of the routine.
        def boot_inputs(start):
            check = start + view.size(start) - 36
            window(corpus, start+0x4c, (0xe59310c0,))
            window(corpus, check-16, (0xe5933000, 0xe2433002, 0xe3530001, None,
                None, None, 0xe5933000, 0xe3130020, None, None, 0x03a02004, 0x05832000))
            saved = address_pair(corpus, check, 3)
            if saved != address_pair(corpus, start+0x44, 3):
                raise ValueError('Power snapshot and saved GPIO bases differ')
            return start, saved
        candidates = [a for a in view.functions if view.size(a) in (0x140, 0x1c4)]
        boot, saved_gpio = view.choose('power_boot_initialize', candidates, boot_inputs)
        gpio_reader=arm_call(poll+12,words[1])
        window(corpus,gpio_reader+0x24,(0xe0823003,0xe1a03303,0xe5930014,0xe204400f,0xe1a00430,0xe2000001))
        gpio=address_pair(corpus,gpio_reader+0x1c,3)<<6
        return dict(kind='power_switch',gpio=dict(base=gpio,port=0,pin=5,on_level=1,saved_inputs=saved_gpio),
            serial=dict(endpoint=status['endpoint'],register=status['register'],mask=mask,on_value=0,off_value=mask),
            proof=dict(predicate=proof(corpus,entry,view.size(entry) if entry in view.functions
                                       else 4*len(serial_status.PREDICATE)),initializer=proof(corpus,init,view.size(init)),
                live_sampler=proof(corpus,poll,view.size(poll)),gpio_reader=proof(corpus,gpio_reader,view.size(gpio_reader)),
                **status['proof'],boot=proof(corpus,boot,view.size(boot))))
    candidates=members(corpus,'hw_condition_flag0_clear')
    if not candidates:
        # The predicate is a scanner row callback that analysis may leave
        # outside any function, so no family names it. The proof above still
        # requires the boot initializer's latch store and the live sampler.
        from .control_inputs import scanner
        candidates=sorted({row['source'] for row in scanner(corpus)['rows'] if row['kind']==5})
    return view.choose('hw_condition_flag0_clear',candidates,locate)


# input_initialize_state at X-A2 1.30 0x6785a8 (X-A1 1.50 and X-M1 1.50
# 0x6a406c). These bodies keep one or more GPIO quadrature dials in fixed
# 16-byte states (enabled byte, two port<<16|pin words) instead of the record
# array. The initializer copies each ROM descriptor, samples pin0<<1|pin1 and
# stores the old phase at +0xd; its timer worker re-samples each pair into
# +0xc and dispatches transition[new*4+old]; worker variants are listed below.
# None words are MOVW/MOVT and BL operands checked below.
FIXED_ENCODER_INIT = Shape(50, (3, 4, 6, 7, 9, 27, 28, 46, 47), '3ff21967568254a2851c39a891db1a19d5b941f8dd5dcfe5c09ee56b72a236c1')
FIXED_ENCODER_TWO_DIAL_INIT = Shape(
    96, (2, 3, 5, 6, 8, 26, 27, 45, 46, 49, 50, 52, 53, 55, 73, 74, 92, 93),
    '9fff82bbf54c7b4f7f38b70eefd742c3f072dbb50c0f1aa50ec14e42a926fa27')
FIXED_ENCODER_INITS = (
    dict(words=FIXED_ENCODER_INIT,
         dials=(dict(state=((0xc,4),(0x6c,3),(0xb8,3)), source=(0x18,1)),),
         copies=(0x24,0xe4)),
    # X100S 1.21 input_initialize_state at 0x699324 has no stack allocation
    # before the same GPIO packing, and initializes a separate analog ring.
    dict(words=Shape(49, (2, 3, 5, 6, 8, 26, 27, 45, 46), '0e64d2b45d77b645218e34d6b2c00c59d50172deb936c6a242f5fd1f31772cdf'),
         dials=(dict(state=((8,4),(0x68,3),(0xb4,3)), source=(0x14,1)),),
         copies=(0x20,0xf0,0x114)),
    # Bodies whose timer callback polls two fixed-state GPIO dials from one
    # initializer register both descriptors with the same copy function.
    dict(words=FIXED_ENCODER_TWO_DIAL_INIT,
         dials=(dict(state=((0x8,4),(0x68,3),(0xb4,3)), source=(0x14,1)),
                dict(state=((0xc4,4),(0x124,3),(0x170,3)), source=(0xd0,1))),
         copies=(0x20,0xdc)),
)
# Worker variants: X-A2 latches one event until pin0 reads high; X-A1 and
# X-M1 dispatch every nonzero transition. Each lists its words, the state
# MOVW/MOVT offsets, the transition-table pair, the disabled-dial branch target
# and the latch reset by sample. A worker may list several dials, each with
# its own state and transition-table offsets.
FIXED_ENCODER_TWO_DIAL_WORKER = Shape(
    308, (3, 4, 8, 9, 27, 28, 47, 48, 50, 51, 67, 72, 73, 76, 77, 81, 82, 100, 101, 120, 121, 123, 124, 137,
     138, 207, 219, 220, 277, 291),
    '74c12ffb031cb56d1437e27700dce4702661c82e17a045dfc65c89472b7f0a7c')

FIXED_ENCODER_WORKERS = (
    dict(words=Shape(92, (3, 4, 7, 8, 9, 27, 28, 47, 48, 51, 52, 55, 56, 57, 58, 64, 65, 69, 70, 77, 78, 83, 84, 85, 88, 89), '984adab59abc3adcab02dc04c3fdec6f88ec4515e00a2e1d48712716bc1c63bc'),
        state=((0xc,3),(0x20,3),(0x6c,3),(0xbc,3),(0xe4,2),(0x160,3)), table=(0xdc,3),
        latch=((0x100,3),(0x114,3)), disabled=0x170, reset=(0,0,1,1)),
    dict(words=Shape(76, (3, 4, 7, 8, 9, 27, 28, 47, 48, 50, 51, 61, 62, 67, 68, 69, 72, 73), '224afa5f171230877d6bdbe3acd4ac45ebf4ecbeeef6cbfe82e6ae2d828a3ad0'),
        state=((0xc,3),(0x20,3),(0x6c,3),(0xbc,3),(0x120,3)), table=(0xc8,2),
        latch=(), disabled=0x130, reset=(1,1,1,1)),
    # X100S 1.21 timer worker at 0x698eac. The GPIO dial uses the first
    # descriptor (0x7a7650), not the three-contact CMD_LEFT/RIGHT/PUSH rocker.
    # Its table at 0x7a7660 emits W_DIAL+/- (0x207/0x208) through the guarded
    # event sender, then records activity and advances the old phase.
    dict(words=Shape(73, (3, 4, 7, 8, 9, 27, 28, 47, 48, 50, 51, 57, 58, 63, 64, 65, 66, 69, 70), '464e98156ef219aaeca645af2f2ad55d1a81bba9848243d3d01fdfbb848e4e35'),
        state=((0xc,3),(0x20,3),(0x6c,3),(0xbc,3),(0x114,3)), table=(0xc8,2),
        latch=(), disabled=0x124, reset=(1,1,1,1), guard=(0xe4,3), activity=(0x104,3),
        calls=(0xfc,0x100)),
    # Bodies whose timer worker polls two fixed-state GPIO dials in one shared
    # callback. Each dial has its own state and transition table; the shared
    # callback also runs dial counters outside the quadrature decoders.
    dict(words=FIXED_ENCODER_TWO_DIAL_WORKER,
        dials=(dict(state=((0xc,3),(0x20,3),(0x6c,3),(0xbc,3),(0x120,3)), table=(0xc8,2)),
               dict(state=((0x130,3),(0x144,3),(0x190,3),(0x1e0,3),(0x36c,3)), table=(0x1ec,2))),
        latch=(), disabled=0x130, reset=(1,1,1,1),
        calls=(0x10c,0x224,0x228,0x33c,0x454,0x48c)),
)


def arm_fixed_encoder(corpus):
    """Locate every fixed-state GPIO quadrature dial; return {event: [source]}."""
    from .control_inputs import members
    from .input_transition32 import cycle_events
    view = inspect(corpus)
    def initialize(entry):
        initializers=[]
        for variant in FIXED_ENCODER_INITS:
            try:
                window(corpus,entry,variant['words'])
                dials=[]
                for dial in variant['dials']:
                    states={address_pair(corpus,entry+offset,register) for offset,register in dial['state']}
                    if len(states)!=1:raise ValueError('Fixed encoder initializer samples a different state')
                    source=address_pair(corpus,entry+dial['source'][0],dial['source'][1])
                    dials.append((states.pop(),source))
                if len({state for state,_ in dials})!=len(dials):
                    raise ValueError('Fixed encoder initializer reuses one state for multiple dials')
                copies={arm_call(entry+offset,corpus.words(entry+offset,1)[0]) for offset in variant['copies']}
                if len(copies)!=1:raise ValueError('Fixed encoder initializer does not copy its ROM descriptor')
                initializers.append((variant,dials))
            except ValueError:continue
        if len(initializers)!=1:raise ValueError('Fixed encoder initializer matches no checked variant')
        initializer,dials=initializers[0]
        states={state for state,_ in dials}
        start=4*len(initializer['words']);size=view.size(entry)
        if not start+20<=size<=0x1000:raise ValueError('Fixed encoder initializer exceeds its inspection bound')
        words = tuple(corpus.words(entry+start,(size-start)//4))
        workers = [entry+start+4*i for i in range(len(words)-4)
                   if words[i:i+2] == (0xe3a00001, 0xe3a01002) and words[i+4]>>24 == 0xeb]
        if len(workers) != 1:raise ValueError('Fixed encoder initializer lacks one timer worker')
        worker = address_pair(corpus, workers[0]+8, 2)
        def checked(variant):
            window(corpus, worker, variant['words'])
            # A disabled dial skips to the worker's following, body-specific inputs.
            branch(corpus, worker+0x1c, worker+variant['disabled'], 0)
            found=[]
            for dial in variant.get('dials',(variant,)):
                addresses={address_pair(corpus, worker+offset, register) for offset, register in dial['state']}
                if len(addresses)!=1 or next(iter(addresses)) not in states:
                    raise ValueError('Fixed encoder worker uses a different state')
                table = address_pair(corpus, worker+dial['table'][0], dial['table'][1])
                found.append((addresses.pop(),table))
            if len({state for state,_ in found})!=len(found):
                raise ValueError('Fixed encoder worker reuses one state for multiple dials')
            if len({address_pair(corpus, worker+offset, register) for offset, register in variant.get('latch',())}) > 1:
                raise ValueError('Fixed encoder worker uses a different dispatch latch')
            for field in ('guard','activity'):
                if field in variant:
                    offset,register=variant[field]
                    address=address_pair(corpus,worker+offset,register)
                    if field=='guard':corpus.read(address,4)
            for offset in variant.get('calls',()):
                arm_call(worker+offset,corpus.words(worker+offset,1)[0])
            return variant, found
        variants = []
        for variant in FIXED_ENCODER_WORKERS:
            try:variants.append(checked(variant))
            except ValueError:continue
        if len(variants) != 1:raise ValueError('Fixed encoder worker matches no checked variant')
        variant, worker_dials = variants[0]
        if {state for state,_ in worker_dials} != states:
            raise ValueError('Fixed encoder worker does not cover every initialized dial')
        sources = dict(dials)
        size = 4*len(variant['words'])
        result = {}
        for state, table in worker_dials:
            source = sources[state]
            enabled, first, second, _ = struct.unpack('<IIII', corpus.read(source, 16))
            pins = [dict(port=p>>16, pin=p&0xffff) for p in (first, second)]
            if enabled & 0xff != 1 or first == second or any(p['port'] > 0x11 or p['pin'] > 0xf for p in pins):
                raise ValueError('Fixed encoder descriptor is disabled or has invalid GPIO pins')
            transitions = list(struct.unpack('<16I', corpus.read(table, 64)))
            events = sorted(set(transitions) - {0})
            if len(events) != 2:raise ValueError('Fixed encoder transitions do not name two events')
            # Samples are pin0<<1|pin1, the native encoder phase order.
            polarity = cycle_events([0,1,2,3], [events.index(v)+1 if v else 0 for v in transitions], list(variant['reset']))
            evidence = dict(initializer=proof(corpus,entry,4*len(initializer['words'])),
                registration=proof(corpus,workers[0],20),
                dispatcher=proof(corpus,worker,size), descriptor=proof(corpus,source,16),
                request=None, values=None, transitions=proof(corpus,table,64), reset=None, sources=None, guard=None,
                limits='ROM-derived electrical cycle; native guards, sampling and event delivery still require execution evidence')
            for sign, index in polarity.items():
                result.setdefault(events[index-1],[]).append(
                    dict(kind='gpio_quadrature', pins=pins, cycle_sign=sign, proof=evidence))
        return result
    return view.choose('input_initialize_state', members(corpus,'input_initialize_state'), initialize)
