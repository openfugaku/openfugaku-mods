"""Read-only checks. Explicit masks/allowances are saved in every receipt."""
from hashlib import sha256
from io import BytesIO
import struct

from PIL import Image, ImageChops, ImageDraw
from decomp.mods.lib.menu.tests.conformance.compiler_layout import field

# backup.h: two complete 0x170c-byte images, and the resident parameter
# image. Seven 0x100-byte custom slots start at +0xf04 in each image.
BACKUPS = (0xc9bef0, 0xc9d5fc, 0xd08358)
RANGES = []
CUSTOM = []
LAYOUT = None


def configure(layout):
    global LAYOUT
    LAYOUT=layout
    size=layout['structs']['backup']['bytes']
    blocks=field(layout,'backup','blocks')
    RANGES[:]=[(b,b+size) for b in BACKUPS]
    CUSTOM[:]=[(b+blocks['offset'],b+blocks['offset']+blocks['bytes']) for b in BACKUPS]


def layout():
    if LAYOUT is None:raise RuntimeError('Compiler layout is required before gate observations')
    return LAYOUT


def member(board,address,typename,name,core=0):
    value=field(layout(),typename,name)
    return int.from_bytes(board.read_memory(address+value['offset'],value['bytes'],core),'little')
def physical(address):
    return address & ~0x40000000 if 0x40000000 <= address < 0x60000000 else address


def forbidden_stores(probe, mod_regions):
    """Stock copies are allowed; any protected-image store from mod PC fails."""
    layout();errors = []
    if not probe.get('enabled') or probe.get('violation'):
        errors.append({'error':'incomplete access probe','detail':probe.get('violation')})
    for record in probe.get('records',[]):
        if record['source'] not in ('cpu-write','cpu-exclusive-write'):
            continue
        lo,hi = record['physical'],record['physical']+record['size']
        protected = any(lo < end and start < hi for start,end in RANGES)
        if protected and any(start <= physical(record['pc']) < end for start,end in mod_regions):
            errors.append({**record,'error':'protected-image store from mod code'})
    return errors


def custom_slots(board):
    """Every byte, not just a hash: seven slots in all three images."""
    layout()
    return {hex(start):{'size':end-start,'bytes':bytes(board.read_memory(start,end-start,0)).hex(),
                       'sha256':sha256(bytes(board.read_memory(start,end-start,0))).hexdigest()}
            for start,end in CUSTOM}


def forbidden_writers(calls,mod_regions,mod_screen):
    """Passive stock-entry receipts: direct mod callers and flash paths."""
    errors=[]
    for call in calls:
        from_mod=any(lo <= physical(address & ~1) < hi for lo,hi in mod_regions
                     for address in (call['lr'],call.get('caller_pc',call['lr'])))
        slot_path=call.get('custom_slot_path',False)
        if from_mod and slot_path:
            errors.append({**call,'error':'mod call into stock custom-slot writer'})
        if mod_screen and slot_path and call.get('flash_path',False):
            errors.append({**call,'error':'custom-slot flash path during mod screen'})
    return errors


def whole_image_copies(copies,slot_changes):
    """Reviewed stock Apply copies; all other custom-slot reads stay forbidden."""
    if not copies or slot_changes is None or slot_changes:return []
    layout()
    start,end=RANGES[0]
    destinations={0x8a3970:BACKUPS[1],0x8a39ac:0xbe0a00}
    accepted=[]
    for call in copies:
        lr=physical(call['lr'])
        if (lr in destinations and physical(call['destination'])==destinations[lr]
            and physical(call['source'])==start and call['count']==end-start
            and call.get('returned_instructions',0)>call['instructions']
            and list(map(tuple,call.get('read_spans',())))==[(start,end)]
            and call.get('read_pcs') and all(0x9bf68c<=physical(pc)<0x9bf824 for pc in call['read_pcs'])):
            accepted.append(call)
    return accepted


