"""Exercise every enrolled stock choice through native Fn and Q inputs."""
from tools.walkthroughs.card_json import card_json
from fujimod.walkthroughs import ref,walkthrough
from tools.walkthroughs.target import firmware_id
from decomp.mods.lib.bindings.gen_catalog import stock_actions
from tools.walkthroughs.navigation import select_value

BATCH_SIZE=4
DR_BKT=5  # stock DRIVE's last bracket: mod modes follow it (qfn-stock/drive_actions.c)


def batch_size(action):
    return 2 if action['id']=='flash' else BATCH_SIZE

def open_picker(camera,item):
    """Open the picker the item's assigned control shows, stock's or Focalized UI's."""
    declaration=camera.inventory.items[camera.symbols[item]]
    control=None
    if 'fn' not in declaration['surfaces']:
        from decomp.mods.lib.resources.stock_choice_inputs import StockInputs
        stock=StockInputs(camera.inventory.manifest['target'])
        control=next(row for row in stock.controls()['controls']
                     if row.get('action')=='press'and row['id']in stock.profile['binding_controls'])['control_id']
    camera.open_function_picker(camera.function_picker(item),control)
    focal=camera.focalized_ui_menu
    if focal is None or not focal.open(camera.board):
        # Stock's picker stays drawn after its Fn session ends, and every item
        # shares one view: only a live session shows this press opened it.
        camera.wait_until(lambda:camera.word(camera.inventory.qfn['session'])
            ==camera.catalog.data['observation']['fn_assignment_session'],
            'native Fn picker session for '+item)
    assert camera.function_shows(item),(item,camera.menu())


def offered_count(camera,action):
    """How many choices the item's picker lists. DRIVE alone reserves room for
    mods' modes and lists the registered ones after DR BKT, among stock's."""
    item='qfn_stock_'+action['id']
    stock=len(action['values'])
    capacity=camera.inventory.items[camera.symbols[item]]['choice_capacity']
    if capacity==stock:return stock
    assert action['id']=='drive',(item,capacity,stock)
    open_picker(camera,item)
    # The picker also carries a hidden blank row, whose value is no choice.
    offered=sum(row['value']<capacity for row in camera.menu()['raw_items'])
    camera.press('back');camera.return_to_shooting()
    assert stock<=offered<=capacity,(item,stock,offered,capacity)
    return offered


def offered_index(camera,action,key):
    """The picker row of a stock choice, past any mod modes listed before it."""
    index=next(i for i,value in enumerate(action['values'])if value['key']==key)
    if action['id']!='drive':return index
    last_bracket=next(i for i,value in enumerate(action['values'])if value['key']==DR_BKT)
    extra=offered_count(camera,action)-len(action['values'])
    return index+extra if index>last_bracket else index


def open_fn_assignment(camera,guide):
    camera.return_to_shooting()
    roles=camera.catalog.data['menus']['roles']
    if 'button_dial' not in roles:
        # Bodies without BUTTON/DIAL SETTING (X100T) assign a function by holding its Fn button.
        from tools.walkthroughs.framing.function import hold_function_assignment
        assignment=(camera.symbols.get('x70_qfn_native_assignment_node')
                    or camera.catalog.stock_symbols()['ui_qfn_fn_assignment_node'])
        hold_function_assignment(camera,guide,lambda menu:menu['pointer']==assignment
                                 and menu['selected_item'] is not None and bool(menu['raw_items']))
        return camera.function_button_selector
    role=roles['button_dial']
    with guide.step('Choose BUTTON/DIAL SETTING'):
        camera.select_button_dial_menu()
    camera.press('right',navigation=True)
    with guide.step('Choose FUNCTION (Fn) SETTING'):
        camera.select_menu_item(ref(menu=role,key=0))
    camera.press('right',navigation=True)
    selector=camera.function_button_selector
    assert type(selector)is int,'The native catalog must name its physical Fn selector'
    with guide.step('Choose the function button'):select_value(camera,selector)
    camera.press('right',navigation=True)
    return selector


def assign_fn_key(camera,guide,key,title):
    selector=open_fn_assignment(camera,guide)
    with guide.step(title):select_value(camera,key)
    camera.press('menu');camera.return_to_shooting()
    return selector


