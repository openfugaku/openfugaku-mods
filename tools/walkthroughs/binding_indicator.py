"""Assert a binding's native registered value and its composed LCD value ink."""
from io import BytesIO
import struct
from typing import NamedTuple
from contextlib import contextmanager
from collections import deque

from PIL import Image


class Indication(NamedTuple):
    key:int
    ink:bytes


class IndicatorPresentationState(NamedTuple):
    revision:int
    request_identity:tuple


class IndicatorPresentation(NamedTuple):
    revision:int
    request_identity:tuple
    frame:dict


CACHE_BITMAP_SIZE=(180,96)
CACHE_BITMAP_BYTES=CACHE_BITMAP_SIZE[0]*CACHE_BITMAP_SIZE[1]*4
CACHE_SAMPLE_POINTS={
    'top_left':(0,0),
    'top_right':(179,0),
    'center':(90,48),
    'bottom_left':(0,95),
    'bottom_right':(179,95),
}
MAX_DISPLAY_HOOK_OBSERVATIONS=8
MAX_POSITIVE_CONTROL_HITS=64
MAX_FRAME_HELPER_HITS=64
MAX_FRAME_CONTEXT_SAMPLES=8
MAX_FRAME_PATH_HITS=64
INDICATOR_DISPLAY_TIMEOUT_SECONDS=30
XE2_SURFACE_SELECTION_COMPARE_POINTS={
    'source_8_secondary_surface_result':0x009814f0,
    'source_10_special_surface_result':0x00981600,
}
XE2_FRAME_PATH_POINTS={
    'frame_helper_return':0x00981444,
    'after_buffer_selection':0x0098144c,
    'display_call_site':0x00981470,
}


class IndicatorPresentationFence:
    """Require a display request first observed after cache readiness, unless the first verified revision already shows it."""
    def __init__(self,last_successful=None):
        self.last_successful=last_successful
        self.revision=None
        self.armed=False
        self.baseline_identity=None
        self.pending_identities=deque(maxlen=8)
        self.examined_identities=deque(maxlen=16)

    def reset(self):
        self.revision=None
        self.armed=False
        self.baseline_identity=None
        self.pending_identities.clear()
        self.examined_identities.clear()

    def _reuses_last_success(self,identity):
        return bool(self.last_successful is not None
            and self.revision!=self.last_successful.revision
            and identity==self.last_successful.request_identity)

    def arm(self,revision,identity,*,pending,presented):
        self.revision=revision
        self.armed=True
        self.baseline_identity=identity
        if self.last_successful is not None:
            # A request in flight or completed at readiness may have composed the previous plate before the bump.
            if identity is not None:
                self.examined_identities.append(identity)
            return False
        reuses_last_success=self._reuses_last_success(identity)
        if reuses_last_success and identity is not None:
            self.examined_identities.append(identity)
        elif pending and identity is not None:
            self.pending_identities.append(identity)
        elif identity is not None:
            self.examined_identities.append(identity)
        return bool(identity is not None and not pending and presented
            and not reuses_last_success)

    def observe_pending(self,identity):
        if (self.armed and identity is not None and not self._reuses_last_success(identity)
                and identity not in self.pending_identities):
            self.pending_identities.append(identity)

    def observe_completed(self,identity,*,presented):
        if not self.armed or identity is None or identity in self.examined_identities:
            return False
        if self._reuses_last_success(identity):
            self.examined_identities.append(identity)
            return False
        follows_ready=(identity in self.pending_identities
            or identity!=self.baseline_identity)
        try:
            self.pending_identities.remove(identity)
        except ValueError:
            pass
        self.examined_identities.append(identity)
        self.baseline_identity=identity
        return bool(follows_ready and presented)