def forbidden_card_reads(probe, mod_card,*,copies=(),slot_changes=None):
    """CPU reads/exclusives into any of the seven stock slots on a mod card.

    An entering/leaving key is guarded conservatively if either endpoint or
    any intermediate paused sample has the mod card or its popup active.
    Observer reads/model transfers are distinguished from CPU accesses.
    """
    layout()
    if not mod_card:return []
    allowed=whole_image_copies(copies,slot_changes)
    errors=[]
    for record in probe.get('records',[]):
        if record['source'] not in ('cpu-read','cpu-exclusive-read'):continue
        lo,hi=record['physical'],record['physical']+record['size']
        if any(lo<end and start<hi for start,end in CUSTOM):
            if any(record['core']==call['core'] and
                   call['instructions']<=record['instructions']<call['returned_instructions'] and
                   record['pc'] in call['read_pcs'] and
                   physical(call['source'])<=lo<hi<=physical(call['source'])+call['count'] for call in allowed):
                continue
            errors.append({**record,'error':'custom-slot read on mod card'})
    return errors


def stock_settings(board):
    """Byte snapshots of every persisted ordinary setting, plus input state.

    backup.h declares 0xe74 persisted bytes at +0x10 in each image. Input
    compares the 0x700-byte ordinary settings view used by stock/recipes
    snapshot tests; later UI runtime flags are not setting values. Raw bytes
    are retained, so a hash match does not hide an omitted setting.
    """
    body=field(layout(),'backup','body')
    ranges=[(b+body['offset'],layout()['saved_settings_bytes']) for b in BACKUPS]+[(0xca6cf0,0x700)]
    return {hex(a):{'size':n,'sha256':sha256(bytes(board.read_memory(a,n,0))).hexdigest(),
                    'bytes':bytes(board.read_memory(a,n,0)).hex()} for a,n in ranges}


def settings_changes(before,after):
    result={}
    for address,old in before.items():
        new=after.get(address)
        if new is None or new['size']!=old['size']:result[address]={'error':'missing or resized setting image'};continue
        a,b=bytes.fromhex(old['bytes']),bytes.fromhex(new['bytes'])
        changed=[i for i,(x,y) in enumerate(zip(a,b)) if x!=y]
        if changed:result[address]={'changed_offsets':changed,'before_sha256':old['sha256'],'after_sha256':new['sha256']}
    return result


def u(board,address,size=4):
    return int.from_bytes(board.read_memory(address,size,0),'little')


def dump_rows(board):
    """Raw 8-word records, node, child keys, cursor, history and row flags."""
    pointer = member(board,0xc90900,'cursor','node_0')
    if not pointer:
        return {'pointer':0,'records':[],'children':[],'cursor':member(board,0xc90900,'cursor','start_8'),
                'active':member(board,0xc90900,'cursor','active_1368')}
    words=[member(board,pointer,'node',name) for name in
           ('index_0','value_4','id_8','value_c','value_10','parent_14','children_18','records_1c','value_20')]
    children=[]
    if words[6]:
        for index in range(257):
            address=words[6]+index*layout()['structs']['child']['bytes']
            key,node=(member(board,address,'child',f) for f in ('key','node'))
            if key == 0x7ffffffe and node == 0: break
            if index == 256: raise ValueError('unterminated menu children')
            children.append({'key':key,'node':node})
    records=[]
    if words[7]:
        for index in range(len(children)):
            address=words[7]+index*layout()['structs']['record']['bytes']
            value=field(layout(),'record','word');width=field(layout(),'record','word[0]')['bytes']
            records.append([u(board,address+value['offset']+i,width) for i in range(0,value['bytes'],width)])
    status=field(layout(),'cursor','status_20[0]')
    history=field(layout(),'cursor','history_12c0')
    return dict(pointer=pointer,node=words,children=children,records=records,
                wrap=member(board,pointer,'node','value_10')!=1,
                parent_slots=member(board,words[5],'node','value_c') if words[5] else 0,
                cursor=member(board,0xc90900,'cursor','start_8'),filtered=member(board,0xc90900,'cursor','filtered_c'),
                top=member(board,0xc90900,'cursor','value_14'),visible=member(board,0xc90900,'cursor','visible_1c'),
                statuses=[u(board,0xc90900+status['offset']+status['bytes']*i,status['bytes']) for i in range(len(children))],
                depth=member(board,0xc90900,'cursor','depth_1360'),active=member(board,0xc90900,'cursor','active_1368'),
                history=board.read_memory(0xc90900+history['offset'],history['bytes'],0).hex())


