"""Native live AE selection and the first physical S1 transition."""
from contextlib import contextmanager
from hashlib import sha256
import math
import struct

from fujimod.walkthroughs import walkthrough
from .photometry import choose, ready, LABELS, photometry_value


def bright_scene(camera,white_luminance=500.):
    image=bytes(value for y in range(48) for x in range(64) for value in
        ((255,255,255) if x<16 and y<10 else (30,30,30)))
    declaration=camera.set_scene_rgb(64,48,image,white_luminance=white_luminance)
    camera._scene_input=dict(scene='highlight-preview-window',rgb_sha256=sha256(image).hexdigest(),
                             white_luminance=white_luminance)
    fixtures=camera.fixtures if camera.guide is None else camera.guide.report['fixtures']
    fixtures.append(dict(description='Declared dark room and bright window',
                         input=camera._scene_input,declaration=declaration))


def exposure(camera):
    from emulator.film_stage import registers_from_shadow, SHADOW, SHADOW_BYTES
    from tools.x70_raw_pd_capture import decode_exposure
    board=camera.board
    frame=board.live_preview_state()
    physical=frame['physical_exposure']
    registers=registers_from_shadow(bytes(board.read_memory(SHADOW,SHADOW_BYTES,0)))
    digital=(registers[0x12c]&0x7fff) or 1024
    sensor=physical['exposure']
    light=sensor['seconds']*sensor['analog_gain']/physical['aperture_squared']
    summary=bytes(board.read_memory(0x15c028c,0x30,0))
    request=bytes(board.read_memory(0x15c0400,0x2c,0))
    pointer=camera.word(0xc62dd0)&0x3fffffff
    iso=struct.unpack('<h',board.read_memory(pointer+0x154,2,0))[0]
    program=decode_exposure(summary,request,iso)
    program_light=2**((program['sv_centi']-program['av_centi']-program['tv_centi'])/100)
    return dict(instructions=board.instructions,ticks=board.virtual_ticks,
        frame=frame['frames'],photometry=photometry_value(camera),sensor=physical,digital_gain_q10=digital,
        exposure_mode=camera.word(camera.symbols['ui_input_settings']),program=program,
        program_light=program_light,sensor_light=light,preview_light=light*digital/1024,
        publication_sha256=sha256(summary).hexdigest())


def metering_addresses(camera):
    """Locate core 1's history fields in this build's linked calculation object."""
    from elftools.elf.elffile import ELFFile
    with (camera.inventory.build / 'mods.elf').open('rb') as stream:
        table = ELFFile(stream).get_section_by_name('.symtab')
        symbols = {s.name: s['st_value'] for s in table.iter_symbols()
                   if s.name in ('calculation', 'raw_valid', 'selected_modes')}
    for field in ('live_mode', 'live_grid'):
        symbols[field] = symbols['calculation'] + camera.member_offset('metering_calculation', field)
    return symbols


@contextmanager
def program_trace(camera, rows):
    """Observe the stock consumer and copy, without changing execution inputs."""
    from fujimod.emulator.registers import R0
    board=camera.board
    symbols = metering_addresses(camera)
    def observe(cpu,core,address):
        if address==0x12a7148:
            cursor,count=board.read_memory(0x15145a0+0x133c,2,core)
            valid=board.read_memory(symbols['raw_valid'],64,core)
            tags=board.read_memory(symbols['selected_modes'],64,core)
            mode=int.from_bytes(board.read_memory(symbols['live_mode'],4,core),'little')
            rows.append(dict(kind='program_history',reference_cEV=struct.unpack('<h',
                struct.pack('<H',cpu.reg_read(R0)&0xffff))[0],instructions=board.instructions,
                ticks=board.virtual_ticks,mode=mode,
                derive_level=int.from_bytes(board.read_memory(0x1514e48+0x88,4,core),'little'),
                cursor=cursor,count=count,valid=[valid[(cursor-i)&63] for i in range(count)],
                tags=[tags[(cursor-i)&63] for i in range(count)]))
        else:
            report=bytes(board.read_memory(0x15ca5e0,0x2a8,core))
            program=bytes(board.read_memory(0x1515fe4,0x154,core))
            rows.append(dict(kind='report_limits',instructions=board.instructions,
                report_sha256=sha256(report).hexdigest(),program_sha256=sha256(program).hexdigest(),
                report_offset_cEV=struct.unpack_from('<h',report,0x1a)[0],
                program_offset_cEV=struct.unpack_from('<h',program,0x11a)[0]))
    with camera.pause_menu_probes():
        board.instruction_observer=observe
        for core in (0,1):board.native.instruction_points(core,[0x12a7148,0x12b1c8c])
        try:yield
        finally:
            for core in (0,1):board.native.instruction_points(core,[])
            board.instruction_observer=None