@contextmanager
def _display_hook_observation(camera,*,positive_control=False,frame_helper=False,
                              frame_context=False):
    """Passively record bounded display and optional checked frame context."""
    report={'available':False,'reason':'selected build or native observer is unavailable',
        'hits':0,'omitted':0,'calls':[]}
    symbols=getattr(camera,'symbols',None)
    board=getattr(camera,'board',None)
    probes=getattr(camera,'_probes',None)
    if (not isinstance(symbols,dict) or not isinstance(probes,dict)
            or board is None or not hasattr(board,'_native')):
        yield report
        return

    names=('x70_screen_cache_display','shown_mode','shown_count')
    if any(type(symbols.get(name)) is not int for name in names):
        report['reason']='selected build lacks checked display-hook symbols'
        yield report
        return
    entry,mode_address,count_address=(symbols[name] for name in names)
    positive_entry=None
    if positive_control:
        positive_entry=symbols.get('binding_action_applied')
        if type(positive_entry)is not int:
            report['reason']='selected build lacks the checked binding-action positive control'
            yield report
            return
    frame_entry=None
    if frame_helper:
        frame_entry=symbols.get('x70_screen_cache_frame')
        if type(frame_entry)is not int:
            report['reason']='selected build lacks the checked screen-cache frame helper'
            yield report
            return
    if frame_context:
        catalog=getattr(camera,'catalog',None)
        if getattr(catalog,'firmware_id',None)!='xe2-411':
            report['reason']='checked frame context is only available for xe2-411'
            yield report
            return
        if frame_entry is None:
            report['reason']='checked frame context requires the selected screen-cache frame helper'
            yield report
            return
    if (entry & 1 or not 0 <= entry < 1 << 32
            or any(address & 3 or not 0 <= address <= (1 << 32)-4
                   for address in (mode_address,count_address))
            or (positive_entry is not None
                and (positive_entry & 3 or not 0 <= positive_entry <= (1 << 32)-4
                     or positive_entry==entry))
            or (frame_entry is not None
                and (frame_entry & 3 or not 0 <= frame_entry <= (1 << 32)-4
                     or frame_entry in (entry,positive_entry)))):
        report['reason']='selected display-hook symbols are not aligned 32-bit addresses'
        yield report
        return

    from fujimod.emulator import registers
    from fujimod.emulator.processor import InstructionAction

    original_observer=board.instruction_observer
    if original_observer is not None and not callable(original_observer):
        report['reason']='selected board has an uncallable instruction observer'
        yield report
        return
    if (original_observer is not None
            and original_observer!=getattr(camera,'_breakpoint',None)):
        report['reason']='another observer owns the selected board'
        yield report
        return
    active_points=tuple(getattr(camera,'_paused_probe_points',tuple(probes)))
    if (len(set(active_points))!=len(active_points)
            or any(type(point)is not int for point in active_points)
            or not set(active_points)<=probes.keys()):
        report['reason']='selected board has an unowned instruction-point subset'
        yield report
        return
    if original_observer is None and active_points:
        report['reason']='selected board has instruction points without their observer'
        yield report
        return
    points=sorted(set(active_points)|{entry}
        |({positive_entry} if positive_entry is not None else set())
        |({frame_entry} if frame_entry is not None else set())
        |(set(XE2_FRAME_PATH_POINTS.values()) if frame_context else set())
        |(set(XE2_SURFACE_SELECTION_COMPARE_POINTS.values()) if frame_context else set()))
    attempted=[]
    if positive_entry is not None:
        report['positive_control']=dict(symbol='binding_action_applied',
            address=f'0x{positive_entry:08x}',hits=0,omitted=0)
    if frame_entry is not None:
        report['frame_helper']=dict(symbol='x70_screen_cache_frame',
            address=f'0x{frame_entry:08x}',hits=0,omitted=0)
        if frame_context:
            report['frame_helper'].update(lr_samples=[],lr_samples_omitted=0)
    if frame_context:
        report['surface_selection']={name:dict(address=f'0x{address:08x}',
            hits=0,omitted=0,r0_samples=[],r0_samples_omitted=0)
            for name,address in XE2_SURFACE_SELECTION_COMPARE_POINTS.items()}
        report['stock_path']={name:dict(address=f'0x{address:08x}',hits=0,omitted=0)
            for name,address in XE2_FRAME_PATH_POINTS.items()}
    compare_names={address:name for name,address in XE2_SURFACE_SELECTION_COMPARE_POINTS.items()}
    frame_path_names={address:name for name,address in XE2_FRAME_PATH_POINTS.items()}

    def read(address,size,core):
        payload=bytes(board.read_memory(address,size,cpu_id=core))
        if len(payload)!=size:
            raise ValueError('Short selected-image memory observation')
        return payload

    def word(address,core):
        return int.from_bytes(read(address,4,core),'little')

    def observe(cpu,core,pc):
        if frame_entry is not None and pc==frame_entry:
            frame=report['frame_helper']
            if frame['hits']<MAX_FRAME_HELPER_HITS:
                frame['hits']+=1
            else:
                frame['omitted']+=1
            if frame_context:
                if len(frame['lr_samples'])<MAX_FRAME_CONTEXT_SAMPLES:
                    try:
                        frame['lr_samples'].append(dict(core=core,
                            address=f'0x{cpu.reg_read(registers.LR):08x}'))
                    except Exception as error:
                        frame['lr_samples'].append(dict(core=core,
                            read_error=type(error).__name__))
                else:
                    frame['lr_samples_omitted']+=1
        if frame_context and pc in compare_names:
            sample=report['surface_selection'][compare_names[pc]]
            sample['hits']+=1
            if len(sample['r0_samples'])<MAX_FRAME_CONTEXT_SAMPLES:
                try:
                    sample['r0_samples'].append(dict(core=core,
                        value=cpu.reg_read(registers.R0)))
                except Exception as error:
                    sample['r0_samples'].append(dict(core=core,
                        read_error=type(error).__name__))
            else:
                sample['r0_samples_omitted']+=1
        if frame_context and pc in frame_path_names:
            sample=report['stock_path'][frame_path_names[pc]]
            if sample['hits']<MAX_FRAME_PATH_HITS:
                sample['hits']+=1
            else:
                sample['omitted']+=1
        if positive_entry is not None and pc==positive_entry:
            positive=report['positive_control']
            if positive['hits']<MAX_POSITIVE_CONTROL_HITS:
                positive['hits']+=1
            else:
                positive['omitted']+=1
        if pc==entry:
            report['hits']+=1
            if len(report['calls'])<MAX_DISPLAY_HOOK_OBSERVATIONS:
                sp=cpu.reg_read(registers.SP)
                dimensions=cpu.reg_read(registers.R1)
                try:
                    width,height=struct.unpack('<HH',read(dimensions,4,core))
                    row=dict(core=core,pc=f'0x{pc:08x}',
                        stage=cpu.reg_read(registers.R0),
                        dimensions=dict(address=f'0x{dimensions:08x}',width=width,height=height),
                        buffer=cpu.reg_read(registers.R2),primary=cpu.reg_read(registers.R3),
                        options=word(sp,core),stack_pointer=f'0x{sp:08x}',
                        shown_mode=word(mode_address,core),shown_count=word(count_address,core))
                except Exception as error:
                    row=dict(core=core,pc=f'0x{pc:08x}',available=False,
                        reason='selected-image argument/state read failed: '+type(error).__name__)
                report['calls'].append(row)
            report['omitted']=report['hits']-len(report['calls'])
        if original_observer is not None and pc in active_points:
            result=original_observer(cpu,core,pc)
            if result is not None:
                return result
        return InstructionAction.CONTINUE

    selected_names=names
    if positive_entry is not None:
        selected_names+=('binding_action_applied',)
    if frame_entry is not None:
        selected_names+=('x70_screen_cache_frame',)
    report.update(available=True,reason=None,entry=f'0x{entry:08x}',
        symbols={name:f'0x{symbols[name]:08x}' for name in selected_names})
    if frame_context:
        report['symbols']['surface_selection_compares']={
            name:f'0x{address:08x}' for name,address in XE2_SURFACE_SELECTION_COMPARE_POINTS.items()}
        report['symbols']['stock_path_points']={
            name:f'0x{address:08x}' for name,address in XE2_FRAME_PATH_POINTS.items()}
    try:
        for core in (0,1):
            attempted.append(core)
            board._native.instruction_points(core,points)
        board.instruction_observer=observe
        yield report
    finally:
        board.instruction_observer=original_observer
        restore_errors=[]
        for core in attempted:
            try:
                board._native.instruction_points(core,sorted(active_points))
            except Exception as error:
                restore_errors.append(error)
        # pause_menu_probes owns this subset; leave it untouched even when
        # installing or restoring one processor's points fails.
        if restore_errors:
            raise RuntimeError('Could not restore the selected instruction-point subset') from restore_errors[0]


