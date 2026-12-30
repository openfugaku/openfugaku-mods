"""Compile the shared storage mod with fact-selected ABI bindings, then place it.

Uses native Ninja C and linker targets, the override planner, and expected-old checks.
No new assembly patches, emulator stubs, or firmware-ID dispatch.
"""
import json
from pathlib import Path
import struct
import shlex

from tools import stock_facts
from tools import firmware_registry as registry
from tools.bringup.locators.facts import fact
from fujimod.recovery import RamImage
from .image import sha
from .locate import words, call_target, mov_half


def locate_loader(code):
    hooks, slots, buffers = [], set(), set()
    for at in range(0, len(code)-0x80, 4):
        w=words(code,at,7)
        if (w[0]>>24 != 0xeb or w[1:3] != (0xe3500000,0x0a000001)
                or w[3]>>24 != 0xeb or w[4:6] != (0xeafffffe,0xe3550000)):
            continue
        initialize=call_target(at,w[0]); cleanup=initialize+16; scan=cleanup+20
        if words(code,initialize,2)!=(0xe92d4800,0xe28db004) or words(code,initialize+12,1)[0]!=0xe8bd8800:
            continue
        if words(code,cleanup+12,2)!=(0xe3a00000,0xe8bd8800):
            continue
        if words(code,scan,3)!=(0xe92d4800,0xe28db004,0xe24dd008):
            continue
        slot=mov_half(words(code,scan+12,1)[0],3,False) | mov_half(words(code,scan+16,1)[0],3,True)<<16
        buffer=mov_half(words(code,scan+20,1)[0],1,False) | mov_half(words(code,scan+24,1)[0],1,True)<<16
        if words(code,scan+28,1)[0]!=0xe5831000:
            continue
        slots.add(slot); buffers.add(buffer)
        hooks += [dict(address=initialize,implementation='ram_loader_initialize'),
                  dict(address=cleanup,implementation='ram_ready'),dict(address=scan,implementation='ram_loader_initialize')]
    if not hooks or len(slots)!=1 or len(buffers)!=1:
        raise ValueError('No unique EXR II RAM-storage loader ABI')
    # Both block geometries use this same complete six-word request ABI.
    # The source LSR, not a processor/model label, determines count units.
    needle=struct.pack('<6I',0xe92d4870,0xe28db010,0xe24dd01c,0xe1a05001,0xe1a04002,0xe1a06003)
    primitives=[]
    at=code.find(needle)
    while at>=0:
        w=words(code,at,20)
        if (w[6] in (0xe1a00720,0xe1a008a0) and
            w[8:10]==(0xe50b002c,0xe50b4028) and
            w[11:17]==(0xe50b0024,0xe50b5020,0xe3a03000,0xe50b3018,0xe24b002c,0xe1a01006) and
            w[18:]==(0xe24bd010,0xe8bd8870) and all(w[n]>>24==0xeb for n in (7,10,17))):
            primitives.append(dict(address=at,block_bytes=1<<((w[6]>>7)&31),
                remap=call_target(at+28,w[7]),bad_block_count=call_target(at+40,w[10]),
                submit=call_target(at+68,w[17]),body_sha256=sha(code[at:at+80])))
        at=code.find(needle,at+4)
    if len(primitives)!=1:
        raise ValueError('No unique verified loader block-read primitive')
    primitive=primitives[0]
    hooks.append(dict(address=primitive['address'],implementation='ram_loader_read'))
    return dict(abi='block-offset',overrides=hooks,bad_blocks_slot=slots.pop(),bad_blocks_buffer=buffers.pop(),
                loader_block_bytes=primitive['block_bytes'],loader_read=primitive)