def measure(camera,seconds=2,strict_frames=True):
    rows=[];frames=[]
    start=camera.board.virtual_ticks
    target=start+round(seconds*12_000_000)
    with program_trace(camera,rows):
        while camera.board.virtual_ticks<target:
            # Inspect at 120 Hz, above the declared sensor's maximum 60 Hz.
            # ClockedFrames' external clock is dormant with a physical sensor;
            # neither its next edge nor a host snapshot schedules execution.
            edge=min(target,camera.board.virtual_ticks+100_000)
            camera.wait_until(lambda:camera.board.virtual_ticks>=edge,'live sensor frame sampling',
                seconds=2,until_tick=edge,track_frames=False)
            sample=exposure(camera)
            if not frames or sample['frame']!=frames[-1]['frame']:
                if frames and strict_frames:
                    assert sample['frame']==frames[-1]['frame']+1, 'Skipped a live sensor frame'
                frames.append(sample)
    assert any(row['kind']=='program_history' for row in rows), 'No live program consumer ran'
    stable=[row for row in frames if row['ticks']>=start+round(seconds/2*12_000_000)]
    def span(key):
        values=[row[key] for row in stable]
        return math.log2(max(values)/min(values))
    # Retain actual bytes for a failed cross-build comparison, outside JSON.
    directory=camera.guide.output/'ae-reports';directory.mkdir(exist_ok=True)
    report_file=directory/f'{photometry_value(camera)}-{start}.bin'
    report_file.write_bytes(bytes(camera.board.read_memory(0x15ca5e0,0x2a8,0)))
    components={key:max(row['program'][key] for row in stable)-min(row['program'][key] for row in stable)
        for key in ('av_centi','tv_centi','sv_centi')}
    print(f'Live mode {photometry_value(camera)}: {len(frames)} frames, '
        f'program span {span("program_light"):.4f} EV, '
        f'sensor span {span("sensor_light"):.4f} EV, preview span {span("preview_light"):.4f} EV',flush=True)
    return dict(exposure=exposure(camera),program=rows,frames=frames,
        report_file=str(report_file.relative_to(camera.guide.output)),
        program_span_ev=span('program_light'),program_component_spans_cEV=components,
        sensor_span_ev=span('sensor_light'),preview_span_ev=span('preview_light'))


def program_reference(state):
    return next(row['reference_cEV'] for row in reversed(state['program'])
                if row['kind']=='program_history')


