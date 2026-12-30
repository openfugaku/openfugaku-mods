"""Build-time recipe setting names and native state roles; no firmware execution."""
from hashlib import sha256
import json
from pathlib import Path
from decomp.mods.lib.resources.stock_choice_inputs import StockInputError
from tools.bringup.locators.firmware_image import FirmwareImage

HERE=Path(__file__).parent
WHITE_BALANCES=('AUTO','CLEAR','CLOUDY','F_LAMP1','F_LAMP2','F_LAMP3','BULB',
    'UNDERWATER','CUSTOM','KELVIN')


def iso_picker(stock,by_name):
    """Resolve the availability picker role, not the active PSAM storage bank."""
    if 'UI_SETP_ISO_EX' in by_name:return by_name['UI_SETP_ISO_EX']
    import struct
    def missing():
        raise StockInputError(f'{stock.firmware_id}: recipe ISO picker with extended ISO and Auto1..3 unavailable')
    if stock.firmware_id!='x30-103' or 'UI_SETP_ISO' not in by_name:missing()
    setting=by_name['UI_SETP_ISO']
    # X30 has no ISO_EX. Its native availability/apply routine uses ISO
    # (r1=0x1ce at 0x90b818/0x90b830), not ISO_PSAM (0x1d0).
    # The native reader maps that same picker at 0x913fa8..0x913fb4.
    # Pin both complete reviewed routines before admitting this different role.
    view=FirmwareImage(stock.firmware_id)
    for name,digest in (
        ('ui_apply_available_iso_and_limits','da42cd98c20af5acc9a83986a1d1e3c7ff8116167ba8f581a1ddf06abaec591c'),
        ('ui_read_available_iso_profile_code','a883038119605b14efd85ddd8c5f6af81fb55de3ec22e58ac8bcd3dbbd38b285')):
        row=stock.rows.get(name)
        if row is None or row['tier'] not in ('identical','same-code','call-site'):missing()
        entry=stock.symbol(name)
        ranges=view.function_ranges(entry)
        if (row.get('other_unit','main')!='main' or
                json.loads(row['other_ranges'])!=list(map(list,ranges)) or
                sha256(b''.join(view.read(a,b-a) for a,b in ranges)).hexdigest()!=digest):missing()
    # Also derive the reader's picker ID from its call to the checked mapper;
    # never copy the X70 setting number or alias the current-profile bank.
    calls=[before.get('r0',(None,))[0]
        for a,b in view.function_ranges(stock.symbol('ui_read_available_iso_profile_code'))
        for ins,before,_ in view.dataflow(a,b-a)
        if ins.mnemonic=='bl' and ins.operands[0].imm==stock.symbol('uicom_map_setting_code')]
    if calls!=[setting]:missing()
    table=stock.fact('menu_symbol_tables')['code'].get(str(setting))
    if not table or not 0<table['count']<=1024:missing()
    codes=[struct.unpack('<4I',stock.read(table['address']+index*16,16))
        for index in range(table['count'])]
    # X30 table 0xa84a28: keys 28..30 are Auto1..3; root 0xac at
    # 0xa872f4 includes L100 (7), H12800 (25), H25600 (26), and the
    # ordinary 200..6400 range. It has no 51200 row (table key 27).
    # Do not synthesize that option: stock availability remains authoritative.
    autos=[next((i for i,row in enumerate(codes) if row==(preset,0x7ffffffe,preset-1,0x7ffffffe)),None)
        for preset in (1,2,3)]
    values={100,200,250,320,400,500,640,800,1000,1250,1600,2000,
        2500,3200,4000,5000,6400,12800,25600}
    numeric={i for i,row in enumerate(codes) if row[3] in values}
    if None in autos or {codes[i][3] for i in numeric}!=values:missing()
    required=numeric|set(autos)
    if not any(node['setting']==setting and required<={row['key'] for row in node['rows']}
               for node in stock.graph.nodes.values()):missing()
    return setting