def assign_fn(camera,guide,item):
    selector=open_fn_assignment(camera,guide)
    with guide.step('Assign '+item.removeprefix('qfn_stock_').replace('_',' ').upper()):
        select_value(camera,camera.assignment_key(item))
    camera.press('menu')
    binding=camera.word(camera.symbols['assigned']+selector*4)
    assert camera.word(binding+camera.inventory.qfn['owner'])==camera.symbols[item]
    camera.return_to_shooting()


def assign_picker(camera,guide,item):
    if 'fn' in camera.inventory.items[camera.symbols[item]]['surfaces']:
        assign_fn(camera,guide,item)
        return
    from decomp.mods.controls.walkthroughs.picker import choose_row
    actions=stock_actions(camera.inventory.manifest['target'])
    action=next(action for action in actions if 'qfn_stock_'+action['id']==item)
    option=next(index for index,row in enumerate(actions,1)if row['id']==action['id'])
    from decomp.mods.lib.resources.stock_choice_inputs import StockInputs
    stock=StockInputs(camera.inventory.manifest['target'])
    press=next(row for row in stock.controls()['controls']
               if row.get('action')=='press'and row['id']in stock.profile['binding_controls'])
    camera.open_menu_item('bindings_row_'+press['id'])
    choose_row(camera,guide,'bindings_row_'+press['id'],option,'Choose '+action['label'])
    camera.return_to_shooting()


def assign_q(camera,guide,item):
    with guide.step('Press and hold Q'):
        camera.hold_until('q',lambda menu:menu['pointer']==camera.address('edit_quick_menu'))
    with guide.step('Choose row 2, column 4'):
        camera.select_q_tile(2,4)
        assert camera.menu()['selected_item']['value']==7
    camera.press('menu')
    with guide.step('Assign '+item.removeprefix('qfn_stock_').replace('_',' ').upper()):
        select_value(camera,camera.assignment_key(item))
    camera.press('menu')
    assert camera.q_assignment(7)==item
    camera.return_to_shooting()


def readback(camera,guide,item,index):
    camera.return_to_shooting()
    with guide.step('Open the committed choice'):
        open_picker(camera,item)
        assert camera.menu()['selected_item']['value']==index,(item,index,camera.menu())
    with guide.step('Return to shooting'):
        camera.press('back')
        camera.return_to_shooting()



def apply_value(camera,guide,action,index,title):
    item='qfn_stock_'+action['id']
    assign_picker(camera,guide,item)
    apply_assigned_value(camera,guide,action,index,title)


def apply_drive(camera,guide,action,key,title):
    assign_picker(camera,guide,'qfn_stock_'+action['id'])
    apply_assigned_value(camera,guide,action,offered_index(camera,action,key),title)


def apply_assigned_value(camera,guide,action,index,title):
    item='qfn_stock_'+action['id']
    open_picker(camera,item)
    previous=camera.menu()['selected_item']['value']
    with guide.step(title):select_value(camera,index)
    camera.press('menu')
    if previous!=index:
        camera.verify_option(item,index,
            lambda camera,guide:readback(camera,guide,item,index))
    else:
        readback(camera,guide,item,index)


# FILTER OFF where ADVANCED FILTER is a shooting setting, not a DRIVE row.
FILTER_OFF={'x100t-111':1}