def value_plate_visible(camera):
    """Observe the declared plate and white value ink in the composed LCD image."""
    memory=camera.osd_memory
    instance=memory.lcd_instance()
    buffer=None if instance is None else memory.read_buffer(instance)
    if buffer is None or not buffer.selected:
        return False
    image=Image.open(BytesIO(camera.capture().png())).convert('RGBA')
    assert image.size==(720,480),('Unsupported native value-plate geometry',image.size)
    pixels=image.crop((270,120,450,216)).get_flattened_data()
    white=sum(min(pixel[:3])>=200 and pixel[3]>=200 for pixel in pixels)
    backing=sum(pixel[3]>=100 for pixel in pixels)
    return white>=12 and backing>=180*96*.95


def _front_bitmap_diagnostic(read,fields):
    """Summarize the selected 180x96 straight-alpha cache bitmap without saving it."""
    front=fields[8]
    width,height=fields[2:4]
    size=width*height*4
    if front not in (0,1):
        return dict(available=False,reason='front bank is outside the two-bank cache')
    if (width,height)!=CACHE_BITMAP_SIZE:
        return dict(available=False,reason='cache dimensions differ from the checked indicator plate')
    if size!=CACHE_BITMAP_BYTES or size>128*1024:
        return dict(available=False,reason='cache bitmap exceeds the bounded diagnostic read')
    if not fields[1] or fields[12]!=1:
        return dict(available=False,reason='front cache is not valid and ready')
    allocation=fields[6+front]
    capacity=fields[4+front]
    if not allocation or capacity<size:
        return dict(available=False,reason='selected allocation is absent or smaller than the bitmap')
    address=allocation&0x3fffffff
    if not address or address+size>0x40000000:
        return dict(available=False,reason='selected allocation is outside the readable address range')
    try:
        bitmap=read(address,size)
    except Exception as error:
        return dict(available=False,address=f'0x{address:08x}',
                    reason='front bitmap read failed: '+type(error).__name__)
    if len(bitmap)!=size:
        return dict(available=False,address=f'0x{address:08x}',
                    reason='front bitmap read returned an incomplete range')

    alpha_counts={'zero':0,'1_95':0,'96_160':0,'161_254':0,'255':0}
    half_black=opaque_white=colored=0
    for offset in range(0,size,4):
        alpha=bitmap[offset]
        channels=bitmap[offset+1:offset+4]
        if alpha==0:alpha_counts['zero']+=1
        elif alpha<=95:alpha_counts['1_95']+=1
        elif alpha<=160:alpha_counts['96_160']+=1
        elif alpha<255:alpha_counts['161_254']+=1
        else:alpha_counts['255']+=1
        if alpha and any(channels):colored+=1
        if 120<=alpha<=136 and channels==b'\x00\x00\x00':half_black+=1
        if alpha>=250 and all(channel>=250 for channel in channels):opaque_white+=1

    samples={}
    for name,(x,y) in CACHE_SAMPLE_POINTS.items():
        offset=(y*width+x)*4
        pixel=bitmap[offset:offset+4]
        samples[name]=dict(x=x,y=y,abgr_bytes=pixel.hex(),alpha=pixel[0])
    return dict(available=True,address=f'0x{address:08x}',bytes=size,
        pixel_layout='ABGR bytes; byte 0 is straight alpha',
        alpha_counts=alpha_counts,half_alpha_black_pixels=half_black,
        opaque_white_pixels=opaque_white,nontransparent_colored_pixels=colored,
        samples=samples)