def settings(stock):
    names=json.loads((HERE/'input_names.json').read_text())
    by_name={name:code for code,name in stock.setting_names.items()}
    required=set(names)
    for wb in WHITE_BALANCES:
        required.update('UI_SETP_WB_TUNING_'+color+'_'+wb for color in ('R','B'))
    for part in ('BASE','MAX','LOWSPD_SHUT'):
        for bank in ('PSAM','ADV_MULTI_EXPO','PANORAMA'):
            for preset in ('','2','3'):
                required.add('UI_SETP_ISOAUTO'+preset+'_SET_'+part+'_'+bank)
    required.remove('UI_SETP_ISO_EX')
    missing=required-by_name.keys()
    if missing:raise StockInputError('Recipe native setting names unavailable: '+','.join(sorted(missing)))
    # Sorted, so the proof this feeds is the same bytes in every build.
    result={name:by_name[name] for name in sorted(required)}
    # Historical generated macro names the picker role; X70 remains unchanged.
    result['UI_SETP_ISO_EX']=iso_picker(stock,by_name)
    # Native names place X30's red/blue pairs adjacent (AUTO 0x1ab/0x1ac);
    # X70 groups the colors eleven settings apart. Check the whole family.
    blue_delta=result['UI_SETP_WB_TUNING_B_AUTO']-result['UI_SETP_WB_TUNING_R_AUTO']
    if blue_delta<=0:raise ValueError('Recipe red/blue setting order changed')
    for wb in WHITE_BALANCES:
        if result['UI_SETP_WB_TUNING_B_'+wb]-result['UI_SETP_WB_TUNING_R_'+wb]!=blue_delta:
            raise ValueError('Recipe red/blue setting family spacing changed')
    for part in ('BASE','MAX','LOWSPD_SHUT'):
        first=result['UI_SETP_ISOAUTO_SET_'+part+'_PSAM']
        for bank,delta in (('PSAM',0),('ADV_MULTI_EXPO',-3),('PANORAMA',3)):
            for index,preset in enumerate(('','2','3')):
                if result['UI_SETP_ISOAUTO'+preset+'_SET_'+part+'_'+bank]!=first+delta+index:
                    raise ValueError('Recipe Auto ISO setting family spacing changed')
    return result


def state(stock,view=None):
    view=view or FirmwareImage(stock.firmware_id)
    contract=json.loads((HERE/'native_contracts.json').read_text())
    body=contract['bodies'].get(stock.firmware_id)
    if contract['schema']!=1 or body and body['firmware_sha256']!=stock.entry['source']['sha256']:
        raise ValueError('Recipe native state firmware identity changed')
    proofs={};routines={}
    for name in ('ui_restore_menu_setting_context','ui_input_set_record_mode'):
        row=stock.rows[name];entry=stock.symbol(name);ranges=json.loads(row['other_ranges'])
        if (row.get('other_unit','main')!='main' or row['tier'] not in ('identical','same-code','call-site')
                or not ranges or ranges[0][0]!=entry or list(map(list,view.function_ranges(entry)))!=ranges):
            raise ValueError('Recipe state lacks a complete checked routine: '+name)
        digest=sha256(b''.join(view.read(a,b-a) for a,b in ranges)).hexdigest()
        expected=body['routines'][name] if body else dict(entry=entry,ranges=ranges,sha256=row.get('other_sha256'))
        if expected!=dict(entry=entry,ranges=ranges,sha256=digest):
            raise ValueError('Recipe whole native routine changed: '+name)
        proofs[name]=expected;routines[name]=ranges
    frame=stock.symbol('frame_policy');inputs=stock.symbol('ui_input_settings')
    def address(ins,before):
        operand=ins.operands[-1]
        if operand.type!=3:return None
        mem=operand.mem;base=before.get(ins.reg_name(mem.base))
        index=before.get(ins.reg_name(mem.index)) if mem.index else (0,[])
        if base is None or index is None:return None
        return base[0]+(index[0]<<operand.shift.value)+mem.disp
    selected=[]
    for lo,hi in routines['ui_restore_menu_setting_context']:
        for ins,before,_ in view.dataflow(lo,hi-lo):
            if ins.mnemonic!='strb':continue
            value=before.get(ins.reg_name(ins.operands[0].reg));at=address(ins,before)
            if value is not None and value[0]==7 and at is not None and frame<=at<frame+0x20000:
                selected.append((ins.address,at))
    if len(selected)!=1:raise ValueError('Recipe BASE selection requires one native byte store')
    pc,selected=selected[0]
    reads=[ins.address for lo,hi in routines['ui_restore_menu_setting_context']
        for ins,at in view.load_references(lo,hi-lo) if at==selected and ins.mnemonic=='ldrb']
    if len(reads)!=1:raise ValueError('Recipe selection store lacks its native restore read')
    modes=[]
    for lo,hi in routines['ui_input_set_record_mode']:
        for ins,before,_ in view.dataflow(lo,hi-lo):
            if ins.mnemonic!='str':continue
            at=address(ins,before)
            if at is not None and inputs<=at<inputs+0x2000:modes.append(at)
    if len(modes)!=1:raise ValueError('Recipe record mode requires one native word store')
    return dict(SELECTED_CUSTOM_ADDRESS=selected,RECORD_MODE_ADDRESS=modes[0]),dict(
        routines=proofs,selection_store=pc,selection_restore_read=reads[0],frame_policy=frame,
        selected_offset=selected-frame,record_mode_offset=modes[0]-inputs)