def prepare_iso_context(camera,guide,action,index,context):
    automatic=action['values'][index]['key']==0
    if context.get('iso_auto')==automatic:return
    target=camera.inventory.manifest['target'];actions=stock_actions(target)
    from decomp.mods.lib.resources.stock_choices import inputs
    if adv_filter_drive_key(target) is None:
        # No DRIVE row opens ADVANCED FILTER here (X100T): FILTER is its own
        # shooting setting, and any filter but OFF (key 1) offers plain AUTO,
        # as ADV does on the X70. Measured in the emulator: with OFF, ISO AUTO
        # (key 0) is status 2; with filter key 3 it is 0.
        mode=next(row for row in actions if row['id']=='rec_adv_mode_filter')
        key=next(v['key']for v in mode['values']if v['key']!=FILTER_OFF[target]) if automatic else FILTER_OFF[target]
        mode_index=next(i for i,v in enumerate(mode['values'])if v['key']==key)
        apply_value(camera,guide,mode,mode_index,'Select a FILTER' if automatic else 'Select FILTER OFF')
        number=800 if action['values'][index]['number']==400 else 400
        prime=next(i for i,v in enumerate(action['values'])if v['number']==number)
        # FILTER may share ISO's control: assign ISO again with its prime value.
        apply_value(camera,guide,action,prime,'Select ISO '+str(number))
        context['iso_auto']=automatic
        return
    mode=next(row for row in actions if row['id']=='drive')
    # Stock DRIVE key 13 enters ADV; the filter picker requires that mode.
    key=13 if automatic else inputs(target).profile['mode']['stills_key']
    title='Select ADVANCED FILTER' if automatic else 'Select STILLS'
    mode_fn='fn'in camera.inventory.items[camera.symbols['qfn_stock_'+mode['id']]]['surfaces']
    iso_fn='fn'in camera.inventory.items[camera.symbols['qfn_stock_iso']]['surfaces']
    if mode_fn==iso_fn:raise ValueError('ISO mode and value need independent assigned controls')
    apply_drive(camera,guide,mode,key,title)
    # Mode entry may select AUTO itself. Prime a different ISO through Apply
    # so the tested AUTO value must perform a real setting change.
    number=800 if action['values'][index]['number']==400 else 400
    prime=next(i for i,v in enumerate(action['values'])if v['number']==number)
    # Reuse ISO's assigned control while changing its mode context.
    apply_assigned_value(camera,guide,action,prime,'Select ISO '+str(number))
    context['iso_auto']=automatic


def toggle_red_eye(camera,guide):
    from decomp.mods.lib.resources.stock_choices import inputs
    target=camera.inventory.manifest['target'];source=inputs(target)
    setting=next(key for key,name in source.setting_names.items()if name=='UI_SETP_RED_EYE')
    stock=camera._menu_references().stock
    nodes=[node for node in stock.nodes.values()if node['setting']==setting and node['kind']!=4]
    if len(nodes)!=1:raise ValueError('RED EYE REMOVAL lacks one navigable stock picker')
    reference=stock.reference(nodes[0]['pointer'])
    camera.press('back');camera.return_to_shooting()
    camera.open_menu_item(reference)
    current=camera.menu()['selected_item']['value']
    choices=[row['key']for row in nodes[0]['rows']if row['key']!=current]
    if len(choices)!=1:raise ValueError('RED EYE REMOVAL is not a two-value setting')
    value=choices[0]
    with guide.step('Change RED EYE REMOVAL'):select_value(camera,value)
    camera.press('menu');camera.return_to_shooting()
    with guide.step('Read back RED EYE REMOVAL'):
        camera.open_menu_item(reference)
        assert camera.menu()['selected_item']['value']==value
    camera.press('back');camera.return_to_shooting()


def auto_mode_assignment(source,resources):
    from decomp.mods.lib.resources.stock_choices import rows
    node=source.native_node(source.symbol('ui_qfn_fn_assignment_node'))
    matches=[row['key']for row in rows(source,node)
        if any('AUTO'in(text:=resources.text(resource)[0].upper())and'ON/OFF'in text
            for resource in row['record'][:2])]
    if len(matches)!=1:raise ValueError('AUTO MODE ON/OFF lacks one native Fn assignment')
    return matches[0]


def toggle_auto_mode(camera,guide):
    from decomp.mods.lib.resources.stock_choices import inputs
    source=inputs(camera.inventory.manifest['target'])
    key=auto_mode_assignment(source,camera._menu_references().resources)
    assign_fn_key(camera,guide,key,'Assign AUTO MODE ON/OFF')
    with guide.step('Change AUTO MODE'):camera.press('fn')
    camera.return_to_shooting()


def flash_choice_context(camera,guide,item,index):
    def available():
        menu=camera.menu()
        return sum(row['value']==index and status<2
            for row,status in zip(menu['raw_items'],menu['item_statuses']))==1
    # Cover both native red-eye configurations in each exposure context.
    # AUTO MODE is a stock Fn action and remains an electrical button input.
    for attempt in range(2):
        if available():return
        toggle_red_eye(camera,guide);open_picker(camera,item)
        if available():return
        if not attempt:
            toggle_auto_mode(camera,guide);open_picker(camera,item)
    raise ValueError('Native FLASH choice remains unavailable after stock prerequisites: '+str(index))


def value_indices(action,entry,count):
    indices=[(entry+offset)%count for offset in range(1,count+1)]
    if action['id']=='iso':indices.sort(key=lambda index:action['values'][index]['key']==0)
    return indices