def scene_finished(state,construction_return=None):
    """UILIB writes the token before building: wait for its packet to return.

    Slide timer command 0x8000 may have equal tokens while the copied command
    is still 0x41e9. Neither a waiting task nor a saved return admits it.
    """
    consumed=(state['sender_token'] != 0 and
            state['packet_token']==state['sender_token']==state['consumer_token'] and
            state['copied_command']==state['sender_command'])
    if not consumed:return False
    if state['tasks']['uilib']['status']==0x12:return True
    if construction_return is None:return False
    fields=('sender_token','consumer_token','packet_token','sender_command','copied_command',
            'menu_pointer','cursor','subcursor','current_page','ui_mode')
    if any(state[name]!=construction_return[name] for name in fields):return False
    copy=state['graphics'].get('last_copy')
    # Job ordinals are monotonic on the single graphics engine. Greater
    # than jobs STARTED at the verified return excludes a preparatory copy
    # already in flight while construction was still running.
    return bool(copy and copy['completed_job']>construction_return['graphics']['started'])


def carried_scene_return(proof,state):
    """Reuse a validated observation only for its exact copied scene.

    Portable board state does not contain the host walker's observation.
    This never changes checkpoint identity or permits a newer partial scene.
    """
    if not proof or not proof.get('passed') or not proof.get('publication'):return None
    saved=proof.get('after',{})
    copy=saved.get('graphics',{}).get('last_copy')
    if not copy or copy!=state['graphics'].get('last_copy'):return None
    if any(proof['publication'].get(name)!=copy.get(name) for name in ('destination','bytes','sha256')):return None
    returned=proof.get('construction_return')
    if not returned or not idle(saved,returned) or not scene_finished(state,returned):return None
    return returned


def final_copy(state, completed_before):
    """An earlier preparatory copy cannot survive later unfinished draw work."""
    copy=state['graphics'].get('last_copy')
    return bool(copy and copy['completed_job']>completed_before and
                copy['completed_job']==state['graphics']['completed'])


def idle(state,construction_return=None):
    g=state['graphics']
    return (scene_finished(state,construction_return) and state['initialized']==1 and not state['pending_render'] and
            not state['batch_busy'] and not state['commands_dirty'] and
            not state['batch_callback'] and not state['display_pending'] and
            not state['ui_busy'] and not state['ui_pending'] and
            not g['busy'] and not g['command_pending'] and not g['status'] and
            g['started']==g['completed'] and g['acknowledgments']>=g['completed'])


def no_render_change(before,after):
    """A periodic command word alone is not a newly posted scene packet.

    Admission still requires idle()/scene_finished(), including a quiescent
    UILIB or a qualifying completed copy. All token/context/graphics work
    and the exact previous complete copy must remain unchanged.
    """
    fields=('sender_token','consumer_token','packet_token','menu_pointer','cursor',
            'subcursor','current_page','ui_mode')
    a,b=before['graphics'],after['graphics']
    return bool(a.get('last_copy') and a['last_copy']['completed_job']==a['completed'] and
                a['last_copy']==b.get('last_copy') and
                a['started']==a['completed']==b['started']==b['completed'] and
                all(before[k]==after[k] for k in fields))