def value_ink(image):
    """Normalize white glyph coverage over Focalized UI's half-black plate, which has no cached bitmap.

    Its moving color bars are constant vertically. The scanline just above
    the plate supplies each column's background; recover foreground coverage
    before thresholding so antialiased edges do not depend on the bar color.
    """
    ink=[]
    for y in range(120,216):
        for x in range(270,450):
            background=image.getpixel((x,118))
            channel=min(range(3),key=background.__getitem__)
            backing=background[channel]*.5
            ink.append(image.getpixel((x,y))[channel]>backing+.8*(255-backing))
    return bytes(ink)


def indicator_runtime(camera):
    """Record the checked overlay registration and retained-cache state."""
    symbols=camera.symbols
    read=lambda address,size:bytes(camera.board.read_memory(address,size,0))

    overlays_address=symbols['screen_overlays']
    overlays=struct.unpack('<4I',read(overlays_address,16))
    draw_address=symbols['bindings_indicator_draw']
    registered_slots=[index for index,pointer in enumerate(overlays)
                      if (pointer&~1)==(draw_address&~1)]
    first_empty=next((index for index,pointer in enumerate(overlays) if not pointer),len(overlays))

    cache_address=symbols['indicator_cache']
    # The checked cache header through raster coordinates is 17 words; the
    # object array follows at byte 68 with 12-byte entries.
    fields=struct.unpack('<17I',read(cache_address,68))
    count=fields[11]
    objects=[]
    if count<=128:
        raw=read(cache_address+68,count*12)
        for index in range(count):
            pointer,kind,group=struct.unpack_from('<3I',raw,index*12)
            objects.append(dict(index=index,address=f'0x{pointer:08x}',kind=kind,group=group))

    return dict(
        overlay_registration=dict(address=f'0x{overlays_address:08x}',
            slots=[f'0x{pointer:08x}' for pointer in overlays],
            indicator_draw=f'0x{draw_address:08x}',registered_slots=registered_slots,
            active_registered_slots=[index for index in registered_slots if index<first_empty]),
        indicator_revision=camera.word(symbols['indicator_revision']),
        screen_cache_mode=camera.word(symbols['x70_screen_cache_mode']),
        cache=dict(address=f'0x{cache_address:08x}',revision=fields[0],valid=fields[1],
            width=fields[2],height=fields[3],capacity=fields[4:6],
            allocation=[f'0x{pointer:08x}' for pointer in fields[6:8]],front=fields[8],
            x=fields[9],y=fields[10],count=count,ready=fields[12],renders=fields[13],
            error=fields[14],raster_x=fields[15],raster_y=fields[16],
            objects=objects,objects_truncated=count>128,
            plate_group_present=any(item['group']==19 for item in objects),
            bitmap=_front_bitmap_diagnostic(read,fields)))