@walkthrough('HIGHLIGHT live exposure before half-press',start_from=ready,feature='highlight_metering')
def preview(camera,guide):
    if camera._scene_input.get('scene')!='highlight-preview-window':bright_scene(camera)
    from fujimod.walkthroughs import ref
    from tools.walkthroughs.navigation import select_value
    with guide.action():
        camera.set_control_position('shutter_speed_dial','A',
            lambda:camera.word(camera.symbols['ui_input_settings']) in (0x21,0x23))
        camera.set_control_position('aperture_ring','A',
            lambda:camera.word(camera.symbols['ui_input_settings'])==0x21)
        camera.open_menu_item(ref(menu=1,key=0))
        select_value(camera,8)  # Native ISO 200, instead of AUTO ISO.
        camera.press('menu')
        camera.return_to_shooting()
    assert camera.word(camera.symbols['ui_input_settings'])==0x21, 'Program AE required'
    states={}
    # No S1, including menu exits, until both live modes have been measured.
    for value in (0,1,2,3):
        choose(camera,guide,value)
        states[LABELS[value]]=measure(camera,seconds=12 if value in (1,3) else 2)
        with guide.step(f'{LABELS[value]} in live view'):
            assert photometry_value(camera)==value
    guide.report['live_preview']=states
    assert not any(row.get('name')=='shutter_button' for row in guide.report['inputs'])
    multi=states['MULTI']['exposure']['preview_light']
    highlight=states['HIGHLIGHT']['exposure']['preview_light']
    delta=math.log2(multi/highlight)
    guide.report['highlight_live_delta_ev']=delta
    assert program_reference(states['HIGHLIGHT'])!=program_reference(states['MULTI'])
    # Hold the actual physical contact until the stock S1 work has completed.
    with guide.action(),camera._input():
        camera.set_input('shutter_button','stage',stage='half_press',edge=True)
        try:
            half=measure(camera,strict_frames=False)
            guide.report['highlight_s1']=half
            jump=math.log2(half['exposure']['preview_light']/highlight)
            guide.report['highlight_s1_jump_ev']=jump
        finally:
            camera.set_input('shutter_button','released',edge=False)
    with guide.step('HIGHLIGHT after half-press'):
        assert photometry_value(camera)==3
    assert delta>0.5, f'HIGHLIGHT live exposure differs from MULTI by only {delta:.4f} EV'
    assert abs(jump)<1/6, f'HIGHLIGHT jumps {jump:.4f} EV at S1'
    assert abs(program_reference(states['HIGHLIGHT'])-program_reference(half))<=100/6
    program_jump=math.log2(half['exposure']['program_light']/states['HIGHLIGHT']['exposure']['program_light'])
    guide.report['highlight_s1_program_jump_ev']=program_jump
    assert abs(program_jump)<1/6, f'HIGHLIGHT program jumps {program_jump:.4f} EV at S1'
    for mode in ('SPOT','HIGHLIGHT'):
        assert max(states[mode]['program_component_spans_cEV'].values())<=100/6, f'{mode} aperture/shutter/gain oscillates'
        for key in ('program_span_ev','sensor_span_ev','preview_span_ev'):
            assert states[mode][key]<1/6, f'{mode} fails to settle: {key}={states[mode][key]:.4f} EV'
    history=[row for row in states['HIGHLIGHT']['program'] if row['kind']=='program_history']
    assert all(row['mode']==0x100 and row['derive_level']==1 for row in history), 'HIGHLIGHT changed AE paths'




# Bright strips, in scene columns of 64: along the left edge, outside a 1:1
# crop and the 50mm teleconverter's window (columns 14-50); and inside that
# window, but outside a second 50mm crop of it (columns 22-42).
STRIPS={'edge':(0,8),'inner':(16,20)}