def tab_group_ready(rows,ui_mode):
    """Stock changes UI mode before rebuilding the tabs' filtered rows."""
    from decomp.mods.lib.menu.tests.conformance.stock_refs import TABS,SHOOTING,SETUP
    if rows.get('pointer')!=TABS:return False
    target={3:SHOOTING,5:SETUP}.get(ui_mode)
    if target is None:return False
    expected={i for i,child in enumerate(rows['children']) if child['node']==target}
    visible={i for i,status in enumerate(rows['statuses']) if status<2}
    return bool(expected and expected==visible and rows['visible']==len(expected)
                and rows['cursor'] in expected)


def copy_matches_selected_plane(copy,state):
    frame=((state.get('display') or {}).get('last_frame') or {})
    return bool(copy and any(
        plane.get('source')==copy['destination'] and plane.get('captured_bytes')==copy['bytes']
        and plane.get('sha256')==copy['sha256'] and plane.get('width')==frame.get('width')
        and plane.get('height')==frame.get('height') and plane.get('origin')==[0,0]
        and plane.get('alpha_field',0)>0 for plane in frame.get('graphics',[])))


def image(png): return Image.open(BytesIO(png)).convert('RGB')


def stock_reset_errors(board,rows,png,label,*,details=None,pixels=True):
    """Validate RESET's linked descriptor and reject its empty dialog plate."""
    from decomp.mods.lib.menu.tests.conformance.stock_refs import reset_descriptor,confirmation_pixels
    node=reset_descriptor(board)
    if details is not None:
        details.update(pointer=node['pointer'],menu_id=node['menu_id'],
                       setting_id=node['setting_id'],setup_row=node['setup_row'],resource=node['resource'])
    errors=[]
    if rows['pointer']!=node['pointer'] or rows['node'][0]!=node['menu_id']:
        errors.append('Stock RESET capture has the wrong linked descriptor')
    if pixels and label in ('confirm','reset-confirm') and not confirmation_pixels(png):
        errors.append('Stock RESET confirmation is an empty plate')
    return errors


def masked(im,rectangles):
    im=im.copy(); draw=ImageDraw.Draw(im)
    for x0,y0,x1,y1 in rectangles:
        draw.rectangle((x0,y0,x1-1,y1-1),fill=(0,0,0))
    return im


def frame_digest(png,rectangles=()):
    return sha256(masked(image(png),rectangles).tobytes()).hexdigest()


def pixel_compare(stock,mod,out,*,crop=None,mod_crop=None,masks=()):
    a,b=image(stock),image(mod)
    if a.size!=b.size: return {'passed':False,'error':'LCD size differs'}
    a,b=masked(a,masks),masked(b,masks)
    if crop: a,b=a.crop(crop),b.crop(mod_crop or crop)
    diff=ImageChops.difference(a,b)
    changed=sum(rgb!=(0,0,0) for rgb in diff.get_flattened_data())
    a.save(out/'stock-compared.png'); b.save(out/'mod-compared.png')
    diff.point(lambda x:min(255,x*4)).save(out/'diff.png')
    return dict(passed=changed==0,changed_pixels=changed,total_pixels=a.width*a.height,
                crop=crop,mod_crop=mod_crop or crop,masks=list(masks),text_policy='Only declared different strings masked; matching text retained')


def band_rows(png,x,*,y_min=48,y_max=432):
    """Find a flat selected band in an explicitly blank column.

    Theme colors are sampled rather than assumed white. Themes can inset
    the band symmetrically inside a 48-pixel slot (32..48 pixels); the
    center must still agree with the stock slot. No adaptive text masking.
    """
    im=image(png); runs=[]; start=y_min; last=im.getpixel((x,start))
    for y in range(y_min+1,y_max+1):
        rgb=im.getpixel((x,y)) if y<y_max else None
        if rgb!=last:
            if 32<=y-start<=48: runs.append([start,y,last])
            start,last=y,rgb
    return runs