def recall(stock,setting):
    """Match custom recall to one Q child and one native Fn operation."""
    from decomp.mods.lib.resources.stock_choices import rows
    from decomp.mods.lib.resources.stock_assignment_catalog import fn_routes
    q=stock.native_node(stock.symbol('ui_qfn_catalog_node'))
    qrows=[row for row in rows(stock,q) if stock.native_node(row['child'])[2]==setting]
    if len(qrows)!=1:raise ValueError('Recipe recall requires one native Q owner')
    routes=fn_routes(stock)
    keys=[key for key,roots in routes.items() if any(
        stock.graph.nodes[stock.graph.roots[root]]['setting']==setting for root in roots)]
    if len(keys)!=1:raise ValueError('Recipe recall requires one native Fn owner')
    fn=stock.native_node(stock.symbol('ui_qfn_fn_assignment_node'))
    table=stock.fact('menu_symbol_tables')['code'][str(fn[2])]
    operation=stock.word(table['address']+keys[0]*16)
    return dict(RECALL_FN_OPERATION=operation),dict(q_key=qrows[0]['key'],
        q_child=qrows[0]['child'],fn_assignment_key=keys[0],fn_operation=operation,
        fn_roots=sorted(routes[keys[0]]))


def custom_rows(stock,settings):
    """Shooting rows that RECIPES and the EDIT/SAVE row replace, found by native child setting."""
    from decomp.mods.lib.resources.stock_choices import rows
    shooting=rows(stock,stock.native_node(stock.symbol('ui_shooting_menu_node')))
    macros,proof={},{}
    for name,setting in (('CUSTOM_CALL_KEY',settings['UI_SETP_CUSTOM_SET_CALL']),
                         ('CUSTOM_SAVE_KEY',settings['UI_SETP_CUSTOM_SET_SAVE'])):
        owners=[row for row in shooting if row['child'] and stock.native_node(row['child'])[2]==setting]
        if len(owners)!=1:raise ValueError('Recipe custom row requires one native shooting owner: '+name)
        macros[name]=owners[0]['key']
        proof[name]=dict(setting=setting,key=owners[0]['key'],child=owners[0]['child'])
    return macros,proof


CAPTION_ROWS=(('SAVE',None),('ISO',('UI_SETP_ISO','UI_SETP_ISO_EX')),('DR',('UI_SETP_DRANGE',)),
    ('FILM',('UI_SETP_FILM_SIM',)),('WB',('UI_SETP_WB',)),('COLOR',('UI_SETP_STILLCOLOR',)),
    ('SHARPNESS',('UI_SETP_SHARPNESS',)),('HIGHLIGHT',('UI_SETP_HIGHLIGHT',)),
    ('SHADOW',('UI_SETP_SHADOW',)),('NR',('UI_SETP_NR',)))