def _ready_indicator_revision(camera):
    """Return the current indicator revision only after its cache is raster-ready."""
    revision=camera.word('indicator_revision')
    address=camera.symbols['indicator_cache']
    header=bytes(camera.board.read_memory(address,68,cpu_id=0))
    if len(header)!=68:
        raise RuntimeError('Short native indicator-cache header read')
    fields=struct.unpack('<17I',header)
    if (fields[0]!=revision or fields[1]!=1 or fields[12]!=1 or fields[14]!=0
            or (fields[2],fields[3])!=CACHE_BITMAP_SIZE or fields[8] not in (0,1)
            or not fields[6+fields[8]]
            or fields[4+fields[8]]<CACHE_BITMAP_BYTES):
        return None
    return revision


def _finished_frame_identity(finished):
    sample=finished.wait
    if sample is None or sample.wait is None:
        return None
    return tuple(sample.wait.identity)


def _completed_capture_request_identity(frame_memory):
    """Return the completed VGLIB request identity attached to a captured frame."""
    sample=frame_memory.get('wait_after') if isinstance(frame_memory,dict) else None
    if not isinstance(sample,dict):
        return None

    def number(value):
        if type(value)is int:
            return value
        if isinstance(value,str):
            try:
                return int(value,0)
            except ValueError:
                return None
        return None

    address=number(sample.get('address'))
    task=number(sample.get('task'))
    owner=number(sample.get('owner'))
    pattern=number(sample.get('pattern'))
    mode=number(sample.get('mode'))
    result=number(sample.get('result'))
    released=number(sample.get('released'))
    sequence=number(sample.get('request_sequence'))
    if (None in (address,task,owner,pattern,mode,result,released,sequence)
            or result!=0 or pattern!=0xfefe or released&pattern!=pattern):
        return None
    return address,task,owner,pattern,mode,sequence