def cursor_errors(rows,png,kind,*,details=None):
    if not rows['active'] or kind in ('dialog','notice','custom','tabs','live'):
        return []
    cursor=rows['cursor']; statuses=rows['statuses']
    if cursor>=len(statuses) or statuses[cursor]>=2:
        return ['cursor selects missing, hidden or disabled row']
    # Cursor filtered index is independent of raw row when rows are hidden.
    filtered=sum(s<3 for s in statuses[:cursor])
    if rows['filtered']!=filtered:
        return ['raw/filtered cursor disagree with visibility flags']
    if kind in ('q','fn'):
        # These use tile/scroller selection, not a 48-pixel list band.
        # Full stock/fixture pixel comparisons retain selection artwork.
        return []
    if kind=='card':
        # Six-slot stock descriptors center their visible rows, including
        # remembered submenus. Only the compiled mod-page opener contract
        # opts a card out of that stock centering; addresses do not classify it.
        capacity=rows['node'][3]
        stock_control=not rows.get('mod_card',False)
        offset=(capacity-min(capacity,rows['visible']))//2*48 if stock_control else 0
        # These native rows have text from x=114. x=164 crosses glyphs
        # (OPERATION VOL.); their blank inner margin is x=104.
        expected=96+offset+(filtered%capacity)*48; x=104 if stock_control else 164
        window=(96,96+capacity*48)
    elif kind=='popup':
        # The native popup inherits its parent's window: RESET's descriptor
        # says six rows, but SETUP supplies the seven-slot popup template.
        capacity=rows.get('parent_slots') or rows['node'][3]
        slots=min(capacity,rows['visible'])
        origin=48+(7-capacity)*24+(capacity-slots)//2*48
        expected=origin+(filtered-rows['top'])*48; x=670
        # Popup scroll can show a seventh native row even when the parent
        # card descriptor centers its origin using six slots. Its right
        # Include the popup's 16px arrow gutters, excluding the parent card
        # below its bottom border. A parent band uses the same accent color
        # and would otherwise make a correct popup band appear duplicated.
        # Retain the observed seventh ISO row even with a six-slot parent.
        window=(max(0,origin-16),min(480,max(origin+slots*48,expected+48)+16))
    else: expected=72+(filtered%7)*48; x=164;window=(72,408)
    runs=band_rows(png,x,y_min=window[0],y_max=window[1])
    # Unselected rows also form flat 46/48px runs. Their background color
    # occupies many rows; accepting it would let a stale selected band pass.
    # In this blank column the selected fill occupies at most one slot.
    # Stock also uses that color for isolated 1/2px separators; count only
    # runs thicker than those lines, including large background areas.
    from collections import Counter
    from itertools import groupby
    im=image(png);counts=Counter()
    for rgb,pixels in groupby(im.getpixel((x,y)) for y in range(*window)):
        length=sum(1 for _ in pixels)
        if length>2:counts[rgb]+=length
    if details is not None:
        details.update(column=x,row_window=window,expected_y=expected,runs=runs,
                       colors=[{'rgb':rgb,'pixels':count} for rgb,count in counts.items()],
                       matched_runs=[run for run in runs if abs(run[0]+run[1]-(2*expected+48))<=1 and counts[run[2]]<=48])
    if not any(abs(lo+hi-(2*expected+48))<=1 and counts[rgb]<=48 for lo,hi,rgb in runs):
        return [f'visible band does not match cursor: expected y={expected}, column={x}, observed={runs}']
    return []


def row_compare(a,b,*,stock_index,mod_index):
    """Compare geometry/control words; preserve raw resource/setting IDs.

    Row words 0/1/4 are declared label/value/setting substitutions. Other
    words must match, rather than masking an entire row record.
    """
    ar,br=a['records'][stock_index],b['records'][mod_index]
    differences={str(i):[ar[i],br[i]] for i in (2,3,5,6,7) if ar[i]!=br[i]}
    return dict(passed=not differences,stock_record=ar,mod_record=br,
                substitutions=[0,1,4],differences=differences,
                stock_index=stock_index,mod_index=mod_index)