def run(camera,guide,action,surface,*,first=0,stop=None,prepared=False):
    if action['id']!='shutter_speed':
        return _run(camera,guide,action,surface,first=first,stop=stop,prepared=prepared,frames=None)
    from tools.walkthroughs.scene import exposure_preview
    target=camera.inventory.manifest['target']
    if target in MANUAL_APERTURE:
        # With the aperture ring on A the X100T previews in auto exposure (mode
        # 0x21): brightness holds whatever the shutter speed. An aperture
        # value makes it manual (0x23), whose preview follows the speed.
        camera.return_to_shooting()
        camera.set_control_position('aperture_ring',MANUAL_APERTURE[target],
            lambda:camera.word(camera.symbols['ui_input_settings'])==0x23)
        camera.return_to_shooting()
    with exposure_preview(camera) as frames:
        _run(camera,guide,action,surface,first=first,stop=stop,prepared=prepared,frames=frames)
    check_exposure_preview(guide)


# Stock previews manual shutter speeds faster than 1/125 by shortening live
# integration; from 1/30 to 1/125 it holds its 10 ms preview at the gain floor.
# Value numbers are 100 / seconds.
SIMULATED_FROM=12500
# Aperture ring position that gives manual exposure, where A would not.
MANUAL_APERTURE={'x100t-111':'8'}
PREVIEW_EV_TOLERANCE=0.3


def check_exposure_preview(guide):
    """A fast manual shutter speed darkens the preview; it must track the speed.

    The X-E2S sensor model follows the camera: card 38 read the curtain
    comparators per dial position and card 34 measured still light at nominal
    + 0.2-0.3 ms. The preview here
    is the sensor's live integration and gain, so a dark frame is checked
    against the selected value instead of refused as a missing scene.
    """
    import math
    samples=guide.report['exposure_preview']
    for sample in samples:
        exposure=sample['exposure']
        assert exposure and exposure['seconds']>0 and sample['mean_level'] is not None,sample
        sample['light']=exposure['seconds']*exposure['analog_gain']
    manual=sorted((s for s in samples if 0<s['number']<0xffff0000),key=lambda s:s['number'])
    for slower,faster in zip(manual,manual[1:]):
        assert faster['mean_level']<=slower['mean_level']+1,(slower,faster)
        # Below SIMULATED_FROM the preview integration is held (X-E2S: 10 ms)
        # or near the frame time (X100T: 16-18 ms, brightened past analog
        # gain), so light is compared only where it simulates the speed.
        if slower['number']>=SIMULATED_FROM:
            assert faster['light']<=slower['light']*1.02,(slower,faster)
        if slower['number']>SIMULATED_FROM:
            nominal=math.log2(faster['number']/slower['number'])
            measured=math.log2(slower['light']/faster['light'])
            assert abs(measured-nominal)<=PREVIEW_EV_TOLERANCE,(slower,faster,nominal,measured)


def live_exposure(camera):
    import json
    state,=card_json(camera.board.native.device_state_values('exr2-isp-image-input'))
    return ((state.get('sensor')or{}).get('exposed')or{}).get('exposure')


def sample_preview(camera,guide,action,index,frames):
    camera.return_to_shooting()
    # The X100T live view takes frames to adopt a new speed: sample a frame
    # captured after the sensor exposure holds still.
    for _ in range(20):
        before=live_exposure(camera);camera.advance(50_000_000)
        if live_exposure(camera)==before:break
    else:raise AssertionError(('Preview exposure does not settle',index,before))
    seen=len(frames);camera.capture()
    shooting=[f for f in frames[seen:] if f['boundary']=='capture'] or [f for f in frames if f['boundary']=='capture']
    guide.report.setdefault('exposure_preview',[]).append(dict(index=index,
        number=action['values'][index]['number'],exposure=live_exposure(camera),
        mean_level=shooting[-1]['mean_level']if shooting else None))