def captions(stock,settings):
    """Stock text IDs for recipe rows, from the native custom-setting edit page.

    Text resource IDs differ per body (X70 ISO 0x522, X30 0x4e1); the edit page
    under EDIT/SAVE CUSTOM SETTING names each field by its child setting.
    """
    from decomp.mods.lib.resources.stock_choices import rows
    names={value:name for name,value in settings.items()}
    shooting=rows(stock,stock.native_node(stock.symbol('ui_shooting_menu_node')))
    def owner(setting):
        found=[row for row in shooting if row['child'] and stock.native_node(row['child'])[2]==setting]
        if len(found)!=1:raise ValueError('Recipe caption requires one native shooting owner')
        return found[0]
    slots=rows(stock,stock.native_node(owner(settings['UI_SETP_CUSTOM_SET_SAVE'])['child']))
    pages={tuple(row['record'][0] for row in rows(stock,stock.native_node(slot['child']))) for slot in slots}
    if len(pages)!=1:raise ValueError('Recipe captions require identical native custom edit pages')
    page=rows(stock,stock.native_node(slots[0]['child']))
    if len(page)<len(CAPTION_ROWS):raise ValueError('Native custom edit page lacks recipe caption rows')
    macros,proof={},{}
    for (name,expected),row in zip(CAPTION_ROWS,page):
        setting=stock.native_node(row['child'])[2] if row['child'] else None
        if expected and names.get(setting) not in expected:
            raise ValueError('Native custom edit row differs from recipe caption '+name)
        macros['CAPTION_'+name]=row['record'][0]
        proof[name]=dict(key=row['key'],setting=setting,resource=row['record'][0])
        if name=='FILM':
            # Row icons read film sprites from this picker's child records.
            macros['FILM_ICON_MENU']=stock.graph.nodes[row['child']]['code']
            proof['FILM_ICON_MENU']=dict(child=row['child'],code=macros['FILM_ICON_MENU'])
    call=owner(settings['UI_SETP_CUSTOM_SET_CALL'])
    macros['CAPTION_CALL']=call['record'][0]
    proof['CALL']=dict(key=call['key'],resource=call['record'][0])
    return macros,proof


# Action-row captions without a stock menu owner, by X70 1.10 text ID.
TEXT_CAPTIONS={'UNPIN':0x57b,'DELETE':0x767,'RENAME':0xa75}


def text_captions(stock):
    """Map X70 action captions to this body's text IDs with identical string bytes
    (lib/resources/stock_text.py)."""
    from tools.bringup.locators.corpus import Corpus
    from decomp.mods.lib.resources.stock_text import Captions
    texts=Captions(Corpus(stock.firmware_id))
    macros,proof={},texts.proof()
    for name,resource in TEXT_CAPTIONS.items():
        macros['CAPTION_'+name],proof[name]=texts.match(resource)
    return macros,proof


# Stock bitmaps recipes draws, by X70 1.10 index: C1 pin sprite (C1..C7 follow
# it), Q tile BASE, Q tile pin plate and its C1 digit (C1..C7 follow it).
BITMAPS={'PIN_C1':(0x3e2,7),'QTILE_BASE':(0x565,1),'QTILE_PIN':(0x569,1),'QTILE_C1':(0x56a,7)}


def bitmaps(firmware_id):
    """Target bitmap indices whose descriptor and payload bytes equal X70's.

    Identical payloads draw identical pixels, so a target that repeats one keeps
    its first copy. Runs (C1..C7) must stay consecutive on the target.
    """
    from tools.bringup.locators.corpus import Corpus
    from tools.bringup.locators import menu_layout
    corpus=Corpus(firmware_id)
    keys=('width','height','kind','payload_size','payload_sha256')
    reference=menu_layout.reference_resources(corpus)['records']
    records=menu_layout.resources(corpus)['records']
    macros,proof={},{}
    for name,(index,count) in BITMAPS.items():
        ids=[]
        for offset in range(count):
            source=reference[index+offset]
            if not source.get('payload_sha256'):raise ValueError(f'Reference recipe bitmap {index+offset:#x} has no bounded payload')
            matches=sorted(r['id']&0xffffff for r in records
                           if r.get('payload_sha256') and all(r.get(k)==source[k] for k in keys))
            if not matches:raise ValueError(f'Recipe bitmap {index+offset:#x} has no identical target payload')
            ids.append(matches[0])
        if ids!=list(range(ids[0],ids[0]+count)):raise ValueError('Recipe bitmap run is not consecutive: '+name)
        macros['BITMAP_'+name]=ids[0]
        proof[name]=dict(reference=index,count=count,resource=ids[0])
    return macros,proof