def _completed_stock_frame(finished):
    sample=finished.wait
    return bool(sample is not None and sample.wait is not None and not sample.waiting
        and sample.ui_idle and sample.wait.completed and sample.buffer is not None
        and sample.buffer.selected
        and (finished.last_observation or {}).get('reason')==
            'A completed stock display wait produced a stable selected OSD frame.')


def _indicator_scanout_candidate(camera,finished):
    """Return a verified stock frame whose selected OSD bytes reached scanout."""
    if not _completed_stock_frame(finished):
        return None
    from tools.walkthroughs.display import selected_memory_frame
    frame=selected_memory_frame(camera,finished)
    if (frame is None or frame['frame_memory'].get('completion')!='stock-display-wait'):
        return None
    identity=_finished_frame_identity(finished)
    return None if identity is None else (identity,frame)


def _indicator_plate_image(png):
    image=Image.open(BytesIO(png)).convert('RGB')
    assert image.size==(720,480),('Unsupported native value-plate geometry',image.size)
    return image


def _indicator_plate_counts(image):
    plate=image.crop((270,120,450,216))
    light=sum(min(pixel)>=200 for pixel in plate.getdata())
    # The half-black plate is 50% transparent. Compare its pixels with the
    # unchanged color-bar scanline immediately above it.
    darkened=sum(max(image.getpixel((x,122)))<=max(image.getpixel((x,118)))*.6
                 for x in range(270,450))
    return light,darkened


def _indicator_plate_passes(png):
    light,darkened=_indicator_plate_counts(_indicator_plate_image(png))
    return light>=12 and darkened>=160


def _matches_indicator_bitmap(png,bitmap):
    """Check the current cache's opaque white ink and half-black backing."""
    if len(bitmap)!=CACHE_BITMAP_BYTES:
        raise ValueError('Indicator bitmap differs from its checked dimensions')
    pixels=_indicator_plate_image(png).crop((270,120,450,216)).get_flattened_data()
    white=black=0
    for index,pixel in enumerate(pixels):
        alpha,blue,green,red=bitmap[index*4:index*4+4]
        if min(alpha,blue,green,red)>=250:
            white+=1
            if min(pixel)<230:return False
        elif alpha==128 and blue==green==red==0:
            black+=1
            if max(pixel)>145:return False
    return white>=12 and black>=160


def _indicator_bitmap(camera,runtime):
    """The selected cache bitmap `runtime` describes, or None while it is not available."""
    cache=runtime['cache']['bitmap']
    if not cache['available']:return None
    return bytes(camera.board.read_memory(int(cache['address'],0),cache['bytes'],cpu_id=0))


def _indicator_cache_matches(camera,png):
    bitmap=_indicator_bitmap(camera,indicator_runtime(camera))
    return bitmap is not None and _matches_indicator_bitmap(png,bitmap)