def _run(camera,guide,action,surface,*,first=0,stop=None,prepared=False,frames=None):
    item='qfn_stock_'+action['id']
    if action['id']=='flash' and surface=='values' and not prepared:
        face=next(row for row in stock_actions(camera.inventory.manifest['target'])if row['id']=='facedetect')
        index=next(i for i,v in enumerate(face['values'])if v['number']==1)
        apply_value(camera,guide,face,index,'Select FACE DETECTION')
    if action['id']=='drange' and surface=='values':
        iso=next(row for row in stock_actions(camera.inventory.manifest['target'])if row['id']=='iso')
        index=next(i for i,v in enumerate(iso['values'])if v['number']==800)
        apply_value(camera,guide,iso,index,'Select ISO 800')
    adv_key=(adv_filter_drive_key(camera.inventory.manifest['target'])
             if action['id']=='rec_adv_mode_filter' else None)
    if action['id']=='rec_adv_mode_filter' and surface=='values' and not prepared and adv_key is not None:
        drive=next(row for row in stock_actions(camera.inventory.manifest['target']) if row['id']=='drive')
        apply_drive(camera,guide,drive,adv_key,'Enter ADVANCED FILTER through DRIVE')
    if surface=='q':
        count=offered_count(camera,action)
        assign_q(camera,guide,item)
        # The value guides commit and read back every logical choice. This
        # row additionally needs every actual Q display and a Q commit.
        camera.press('q',navigation=True);camera.select_q_tile(2,4)
        entry=camera.q_preview(item)
        # Added DRIVE modes that exist only inside the DRIVE screen (CUSTOM
        # SETTINGS BKT) are not Q choices: walk the ring Q actually offers.
        ring=[entry]
        for _ in range(count):
            camera.dial(1);current=camera.q_preview(item)
            if current==entry:break
            ring.append(current)
        else:raise AssertionError(('Native Q choices do not wrap',item,ring))
        assert set(range(len(action['values'])))<=set(ring)<=set(range(count)),(item,ring)
        for offset in range(count):
            index=(entry+offset)%count
            if index not in ring:continue
            for _ in range(count+1):
                current=camera.q_preview(item)
                if current==index:break
                camera.dial(1 if index>current else -1)
            else:raise AssertionError(('Native Q choice is unavailable',item,index))
            with guide.step('View value '+str(index+1)+' in Q'):
                assert camera.q_preview(item)==index
            visited=index
        index=visited
        assert index!=entry,('Native Q row has no different value',item)
        with guide.step('Press Q to apply'):
            camera.press('q')
        camera.verify_option(item,index,
            lambda camera,guide:readback(camera,guide,item,index))
        if frames is not None:sample_preview(camera,guide,action,index,frames)
        return
    if not prepared:assign_picker(camera,guide,item)
    count=offered_count(camera,action)
    open_picker(camera,item)
    menu=camera.menu()
    entry=menu['selected_item']['value']
    indices=value_indices(action,entry,count)[first:stop]
    camera.press('back');camera.return_to_shooting()
    context={'iso_auto':False} if prepared else {}
    for index in indices:
        if action['id']=='iso':prepare_iso_context(camera,guide,action,index,context)
        open_picker(camera,item)
        if action['id']=='flash':flash_choice_context(camera,guide,item,index)
        menu=camera.menu()
        if menu['selected_item']['value']==index:
            prime=next(row['value'] for row,status in zip(menu['raw_items'],menu['item_statuses'])
                       if row['value']!=index and status<2)
            camera.press('back');camera.return_to_shooting()
            apply_assigned_value(camera,guide,action,prime,'Select a different value before the commit check')
            open_picker(camera,item)
        with guide.step('Choose value '+str(index+1)):
            select_value(camera,index,cursor_wait=True)
        camera.press('menu')
        camera.verify_option(item,index,
            lambda camera,guide,index=index:readback(camera,guide,item,index))
        if frames is not None:sample_preview(camera,guide,action,index,frames)


def choice_guide(action,surface,prerequisite=None,*,first=0,stop=None):
    title=('Choose every '+action['label']+' value' if surface=='values'
           else 'View every '+action['label']+' value in Q')
    if surface=='values' and len(action['values'])>batch_size(action):
        title='Choose '+action['label']+f' values, part {first//batch_size(action)+1}'
    @walkthrough(title,start_from=prerequisite)
    def choose(camera,guide):run(camera,guide,action,surface,first=first,stop=stop,
        prepared=action['id'] in ('iso','rec_adv_mode_filter','flash') and surface=='values')
    choose.walkthrough_factory=True
    return choose