def reserve_ram_storage(occupied, firmware_bytes, managed_bytes, *, source_floor, managed_floor, limit, alignment):
    """Prefer the highest mutable store, then a disjoint immutable source."""
    if min(firmware_bytes,managed_bytes,alignment)<=0 or not 0<=source_floor<=managed_floor<limit:
        raise ValueError('Invalid RAM storage reservation bounds')
    def free(address,size,ranges):
        return address+size<=limit and not any(address<hi and lo<address+size for lo,hi in ranges)
    sources=[*range(managed_floor,limit,alignment),
             *range(managed_floor-alignment,source_floor-1,-alignment)]
    for managed in range((limit-managed_bytes)//alignment*alignment,managed_floor-1,-alignment):
        if not free(managed,managed_bytes,occupied):continue
        reserved=[*occupied,(managed,managed+managed_bytes)]
        for firmware in sources:
            if free(firmware,firmware_bytes,reserved):return firmware,managed
    raise ValueError('No disjoint RAM storage reservations inside the declared bounds')


def locate(firmware_id, document=None, data=None):
    from .image import load_facts, source_bytes
    if document is None:
        _,document,data=load_facts(firmware_id)
    plan=document['facts']['ram_plans']['value']['full']
    loader=next(r for r in plan['regions'] if r['name']=='loader+sync')
    code=source_bytes(data,loader['source'])
    try:
        result=locate_loader(code)
    except ValueError:
        mapping=document['facts']['load_map']['value']
        result=locate_byte_loader(code,mapping['table_dat']-mapping['flash_dat_bias'],mapping['table_address'])
    for hook in result['overrides']:
        hook['old']=words(code,hook['address'],1)[0]
    application=locate_application(firmware_id,block_bytes=result['loader_block_bytes'])
    if application is not None:
        result['overrides'] += application.pop('overrides')
        result.update(application)
    resident_resources=[u for u in document['facts']['load_map']['value']['units']
                        if u['role'] in ('resident','resident-module') and not u.get('entry') and u['address'] and u['declared_size']]
    # Runtime resource loads use padding between adjacent static resource
    # units (including small-page module tails). Never install executable C
    # into those internal gaps; reserve beyond the entire resource arena.
    resource_end=max(u['address']+max(u['declared_size'],u['flash_size']) for u in resident_resources)
    code_address=(resource_end+0xffff)&~0xffff
    occupied=[(r['address'],r['address']+r['source']['decoded_size']) for r in plan['regions']]
    occupied += [(r['address'],r['address']+r['size']) for r in plan['bss']]
    while any(code_address<hi and lo<code_address+0x10000 for lo,hi in occupied):
        code_address=(max(hi for lo,hi in occupied if code_address<hi and lo<code_address+0x10000)+0xffff)&~0xffff
    firmware_address=0x10000000
    if application:
        reserved=occupied+[(code_address,code_address+0x10000)]+[
            (row['captures'],row['work_pool']) for row in result['capture_metadata']['rows']]
        firmware_address,result['managed_address']=reserve_ram_storage(reserved,
            len(data)-document['facts']['load_map']['value']['flash_dat_bias'],0x8000000,
            source_floor=0x8000000,managed_floor=0x10000000,limit=0x20000000,alignment=0x1000000)
    result.update(code_address=code_address,code_size=0x10000,firmware_address=firmware_address,
                  firmware_capacity=0x8000000,managed_size=0x8000000,
                  stage='loader-and-application' if application else 'loader',
                  initial_runnable_cores=[0] if result['abi']=='block-offset' else [0,1,2,3],
                  reservation_basis='Explicit offline RAM reservation, checked against initialized regions and BSS; heap lifetime not qualified')
    result.setdefault('app_state',0);result.setdefault('indexed_limit',0)
    result.setdefault('source_aperture',0)
    result.setdefault('managed_address',0x18000000)
    result.setdefault('default_map',dict(base=0,limit=0,count=0,workspace=0))
    result.setdefault('handle_slots',0)
    result.setdefault('page_bytes',0)
    result.setdefault('app_block_shift',0)
    return fact(result,'sd_boot.storage.locate')


def compile_mod(config, output):
    from decomp.tools import mod, mod_ninja_link
    from decomp.tools.mod_ninja_compile import ObjectEdge, build_object
    from decomp.tools.ninja_graph import write_if_changed
    from toolchains.arm_runtime import archive
    mod.build.require_toolchain()
    output=Path(output).resolve(); output.mkdir(parents=True,exist_ok=True)
    library=registry.ROOT/'decomp/mods/lib/ram-storage/transport.c'
    generated=['#include "x70mod.h"', '#include '+json.dumps(str(library))]
    fields=['firmware','firmware_size','firmware_capacity','managed','managed_size','bad_blocks_slot','bad_blocks_buffer','loader_block_bytes','app_block_shift','app_state','indexed_limit','source_aperture','handle_slots','page_bytes']
    values=[config[k] for k in fields]+[config['default_map'][k] for k in ('base','limit','count','workspace')]
    generated.append('const struct ram_storage_config ram_storage_config = {'+','.join(str(v)+'u' for v in values)+'};')
    bindings={}
    for i,hook in enumerate(config['overrides']):
        name=f'ram_binding_{i}'
        generated += [f'extern __typeof__({hook["implementation"]}) {name} __attribute__((alias("{hook["implementation"]}")));',f'FM_OVERRIDE({name});']
        bindings[name]=hook['address']
    source=output/'bindings.c';write_if_changed(source,'\n'.join(generated)+'\n')
    (output/'target-include').mkdir(exist_ok=True)
    header=output/'target-include/x70mod_target.h'
    write_if_changed(header,'/* Fact-selected freestanding storage ABI. */\n')
    flags=(*shlex.split(mod.matching_flags()),*shlex.split(mod.mod_default_flags()),
           '-O2','-fomit-frame-pointer',
           '-I'+str(output),*(f'-I{root}' for root in stock_facts.include_roots()),
           '-I'+str(mod.HEADER.parent),'-I'+str(output/'generated'),'-I'+str(header.parent),
           '-include',str(header))
    obj=build_object(ObjectEdge(Path(mod.build.CC),source,flags),root=mod.build.build_root())
    objects=[('ram-storage',obj)]
    script=output/'transport.ld'
    write_if_changed(script,mod.linker_script(config['code_address'],config['code_size'],objects,{}))
    linked=mod_ninja_link.build(mod_ninja_link.LinkEdge(Path(mod.build.LD),script,(obj,),
        archive=archive()),root=mod.build.build_root())
    elf_bytes=linked.elf.read_bytes(); elf=mod.read_elf(elf_bytes)
    summary=mod.object_summary(obj)
    defined=mod.defined_symbols([('ram-storage',obj,summary)])
    hooks=elf['sections']['.x70mod.hooks'];strings=elf['sections']['.x70mod.strings']
    records=mod.parse_records((hooks['address'],hooks['data']),(strings['address'],strings['data']),[('ram-storage',summary['sizes']['.x70mod.hooks'])])
    overrides=mod.plan_overrides(records,defined,bindings,{}, {},'image',False)
    expected={h['address']:h['old'] for h in config['overrides']}
    patches=mod.plan_words(records,overrides,lambda addr:expected[addr],lambda addr:hex(addr))
    payload,contents=mod.region_image(elf,config['code_address'],config['code_size'])
    (output/'transport.elf').write_bytes(elf_bytes)
    (output/'transport.bin').write_bytes(payload)
    return payload,patches,{name:s['value'] for name,s in elf['symbols'].items()},sha(library.read_bytes()),contents


def build(base, document, inverted, output, *, managed_data=None):
    config=dict(document['facts']['storage_redirect']['value'])
    bias=document['facts']['load_map']['value']['flash_dat_bias']
    firmware=inverted[bias:]
    config.update(firmware=config['firmware_address'],firmware_size=len(firmware),managed=config['managed_address'])
    managed_data=bytes(managed_data or b'')
    if len(managed_data)>config['managed_size']:
        raise ValueError('Managed storage input exceeds its RAM reservation')
    spans=[(int(r['ram'],0),int(r['end'],0)) for r in base.manifest['layout']]
    spans += [(config['code_address'],config['code_address']+config['code_size']),
              (config['firmware_address'],config['firmware_address']+len(firmware)),
              (config['managed_address'],config['managed_address']+config['managed_size'])]
    ordered=sorted(spans)
    if any(hi>following for (_,hi),(following,_) in zip(ordered,ordered[1:])):
        raise ValueError('RAM storage reservation overlaps firmware, BSS or another reservation')
    payload,patches,symbols,source_hash,contents=compile_mod(config,output)
    immutable=[dict(name=s['name'],address=config['code_address']+s['offset'],size=s['size'],
                    sha256=sha(payload[s['offset']:s['offset']+s['size']])) for s in contents if s['name']!='.bss']
    result=bytearray(max(hi for _,hi in spans));result[:len(base.data)]=base.data
    result[config['code_address']:config['code_address']+len(payload)]=payload
    result[config['firmware_address']:config['firmware_address']+len(firmware)]=firmware
    result[config['managed_address']:config['managed_address']+config['managed_size']]=b'\xff'*config['managed_size']
    result[config['managed_address']:config['managed_address']+len(managed_data)]=managed_data
    for patch in patches:
        address=patch['address']; old=struct.unpack_from('<I',result,address)[0]
        if old!=patch['old']:raise ValueError('Storage override old word mismatch')
        struct.pack_into('<I',result,address,patch['new'])
    managed_hash=sha(result[config['managed_address']:config['managed_address']+config['managed_size']])
    qualification=dict(accepted=False,unresolved=['Complete storage-call coverage and normal-boot equivalence have not passed',
                                                'RAM reservation lifetime and physical reset inputs remain unqualified'])
    manifest=dict(base.manifest,variant='ram-storage',bytes=len(result),sha256=sha(result),qualification=qualification,
                  storage_redirect=dict(config=config,patches=patches,symbols=symbols,source_sha256=source_hash,
                                        immutable_sections=immutable,
                                        firmware_sha256=sha(firmware),managed_initial_sha256=managed_hash,
                                        managed_supplied_bytes=len(managed_data),managed_supplied_sha256=sha(managed_data)))
    return RamImage(bytes(result),manifest)


def capture_metadata_table(raw, address):
    """Bounded operation rows plus the explicit default row (0xff)."""
    rows=[]
    for index in range(len(raw)//16):
        row=dict(zip(('operation','count','captures','work_pool'),struct.unpack_from('<4I',raw,index*16)))
        if row['operation'] not in (index,255):return None
        if not (0<row['count']<=1024 and row['work_pool']-row['captures']==row['count']*0x3c00):return None
        for field in ('captures','work_pool'):row[field]&=0x3fffffff
        if not 0<row['captures']<row['work_pool']<=0x40000000:return None
        rows.append(row)
        if row['operation']==255:
            if len(rows)<11:return None
            return dict(table=address,sha256=sha(raw[:(index+1)*16]),allocation_stride=0x3c00,rows=rows)
    return None


def locate_application(firmware_id, *, block_bytes):
    """Family proposals are checked against the register/stack storage ABI.

    This recognizes the EXR block-map interface. Other interfaces remain
    separate locator implementations rather than acquiring firmware-ID flags.
    """
    if block_bytes not in (0x4000,0x20000):
        return None
    from tools.bringup.locators.corpus import Corpus
    c=Corpus(firmware_id)
    hits=c.families.find('storage_read_indexed',firmware=firmware_id,unit='main')
    readers=[]
    for hit in hits:
        entry=hit['key']['address'];_,end=c.function_at(entry)
        body=c.read(entry,end-entry); ins=c.instructions(entry,end-entry)
        state=[]; limits=[]
        for i in range(len(ins)-3):
            window=ins[i:i+4]
            if ([x.mnemonic for x in window]==['movw','movt','ldr','cmp']
                    and window[2].op_str=='r3, [r3]' and window[3].op_str=='r3, #1'):
                try:state.append(mov_half(int.from_bytes(window[0].bytes,'little'),3,False)|mov_half(int.from_bytes(window[1].bytes,'little'),3,True)<<16)
                except ValueError:continue
        for op in ins:
            if op.mnemonic=='cmp' and op.operands[0].type==1 and op.reg_name(op.operands[0].reg)=='r0' and op.operands[1].type==2:
                limits.append(op.operands[1].imm)
        # The successful mode==1 branch can reuse that constrained register
        # to construct an inclusive upper bound (rather than CMP immediate).
        for i,op in enumerate(ins[3:-2],3):
            if (op.mnemonic=='add' and op.op_str.startswith('r3, r3, #')
                    and ins[i-3].mnemonic=='cmp' and ins[i-3].op_str=='r3, #1'
                    and ins[i-1].mnemonic=='bne' and ins[i+1].mnemonic=='cmp'
                    and ins[i+1].op_str=='r0, r3' and ins[i+2].mnemonic=='mvnhi'):
                limits.append(op.operands[2].imm+2)
        if (len(set(state))==1 and len(limits)==1 and 0<limits[0]<=4096
                and any(op.mnemonic=='ldrh' and op.operands[-1].type==3 and op.operands[-1].mem.disp==12 for op in ins)
                and any(op.mnemonic=='orr' and op.operands[-1].type==2 and op.operands[-1].imm==0x40000000 for op in ins)):
            readers.append((entry,state[0],limits[0],sha(body)))
    if len(readers)!=1:
        return None
    entry,state,count,body_sha=readers[0]
    hooks=[dict(address=entry,implementation='ram_indexed_read',old=c.words(entry,1)[0],
                source_symbol='storage_read_indexed',body_sha256=body_sha)]
    for name,implementation in [('storage_initialize_controller','ram_app_initialize'),
                                ('storage_erase_blocks','ram_erase_blocks'),
                                ('storage_write_bytes','ram_managed_write'),
                                ('storage_write_blocks','ram_write_blocks'),
                                ('storage_read_blocks','ram_read_blocks'),
                                ('storage_dma_blocks','ram_read_blocks')]:
        candidates=[]
        for hit in c.families.find(name,firmware=firmware_id,unit='main'):
            address=hit['key']['address'];_,end=c.function_at(address)
            constants=c.constants(address,end-address)
            if state not in {item['value'] for item in constants}:continue
            candidates.append(dict(address=address,implementation=implementation,old=c.words(address,1)[0],
                                   source_symbol=name,body_sha256=sha(c.read(address,end-address))))
        if len(candidates)!=1:
            raise ValueError('Storage ABI family is absent or ambiguous: '+name)
        hooks+=candidates
    drivers=c.families.find('nand_initialize_driver',firmware=firmware_id,unit='main')
    if len(drivers)!=1:raise ValueError('NAND driver initialization boundary is not unique')
    driver=drivers[0]['key']['address']
    for name,implementation in [('nand_read_mapped_bytes_request','ram_request_read'),
                                ('nand_write_mapped_bytes_request','ram_request_write'),
                                ('nand_build_block_map_request','ram_build_map'),
                                ('nand_configure_wait','ram_begin_request'),
                                ('nand_read_mapped_blocks_request','ram_request_read_blocks'),
                                ('nand_write_mapped_blocks_request','ram_request_write_blocks'),
                                ('nand_erase_mapped_blocks_request','ram_request_erase_blocks'),
                                ('nand_read_mapped_blocks_default_request','ram_request_read_pages'),
                                ('nand_write_mapped_blocks_default_request','ram_request_write_pages')]:
        candidates=[]
        for hit in c.families.find(name,firmware=firmware_id,unit='main'):
            address=hit['key']['address'];_,end=c.function_at(address)
            calls=[target for _,target,_ in c.call_arguments(address,end-address)]
            if driver not in calls:continue
            candidates.append(dict(address=address,implementation=implementation,old=c.words(address,1)[0],
                                   source_symbol=name,body_sha256=sha(c.read(address,end-address))))
        if len(candidates)!=1:raise ValueError('Mapped byte-request interface is absent or ambiguous: '+name)
        hooks+=candidates
    map_hook=next(h for h in hooks if h['source_symbol']=='nand_build_block_map_request')
    _,end=c.function_at(map_hook['address'])
    # The wrapper publishes its supplied workspace at handles[request[6]].
    handles=[]
    for op,before,after in c.dataflow(map_hook['address'],end-map_hook['address']):
        if op.mnemonic=='str' and op.op_str=='r2, [r3, r1, lsl #2]' and 'r3' in before:
            handles.append(before['r3'][0])
    if len(set(handles))!=1:raise ValueError('Map handle publication ABI is not unique')
    setup=next(h['address'] for h in hooks if h['source_symbol']=='storage_initialize_controller')
    _,end=c.function_at(setup)
    stores={}; default_maps=[]
    for op,before,after in c.dataflow(setup,end-setup):
        if op.mnemonic=='str' and op.operands[-1].type==3 and op.reg_name(op.operands[-1].mem.base)=='fp':
            value=before.get(op.reg_name(op.operands[0].reg))
            if value is not None:stores[op.operands[-1].mem.disp]=value[0]
        if op.mnemonic=='bl' and op.operands[0].imm==map_hook['address']:
            previous=c.instructions(op.address-4,4)[0]
            if previous.mnemonic!='sub' or previous.op_str.split(', ')[:2]!=['r0','fp']:
                raise ValueError('Default map request is not an FP-relative argument')
            offset=-previous.operands[2].imm
            values=[stores.get(offset+4*i) for i in range(7)]
            if any(v is None for v in values) or values[4]!=0 or values[6]!=0:
                raise ValueError('Default map request fields are not statically located')
            default_maps.append(dict(zip(('base','limit','count','workspace'),values[:4])))
    if len(default_maps)!=1:raise ValueError('No unique default managed map')
    for name,implementation in [('nand_shutdown_if_initialized','ram_ready')]:
        candidates=c.families.find(name,firmware=firmware_id,unit='main')
        if len(candidates)!=1:raise ValueError('Map lifecycle ABI is not unique: '+name)
        address=candidates[0]['key']['address'];_,end=c.function_at(address)
        hooks.append(dict(address=address,implementation=implementation,old=c.words(address,1)[0],
                          source_symbol=name,body_sha256=sha(c.read(address,end-address))))
    clears=[]
    for hit in c.families.find('nand_clear_trigger',firmware=firmware_id,unit='main'):
        address=hit['key']['address'];_,end=c.function_at(address)
        writes=[]
        for op,before,after in c.dataflow(address,end-address):
            if op.mnemonic!='str' or op.operands[-1].type!=3:continue
            source=before.get(op.reg_name(op.operands[0].reg))
            base=before.get(op.reg_name(op.operands[-1].mem.base))
            if source and base:writes.append(((base[0]+op.operands[-1].mem.disp)&0xffffffff,source[0]))
        if writes==[(0xfff52008,0)] and not list(c.call_arguments(address,end-address)):
            clears.append(dict(address=address,implementation='ram_ready',old=c.words(address,1)[0],
                               source_symbol='nand_clear_trigger',body_sha256=sha(c.read(address,end-address))))
    if len(clears)!=1:raise ValueError('No unique NAND-only teardown trigger clear')
    hooks+=clears
    # Cancellation only clears controller registers and submits command 0x23.
    # Keep the caller's task notifications and power-state updates stock.
    cancel_targets=[]
    for name in ('nand_clear_trigger','nand_clear_controller_control','nand_set_command_column'):
        hits=c.families.find(name,firmware=firmware_id,unit='main')
        if len(hits)!=1:raise ValueError('NAND cancellation target is not unique: '+name)
        cancel_targets.append(hits[0]['key']['address'])
    cancellations=[]
    for hit in c.families.find('nand_cancel_register_command',firmware=firmware_id,unit='main'):
        address=hit['key']['address'];_,end=c.function_at(address)
        calls=[target for _,target,_ in c.call_arguments(address,end-address)]
        stores=[];locals={'fp','sp'}
        for op,before,after in c.dataflow(address,end-address):
            if op.mnemonic=='bl':locals.difference_update(('r0','r1','r2','r3'))
            if op.mnemonic in ('add','sub') and len(op.operands)==3 and op.operands[1].type==1:
                destination=op.reg_name(op.operands[0].reg)
                if op.reg_name(op.operands[1].reg) in locals:locals.add(destination)
                else:locals.discard(destination)
            if op.mnemonic=='str' and op.operands[-1].type==3:
                stores.append((op.reg_name(op.operands[-1].mem.base) in locals,before.get(op.reg_name(op.operands[0].reg),(None,))[0]))
        if calls==cancel_targets and stores==[(True,0x23)]:
            cancellations.append(dict(address=address,implementation='ram_ready',old=c.words(address,1)[0],
                                      source_symbol='nand_cancel_register_command',body_sha256=sha(c.read(address,end-address))))
    if len(cancellations)!=1:raise ValueError('No unique NAND-only cancellation boundary')
    hooks+=cancellations
    geometry=[]
    selected_indices={}
    _,end=c.function_at(driver)
    for op,before,after in c.dataflow(driver,end-driver):
        if op.mnemonic!='str' or op.operands[-1].type!=3:continue
        source=before.get(op.reg_name(op.operands[0].reg))
        destination=before.get(op.reg_name(op.operands[-1].mem.base))
        if source and destination and source[0]<32:
            selected_indices[destination[0]+op.operands[-1].mem.disp]=source[0]
    for hit in c.families.find('nand_get_page_size',firmware=firmware_id,unit='main'):
        address=hit['key']['address'];_,end=c.function_at(address)
        instructions=c.instructions(address,end-address)
        if not any(i.mnemonic.startswith('ldrh') and i.operands[-1].type==3 and i.operands[-1].mem.disp==8 for i in instructions):continue
        adds={i.op_str for i in instructions if i.mnemonic.startswith('add')}
        if not {'r2, r2, r2, lsl #1','r3, r3, r2, lsl #3'}<=adds:continue
        constants=[]
        for low,high in zip(instructions,instructions[1:]):
            if not low.mnemonic.startswith('movw') or not high.mnemonic.startswith('movt'):continue
            if low.operands[0].reg!=high.operands[0].reg:continue
            constants.append(dict(value=low.operands[1].imm|high.operands[1].imm<<16))
        indices={selected_indices[item['value']] for item in constants if item['value'] in selected_indices}
        for index in indices:
            for item in constants:
                try:blocks,other,page_bytes,pages=struct.unpack('<IIHB',c.read(item['value']+index*24,11))
                except ValueError:continue
                if (count<=blocks<=0x8000000//block_bytes and (page_bytes,pages) in ((512,32),(2048,64))
                        and page_bytes*pages==block_bytes):
                    geometry.append(dict(table=item['value'],index=index,page_bytes=page_bytes,pages_per_block=pages,
                                         block_bytes=page_bytes*pages,
                                         record_sha256=sha(c.read(item['value']+index*24,24))))
    if len(geometry)!=1:raise ValueError('No unique supported block geometry for page requests')
    pools=[]
    for hit in c.families.find('record_current_find_operation_policy',firmware=firmware_id,unit='main'):
        address=hit['key']['address'];_,end=c.function_at(address)
        for table in {item['value'] for item in c.constants(address,end-address)}:
            try:raw=c.read(table,16*16)
            except (ValueError,RuntimeError):continue
            pool=capture_metadata_table(raw,table)
            if pool is not None:pools.append(pool)
    if len(pools)!=1:raise ValueError('No unique capture-metadata allocation table')
    return dict(overrides=hooks,app_state=state,indexed_limit=count,default_map=default_maps[0],handle_slots=handles[0],
                capture_metadata=pools[0],
                page_bytes=geometry[0]['page_bytes'],page_geometry=geometry[0],
                app_block_shift=geometry[0]['block_bytes'].bit_length()-1)


def locate_byte_loader(code,table_flash,table_address):
    """Locate a byte-counted copy from the table load's actual argument setup."""
    candidates=[]
    for pos in range(0,len(code)-36,4):
        w=words(code,pos,9)
        try:
            flash=mov_half(w[0],0,False)|mov_half(w[1],0,True)<<16
            destination=mov_half(w[6],0,False)|mov_half(w[7],0,True)<<16
        except ValueError:continue
        if flash!=table_flash or destination!=table_address:continue
        if w[3:6]!=(0xe3a03000,0xe3a02b01,0xe1a01000):continue
        pointer=call_target(pos+8,w[2]);copy=call_target(pos+32,w[8])
        pointer_words=words(code,pointer,3)
        if pointer_words[:2]!=(0xe52db004,0xe28db000) or pointer_words[2]&0xfffff000!=0xe2800000:continue
        rotation=((pointer_words[2]>>8)&15)*2;immediate=pointer_words[2]&255
        aperture=((immediate>>rotation)|(immediate<<(32-rotation)))&0xffffffff
        initialize=copy-16
        if words(code,initialize,2)!=(0xe92d4800,0xe28db004) or words(code,initialize+12,1)[0]!=0xe8bd8800:continue
        call_target(initialize+8,words(code,initialize+8,1)[0])
        candidates.append(dict(abi='byte-aperture',bad_blocks_slot=0,bad_blocks_buffer=0,source_aperture=aperture,loader_block_bytes=0,
                               overrides=[dict(address=initialize,implementation='ram_ready'),
                                          dict(address=copy,implementation='ram_flash_copy')]))
    if len(candidates)!=1:raise ValueError('No unique byte-counted loader storage ABI')
    return candidates[0]