def wait_for_indicator_presentation(camera):
    """Wait for a ready indicator revision and a completed scanout that shows it.

    A completed frame already in the session is usable for the first captured
    revision when its actual scanout passes the existing plate criteria. Later
    revisions require a display request first observed after readiness. A request
    in flight or completed at readiness may have composed the previous plate, so it
    is never accepted.
    """
    from tools.walkthroughs.display import memory_frame_tracker

    finished=memory_frame_tracker(camera)
    last_successful=getattr(camera,'_binding_indicator_last_presentation',None)
    if not isinstance(last_successful,IndicatorPresentationState):
        last_successful=None
    fence=IndicatorPresentationFence(last_successful)
    def ready():
        revision=_ready_indicator_revision(camera)
        if revision is None:
            fence.reset()
            return None

        sample=finished.wait
        identity=_finished_frame_identity(finished)
        pending=bool(sample is not None and sample.waiting)
        if not fence.armed or fence.revision!=revision:
            complete=_completed_stock_frame(finished)
            candidate=_indicator_scanout_candidate(camera,finished) if complete else None
            presented=(candidate is not None and _indicator_plate_passes(candidate[1]['png'])
                and _indicator_cache_matches(camera,candidate[1]['png']))
            still_in_flight=pending or (identity is not None and not complete)
            if fence.arm(revision,identity,pending=still_in_flight,presented=presented):
                return IndicatorPresentation(revision,identity,candidate[1])
            return None

        if pending:
            fence.observe_pending(identity)
            return None
        if not _completed_stock_frame(finished):
            fence.observe_pending(identity)
            return None
        if identity is None:
            return None
        if identity in fence.examined_identities:
            return None
        candidate=_indicator_scanout_candidate(camera,finished)
        if candidate is None:
            fence.observe_completed(identity,presented=False)
            return None
        identity,frame=candidate
        presented=(_indicator_plate_passes(frame['png'])
            and _indicator_cache_matches(camera,frame['png']))
        return (IndicatorPresentation(revision,identity,frame)
            if fence.observe_completed(identity,presented=presented) else None)

    return camera.wait_until(ready,'native indicator presentation',
        seconds=INDICATOR_DISPLAY_TIMEOUT_SECONDS,instruction_limit=camera.render_budget)


def _checked_indicator_key(camera,action):
    assert camera.word('bindings_indicator_shown'),'Native value indicator expired or was not presented'
    item=camera.inventory.items[camera.symbols['qfn_stock_'+action['id']]]
    assert camera.word('bindings_indicator_setting')==camera.setting_id(item),('A different registered setting was indicated',action['id'])
    key=camera.word('bindings_indicator_key')
    assert 0<=key<len(action['values']),('Indicator key outside selected registered choice contract',key)
    return key


def published_value(camera):
    """What identifies the value last shown for a control: it changes once a turn's new value
    is published, by stock's plate (its revision) or by Focalized UI's (what it announced)."""
    names=('indicator_revision','Focalized_observedSettingChange','Focalized_observedSettingChangeKey')
    return tuple(camera.word(name)for name in names if name in camera.symbols)


def _focal_announced_key(camera,action):
    """The option Focalized UI announces for `action`, or None while stock's plate has the display.

    Focalized UI draws the plate itself wherever it draws the shooting display
    (focalized-ui/setting_change.c), so lib/bindings never shows its own there."""
    if 'Focalized_observedSettingChange' not in camera.symbols or camera.word('bindings_indicator_shown'):
        return None
    settings={action['setting'],*(value['list_setting']for value in action['values']if value.get('list_setting'))}
    setting,native=camera.word('Focalized_observedSettingChange'),camera.word('Focalized_observedSettingChangeKey')
    assert setting in settings,('A different setting was announced',action['id'],setting)
    keys=[value['key']for value in action['values']]
    assert native in keys,('Announced value outside selected registered choice contract',native)
    return keys.index(native)