_actions=stock_actions(firmware_id())
from decomp.mods.lib.resources.stock_choices import inputs
from decomp.mods.lib.resources.stock_assignment_catalog import added_surfaces


def adv_filter_drive_key(target):
    """The DRIVE row that opens ADVANCED FILTER (13 on the X70, X-E2 and X-E2S),
    or None where the filter is a shooting-menu setting of its own (X100T)."""
    from decomp.mods.lib.resources.stock_choices import rows
    source=inputs(target)
    drive=next(address for address in source.graph.roots if address and
        source.setting_names.get(source.native_node(address)[2])=='UI_SETP_CONTINUOUS')
    return next((row['key'] for row in rows(source,source.native_node(drive)) if row.get('child')
        and source.setting_names.get(source.native_node(row['child'])[2])=='UI_SETP_ADV_FILTER'),None)


# X-E2 manual pp. 72/148: extended ISO requires JPEG and mechanical shutter.
# Keep native setup as checked prerequisites, shared by bounded value guides.
# https://dl.fujifilm-x.com/support/manual/x/fujifilm_xe2_manual_en.pdf
@walkthrough('Prepare JPEG for native ISO choices',role='test')
def iso_jpeg(camera,guide):
    quality=next(action for action in _actions if action['id']=='quality')
    index=next(i for i,value in enumerate(quality['values']) if value['key']==0)
    apply_value(camera,guide,quality,index,'Select FINE JPEG')


@walkthrough('Prepare mechanical shutter for native ISO choices',start_from=iso_jpeg,role='test')
def iso_shutter(camera,guide):
    shutter=next(action for action in _actions if action['id']=='shutter_type')
    index=next(i for i,value in enumerate(shutter['values']) if value['key']==0)
    apply_value(camera,guide,shutter,index,'Select MECHANICAL SHUTTER')


@walkthrough('Prepare stills mode for native ISO choices',start_from=iso_shutter,role='test')
def iso_stills(camera,guide):
    drive=next(action for action in _actions if action['id']=='drive')
    key=inputs(camera.inventory.manifest['target']).profile['mode']['stills_key']
    index=next(i for i,value in enumerate(drive['values']) if value['key']==key)
    apply_value(camera,guide,drive,index,'Select STILLS')


@walkthrough('Assign the native ISO picker',start_from=iso_stills,role='test')
def iso_ready(camera,guide):
    assign_picker(camera,guide,'qfn_stock_iso')


_adv_key=adv_filter_drive_key(firmware_id())
if _adv_key is not None:
    @walkthrough('Enter advanced-filter mode through DRIVE',role='test')
    def filter_mode(camera,guide):
        drive=next(action for action in _actions if action['id']=='drive')
        apply_drive(camera,guide,drive,_adv_key,'Enter ADVANCED FILTER through DRIVE')


@walkthrough('Assign the native advanced-filter picker',
    start_from=filter_mode if _adv_key is not None else None,role='test')
def filter_ready(camera,guide):
    assign_picker(camera,guide,'qfn_stock_rec_adv_mode_filter')


@walkthrough('Prepare face detection for native flash choices',role='test')
def flash_face(camera,guide):
    face=next(action for action in _actions if action['id']=='facedetect')
    index=next(i for i,value in enumerate(face['values']) if value['number']==1)
    apply_value(camera,guide,face,index,'Select FACE DETECTION')


@walkthrough('Assign the native flash picker',start_from=flash_face,role='test')
def flash_ready(camera,guide):
    assign_picker(camera,guide,'qfn_stock_flash')


_prerequisites={'iso':iso_ready,'rec_adv_mode_filter':filter_ready,'flash':flash_ready}
for _action in _actions:
    _batch=batch_size(_action)
    for _first in range(0,len(_action['values']),_batch):
        _stop=min(_first+_batch,len(_action['values']))
        _values=choice_guide(_action,'values',_prerequisites.get(_action['id']),
            # The last part takes every row left, a mod's DRIVE modes included.
            first=_first,stop=None if _stop==len(_action['values'])else _stop)
        _suffix='' if len(_action['values'])<=_batch else f'_{_first+1:04d}_{_stop:04d}'
        globals()[_action['id']+'_values'+_suffix]=_values
    if 'q' in added_surfaces(inputs(firmware_id()),_action):
        globals()[_action['id']+'_q']=choice_guide(_action,'q',_values)
del _values,_action