def edge_scene(camera,strip='edge',white_luminance=500.):
    """A room with a gray checkerboard in the middle and a bright strip (STRIPS),
    or none."""
    def pixel(x,y):
        if strip and STRIPS[strip][0]<=x<STRIPS[strip][1]:return (255,255,255)
        if 24<=x<40 and 16<=y<32 and (x//4+y//4)%2:return (140,140,140)
        return (70,70,70)
    image=bytes(value for y in range(48) for x in range(64) for value in pixel(x,y))
    declaration=camera.set_scene_rgb(64,48,image,white_luminance=white_luminance)
    camera._scene_input=dict(scene=f'metering-crop-{strip or "plain"}',
                             rgb_sha256=sha256(image).hexdigest(),white_luminance=white_luminance)
    fixtures=camera.fixtures if camera.guide is None else camera.guide.report['fixtures']
    fixtures.append(dict(description=f'Declared room with the {strip} bright strip' if strip else
                         'Declared room without a bright strip',
                         input=camera._scene_input,declaration=declaration))

def _program_iso200(camera,guide):
    from fujimod.walkthroughs import ref
    from tools.walkthroughs.navigation import select_value
    with guide.action():
        camera.set_control_position('shutter_speed_dial','A',
            lambda:camera.word(camera.symbols['ui_input_settings']) in (0x21,0x23))
        camera.set_control_position('aperture_ring','A',
            lambda:camera.word(camera.symbols['ui_input_settings'])==0x21)
        camera.open_menu_item(ref(menu=1,key=0))
        select_value(camera,8)  # Native ISO 200, instead of AUTO ISO.
        camera.press('menu')
        camera.return_to_shooting()


# Settling time per mode: HIGHLIGHT averages a longer history.
SETTLE={0:2,2:2,3:6}


def _aspect(camera,guide,label):
    from tools.walkthroughs.framing.outcomes import ASPECTS, apply_menu_choice
    index=next(index for index,aspect in enumerate(ASPECTS) if aspect.label==label)
    camera.return_to_shooting()
    apply_menu_choice(camera,guide,'shape_aspect_item',index,label)
    camera.return_to_shooting()


def _teleconverter(camera,guide,zoom,label):
    from fujimod.walkthroughs import ref
    from tools.walkthroughs.framing.outcomes import select_choice
    row=ref(menu='ui_shooting_menu_node',key=0x6b)
    camera.return_to_shooting()
    with guide.step(t'Choose {row.path()}'):
        camera.select_menu_item(row)
    camera.open_menu_item(row)
    with guide.step(f'Choose {label}'):
        select_choice(camera,zoom)
    camera.press('menu')
    camera.return_to_shooting()
    # FINE+RAW keeps every PHOTOMETRY choice; RAW Teleconverter keeps the zoom with RAW.
    assert camera.word(camera.symbols['ui_input_settings']+0x688)==zoom


def _framed(value,name,title):
    """Inside a 1:1 crop, a bright strip outside it barely moves exposure: the
    same as the scene without the strip, within 0.25 EV. Unframed, the strip
    darkens AVERAGE and HIGHLIGHT by over 0.5 EV (MULTI clamps it already)."""
    @walkthrough(title,start_from=ready,feature='highlight_metering')
    def guide_function(camera,guide):
        _program_iso200(camera,guide)
        choose(camera,guide,value)
        light={}
        if value!=0:
            edge_scene(camera)
            light['whole']=measure(camera,seconds=SETTLE[value])['exposure']['preview_light']
        _aspect(camera,guide,'1:1')
        for strip in ('edge',None):
            edge_scene(camera,strip)
            light[strip]=measure(camera,seconds=SETTLE[value])['exposure']['preview_light']
        if value!=0:
            gain=math.log2(light['edge']/light['whole'])
            guide.report[f'{name}_frame_gain_ev']=gain
            print(f'{LABELS[value]}: framing gains {gain:.3f} EV',flush=True)
            assert gain>0.5, f'{LABELS[value]}: the strip did not darken the unframed exposure ({gain:.3f} EV)'
        moved=math.log2(light[None]/light['edge'])
        guide.report[f'{name}_strip_ev']=moved
        print(f'{LABELS[value]}: the strip outside the frame moves exposure {moved:.3f} EV',flush=True)
        assert abs(moved)<0.25, f'{LABELS[value]} meters the strip outside the frame ({moved:.3f} EV)'
    guide_function.walkthrough_factory=True
    return guide_function


def _zoomed(value,name,title):
    """Stock places the grid on the 50mm teleconverter's window: a bright strip
    inside the window darkens exposure by over 0.5 EV (the window is not
    cropped again), and one outside it moves exposure by under 0.25 EV."""
    @walkthrough(title,start_from=ready,feature='highlight_metering')
    def guide_function(camera,guide):
        _program_iso200(camera,guide)
        choose(camera,guide,value)
        _teleconverter(camera,guide,2,'50mm')
        light={}
        for strip in ('inner','edge',None):
            edge_scene(camera,strip)
            light[strip]=measure(camera,seconds=SETTLE[value])['exposure']['preview_light']
        inner=math.log2(light[None]/light['inner'])
        edge=math.log2(light[None]/light['edge'])
        guide.report[f'{name}_strip_ev']=dict(inner=inner,edge=edge)
        print(f'{LABELS[value]} at 50mm: inner strip {inner:.3f} EV, edge strip {edge:.3f} EV',flush=True)
        if value!=0:
            assert inner>0.5, f'{LABELS[value]} at 50mm ignores light inside the picture ({inner:.3f} EV)'
        assert abs(edge)<0.25, f'{LABELS[value]} at 50mm meters light outside the picture ({edge:.3f} EV)'
    guide_function.walkthrough_factory=True
    return guide_function


for _value in (0,2,3):
    _name=LABELS[_value].lower()
    globals()[f'crop_{_name}']=_framed(_value,f'crop_{_name}',f'{LABELS[_value]} follows the 1:1 crop')
    globals()[f'teleconverter_{_name}']=_zoomed(_value,f'teleconverter_{_name}',
        f'{LABELS[_value]} meters the 50mm teleconverter window once')