def _focal_indicator(camera,action,key):
    """Focalized UI's announced value and its plate, which it draws where stock's goes."""
    image=_indicator_plate_image(camera.capture().png())
    light,darkened=_indicator_plate_counts(image)
    assert light>=12 and darkened>=160,('Focal value plate lacks white value ink or its half-black backing',light,darkened)
    shown=_focal_announced_key(camera,action)
    assert shown==key,('Announced value changed during capture',action['id'],key,shown)
    capture=camera.guide.report['captures'][-1]
    camera.guide.report.setdefault('binding_indicators',[]).append(dict(action=action['id'],key=key,owner='focalized-ui',
        capture=dict(index=len(camera.guide.report['captures'])-1,instructions=capture['instructions'],
            virtual_ticks=capture['virtual_ticks'])))
    return Indication(key,value_ink(image))


def indicator(camera,action,*,display_hook=None):
    """Assert both the selected native value and its actual visible value plate."""
    announced=_focal_announced_key(camera,action)
    if announced is not None:
        return _focal_indicator(camera,action,announced)
    key=_checked_indicator_key(camera,action)
    presentation=wait_for_indicator_presentation(camera)
    if not isinstance(presentation,IndicatorPresentation):
        raise RuntimeError('Native indicator presentation wait returned no checked frame identity.')
    presented_key=_checked_indicator_key(camera,action)
    assert presented_key==key,('Native indicator value changed while waiting for presentation',action['id'],key,presented_key)
    if display_hook is None:
        with _display_hook_observation(camera) as observed_display_hook:
            frame=camera.capture()
    else:
        frame=camera.capture()
        observed_display_hook=display_hook
    captured_key=_checked_indicator_key(camera,action)
    assert captured_key==key,('Native indicator value changed during capture',action['id'],key,captured_key)
    capture_index=len(camera.guide.report['captures'])-1
    capture=camera.guide.report['captures'][capture_index]
    runtime=indicator_runtime(camera)
    captured_revision=(runtime['indicator_revision'],runtime['cache']['revision'])
    expected_revision=presentation.revision
    assert captured_revision==(expected_revision,expected_revision),(
        'Native indicator cache revision changed during capture',
        expected_revision,captured_revision)
    active_address=camera.symbols['menu_cursor']+camera.inventory.menu['cursor_active']
    menu_active=camera.word(active_address)
    frame_memory=capture['frame_memory']
    observation=dict(action=action['id'],key=key,
        runtime=runtime,
        display_hook=observed_display_hook,
        menu_active=dict(address=f'0x{active_address:08x}',value=menu_active),
        capture=dict(index=capture_index,instructions=capture['instructions'],
            virtual_ticks=capture['virtual_ticks']))
    camera.guide.report.setdefault('binding_indicators',[]).append(observation)
    png=frame.png()
    light,darkened=_indicator_plate_counts(_indicator_plate_image(png))
    assert light>=12 and darkened>=160,('Native value plate lacks white value ink or its half-black backing',light,darkened)
    # The cached plate is the value's ink: unlike the capture, it holds no live view.
    ink=_indicator_bitmap(camera,runtime)
    assert ink is not None and _matches_indicator_bitmap(png,ink),(
        'Captured value plate does not show the cached value',runtime['cache']['bitmap'])
    captured_identity=_completed_capture_request_identity(frame_memory)
    assert captured_identity is not None,(
        'Captured indicator frame lacks a completed stock request identity',frame_memory)
    camera._binding_indicator_last_presentation=IndicatorPresentationState(
        presentation.revision,captured_identity)
    return Indication(key,ink)


def indicator_after_action(camera,action,perform_input,wait_for_action,*,observe_display=False):
    """Perform one native action, wait for its checked result, then verify its indicator.

    The optional outer observation lets a narrowly selected guide cover display
    calls made during the physical input and its completion wait, as well as the
    indicator screenshot itself.
    """
    if observe_display:
        with _display_hook_observation(camera,positive_control=True,frame_helper=True,
                frame_context=getattr(getattr(camera,'catalog',None),'firmware_id',None)=='xe2-411') as display_hook:
            perform_input()
            wait_for_action()
            return indicator(camera,action,display_hook=display_hook)
    perform_input()
    wait_for_action()
    return indicator(camera,action)
