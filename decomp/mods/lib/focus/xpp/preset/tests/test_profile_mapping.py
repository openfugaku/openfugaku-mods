"""Native coordinate-profile remapping, not physical distance calibration."""
import csv
import hashlib
import json
import os
from pathlib import Path
import shlex
import struct
import subprocess

import pytest

from tools import firmware_registry as registry
from tools.sd_boot import xpp_mods
from decomp.tools import build_cpu, build_toolchain
from tools import stock_facts

LIBRARY = registry.ROOT/'decomp/mods/lib/hyperfocal'
DISTANCE_LIBRARY = LIBRARY.parent/'hyperfocal-distance'
DISTANCE_SOURCE = DISTANCE_LIBRARY/'hyperfocal_distance.c'
SCALE = registry.ROOT/'decomp/mods/lib/focus/camera/preset-scale'

# Deliberately synthetic nonuniform profile offsets in native tenths.
OFFSETS = (100,200,300,450,600,800,1000)


@pytest.fixture(scope='module')
def reference_search(tmp_path_factory):
    from elftools.elf.elffile import ELFFile
    profile = build_cpu.PROFILES['xprocessor-pro-mods']
    toolchain = build_toolchain.resolve(profile.toolchain,registry.ROOT,
                                        build_toolchain.native_root(registry.ROOT))
    if not toolchain.cc.is_file(): return None
    build_toolchain.verify_host_tools(profile.toolchain,registry.ROOT,toolchain.root)
    root = tmp_path_factory.mktemp('native-reference-search')
    source = Path(__file__).resolve().parents[1]/'reference.c'
    rows = {r['name']:r for r in csv.DictReader(
        stock_facts.ledger_file('xt20-211', 'symbols.tsv').open(),delimiter='\t')}
    bindings = {name:int(rows[name]['address'],16) for name in (
        'lens_reference_offset','lens_mapping_profile_count','lens_map_profile_position',
        'lens_correct_reference_context','lens_correct_focus_direction','lens_build_focus_range',
        'lens_table_value_to_position','lens_position_to_table_value','cfgstore_get8_wrapper',
        'lens_focus_scale_index',
        'lens_distance_scalars','lens_reference_distance_positions',
        'osd_record_state','osd_lens_execution_snapshot','lens_focal_length_raw',
        'osd_aperture_label_blocked','info_bo_lens_execution','info_lens_errors')}
    bindings.update(FM_FocusXpp_targetSnapshot=0x210100,
        FM_FocusXpp_frameSnapshot=0x210104,FM_FocusXpp_submitReference=0x210108,
        FM_FocusXpp_gestureContext=0x21010c,
        ui_mode=0x11cf044,dispatch_current_task=0xce2160)
    elf_path = root/'reference.elf'
    subprocess.run([str(toolchain.cc),*shlex.split(profile.flags),*shlex.split(profile.defaults),
        '-ffreestanding','-nostdlib','-Wall','-Wextra','-Werror',
        '-I',str(registry.ROOT/'decomp/mods/include'),'-I',str(LIBRARY/'include'),
        '-I',str(DISTANCE_LIBRARY/'include'),'-I',str(SCALE/'include'),
        str(source),str(SCALE/'distance.c'),str(source.with_name('position_body.c')),
        str(source.with_name('hyperfocal.c')),str(SCALE/'units.c'),
        str(DISTANCE_SOURCE),str(LIBRARY/'xpp/optics.c'),
        '-Wl,-Ttext=0x400000','-Wl,-e,FM_FocusXpp_captureReference',
        *(f'-Wl,--defsym,{name}={address:#x}' for name,address in bindings.items()),
        '-o',str(elf_path)],check=True)
    def digest(path): return hashlib.sha256(path.read_bytes()).hexdigest()
    (root/'build.json').write_text(json.dumps(dict(cpu_profile=profile.identifier,
        compiler_sha256=digest(toolchain.cc),source_sha256=digest(source),
        header_sha256=digest(source.with_suffix('.h')),distance_sha256=digest(SCALE/'distance.c'),
        position_body_sha256=digest(source.with_name('position_body.c')),
        hyperfocal_sha256=digest(source.with_name('hyperfocal.c')),
        units_sha256=digest(SCALE/'units.c'),
        hyperfocal_distance_sha256=digest(DISTANCE_SOURCE),
        hyperfocal_optics_sha256=digest(LIBRARY/'xpp/optics.c'),elf_sha256=digest(elf_path),
        stock_bindings=bindings),indent=2))
    with elf_path.open('rb') as stream:
        elf = ELFFile(stream)
        images = [(section.name,section['sh_addr'],section.data()) for section in elf.iter_sections()
                  if section['sh_flags']&2 and section['sh_type']=='SHT_PROGBITS' and section['sh_size']]
        symbols = {s.name:s['st_value'] for s in elf.get_section_by_name('.symtab').iter_symbols()
                   if s.name.startswith('FM_FocusPreset_') or s.name in ('pose','snap_target','snap_hyperfocal','snap_hyperfocal_once','snap_coc_um','snap_bound_position','FM_FocusXpp_captureReference','FM_FocusXpp_windowBegin',
                                 'FM_FocusXpp_windowStep','FM_FocusXpp_aimReference','FM_FocusScale_scalarToReference',
                                 'FM_FocusScale_scalarScaleIndex','FM_FocusScale_referenceToScalar')}
        pose_size=next(s['st_size'] for s in elf.get_section_by_name('.symtab').iter_symbols() if s.name=='pose')
    return images,symbols,pose_size


@pytest.fixture(scope='module')
def mapping(tmp_path_factory,reference_search,request):
    from fujimod.emulator.board import make_board
    from fujimod.emulator.definition import Definition
    from fujimod.emulator.driver_harness import DriverHarness
    from fujimod.emulator.harness_inputs import CallerLayout, CodeImage, HarnessInputs
    from fujimod.emulator.harness_memory import MemoryLayout
    from fujimod.emulator.routine_board import RoutineBoard
    entry = registry.load('xt20-211')
    if not registry.source_path(entry).is_file(): pytest.skip('needs xt20-211 firmware')
    image,_,_ = xpp_mods.base_image('xt20-211')
    rows = {r['name']:r for r in csv.DictReader(
        stock_facts.ledger_file('xt20-211', 'symbols.tsv').open(),delimiter='\t')}
    names = ('lens_map_profile_position','lens_build_profile_position_knots',
        'lens_build_initial_profile_knots','lens_round_tenths','lens_normalize_mapping_profile',
        'lens_mapping_profile_count','lens_mapping_profile_kind','lens_correct_focus_direction',
        'lens_cached_mapping_profile','lens_mapping_profile','lens_correct_reference_context',
        'lens_decode_reference_context','lens_clamp_reference_context','lens_reference_context_delta',
        'lens_reference_position_knots','lens_reference_knot_value','lens_reference_knot_index',
        'lens_reference_context_coefficient_keys','lens_reference_context_knot_keys',
        'lens_resolve_reference_focus_target','lens_reference_offset','lens_reference_scale',
        'lens_build_focus_range','lens_focus_range_key_records',
        'cfgstore_get_signed8','cfgstore_get_signed16','lens_reference_focus_base',
        'lens_focus_scale_index','ui_focus_scale_marker_offset','lens_table_value_to_position',
        'lens_position_to_table_value','lens_position_table_search_literal','lens_value_table_search_literal',
        'lens_focal_length_mm','lens_decode_word_le','overlay_append_aperture_label')
    symbols,images = {},[]
    for name in names:
        row = rows[name]
        start,end = int(row['address'],16),int(row['end'],16)
        data = image.data[start:end]
        assert hashlib.sha256(data).hexdigest() == row['sha256']
        symbols[name] = start
        images.append(CodeImage(name,start,data))
    if reference_search is not None:
        images.extend(CodeImage(name,address,data) for name,address,data in reference_search[0])
        symbols.update(reference_search[1])
    coefficient_keys = struct.unpack('<8I',image.data[0xf648a8:0xf648c8])
    coefficients = dict(zip(coefficient_keys,(100,-100,400,-400,800,-800,800,-800)))
    sinks = {'cfg8':0xcd7830,'cfg16':0xcd7840,'cfg_raw8':0xcd7488,
             'divide64':0xde3a74,'pose_frame':0x210104,'pose_target':0x210100,
             'pose_submit':0x210108,'pose_gesture':0x21010c,'pose_task':0xce2160,
             'geometry_strlen':0xce5c84,'geometry_copy':0xce5804,
             'geometry_append':0xce58b0,'geometry_number':0x23dbc04}
    images.extend(CodeImage(name+' explicit fixture',address,bytes.fromhex('1eff2fe1'))
                  for name,address in sinks.items())
    ram,stack = 0x4000000,0x1000000
    execution = dict(processors=[dict(model='cortex-a7',released=True,mprofile=None,rprofile=None,
        registers=[['Pstate',0x13],['Sp',stack]])],ram=[dict(base=0,size=ram)],
        mappings=[dict(core=0,address=0,physical=0,size=ram,permissions=7)],
        dma_mappings=[dict(address=0,physical=0,size=ram,permissions=3)],
        peripherals=[],decoders=[],instructions_per_tick=[1,1])
    devices = dict(kind='xpp',cpus=[dict(mpidr=0x80000000,configuration_base=0xffff0000,
        cycles_per_tick=64)],gic=dict(distributor=0xffff1000,cpu_interface=0xffff2000,lines=256),nodes=[])
    captured_config = None
    capture_path = None
    if getattr(request,'param',None) == 'captured':
        capture_path = Path(os.environ.get('FUJIMOD_XT20_LENS_CAPTURE',''))/'ram_main.bin'
        if not capture_path.is_file(): pytest.skip('needs FUJIMOD_XT20_LENS_CAPTURE RAM directory')
        with capture_path.open('rb') as stream:
            stream.seek(0x2c68000-0x1143000)
            captured_config = stream.read(0x200000)
        assert len(captured_config) == 0x200000
    board = make_board(Definition(execution,devices,()),{})
    caller = RoutineBoard(board,cpu_identity=(None,),device_graph={},input_manifest={'scene':{},'assets':{}})
    class NoSymbols:
        def entries(self,name): return ()
        def ranges(self,entry): return None
        def containing(self,address): return None
    harness = DriverHarness(HarnessInputs(board=caller,memory=MemoryLayout((0,ram),(),()),
        images=tuple(images),reserved_images=(),caller=CallerLayout(0x1000,stack,(0x200000,0x210000)),
        symbols=NoSymbols(),observed_memory=((0,ram),)),ram_fixture=(),fetch_guard=True)
    if captured_config is not None:
        with capture_path.open('rb') as stream:
            for address,size in ((0x11e3828,202),(0x11464d4,0x4ee8)):
                stream.seek(address-0x1143000)
                data = stream.read(size)
                assert len(data) == size
                harness.write(address,data)
    calls,receipts = [],[]
    def geometry_sink(name):
        def invoke(ctx):
            if name != 'geometry_strlen':
                calls.append((name,*(ctx.arg(i) for i in range(4 if name=='geometry_number' else 2))))
            return 0
        return invoke
    for name in ('geometry_strlen','geometry_copy','geometry_append','geometry_number'):
        harness.stub(sinks[name],geometry_sink(name),label='explicit aperture text boundary; no output rendering')
    def cfg8(ctx):
        key = ctx.arg(0)
        if key == 0x1a0009: return ctx.read(0x201020,1)[0]
        if key == 0x1a0f82: return 2
        if key in (0x1a1213,0x1a1214): return 1
        if key == 0x1a0313: return ctx.read(0x201010,1)[0]
        if 0x1a2cb6 <= key <= 0x1a2cd3: return min(255,24*(key-0x1a2cb5))
        if 0x1a2cd5 <= key <= 0x1a2cf2: return min(255,24*(key-0x1a2cd4))
        raise AssertionError(hex(key))
    def cfg16(ctx):
        key = ctx.arg(0)
        calls.append(('cfg16',key))
        if key in coefficients: return coefficients[key]&0xffff
        if key == 0x1a0240: return 21
        if key == 0x1a0317:
            return struct.unpack('<H',ctx.read(0x201018,2))[0] if ctx.read(0x20101a,1)[0] else 100
        if key == 0x1b1b00: return 1
        if key == 0x1a2640: return 1000
        if key in (0x1a0b40,0x1a0d9b): return 0
        if key in (0x1a0572,0x1a063b,0x1a07cd):
            if key == 0x1a063b and ctx.read(0x20101e,1)[0]:
                return struct.unpack('<H',ctx.read(0x20101c,2))[0]
            return {0x1a0572:300,0x1a063b:700,0x1a07cd:1100}[key]
        assert 0x1ac000 <= key <= 0x1ac00a and key%2 == 0
        return 100*(1+(key-0x1ac000)//2)
    def cfg_raw8(ctx):
        key = ctx.arg(0)
        calls.append(('cfg_signed8',key))
        if key == 0x1a270c: return 10
        if key == 0x1fc: return struct.unpack('<i',ctx.read(0x201014,4))[0]&0xff
        assert key in tuple(0x1ac4b0+9*i for i in range(7))
        index = (key-0x1ac4b0)//9
        if index == 4 and ctx.read(0x20101b,1)[0]: return (-100)&0xff
        return OFFSETS[index]//10
    def divide(ctx):
        numerator = struct.unpack('<q',struct.pack('<II',ctx.arg(0),ctx.arg(1)))[0]
        denominator = struct.unpack('<q',struct.pack('<II',ctx.arg(2),ctx.arg(3)))[0]
        assert denominator
        result = abs(numerator)//abs(denominator)
        if (numerator<0) != (denominator<0): result = -result
        ctx.set_reg('r1',(result>>32)&0xffffffff)
        return result&0xffffffff
    def captured_reader(width,signed=False):
        def read(ctx):
            key = ctx.arg(0)
            assert 0 <= key <= len(captured_config)-width,hex(key)
            calls.append(('captured_cfg',key,width))
            return int.from_bytes(captured_config[key:key+width],'little',signed=signed)&0xffffffff
        return read
    if captured_config is not None:
        cfg8,cfg16,cfg_raw8 = (captured_reader(1),captured_reader(2),captured_reader(1))
    for name,handler in [('cfg8',cfg8),('cfg16',cfg16),('cfg_raw8',cfg_raw8),
                         ('divide64',divide)]:
        harness.stub(sinks[name],handler,label='explicit '+('captured configuration' if captured_config is not None and name != 'divide64' else 'synthetic')+' '+name+' fixture')
    pose_reads=[0]
    def pose_sample(ctx,size):
        pose_reads[0]+=1
        available=ctx.read(0x203041 if size==24 else 0x203042,1)[0]
        if not available or not ctx.read(0x203041,1)[0]:return 0
        kind,trigger=ctx.read(0x203043,2)
        fields={1:(0,2),2:(8,201),3:(12,0),4:(16,1),5:(20,26),6:(28,1700)}
        if kind and pose_reads[0]==trigger:
            offset,value=fields[kind]
            ctx.write(0x203000+offset,struct.pack('<I',value))
        data=ctx.read(0x203000,size)
        # Background accepted refreshes may advance serial with an identical
        # physical frame. This must not redefine gesture compatibility.
        data=data[:4]+struct.pack('<I',pose_reads[0])+data[8:]
        ctx.write(ctx.arg(0),data)
        calls.append(('pose-snapshot',size))
        return 1
    harness.stub(sinks['pose_frame'],lambda ctx:pose_sample(ctx,24),label='explicit accepted frame publication')
    harness.stub(sinks['pose_target'],lambda ctx:pose_sample(ctx,32),label='explicit completed-window publication')
    harness.stub(sinks['pose_task'],lambda ctx:ctx.read(0x203040,1)[0],label='explicit UI caller identity')
    def pose_submit(ctx):
        calls.append(('pose-submit',struct.unpack('<IIiIII',ctx.read(ctx.arg(0),24)),ctx.arg(1)))
        if ctx.arg(2):calls.append(('pose-geometry',ctx.arg(2)))
        ctx.write(ctx.arg(3),struct.pack('<i',17))
        return 1
    harness.stub(sinks['pose_submit'],pose_submit,label='explicit reference request boundary; full helper checked separately')
    root = tmp_path_factory.mktemp('native-profile-mapping')
    if captured_config is not None:
        (root/'capture.json').write_text(json.dumps(dict(path=str(capture_path),
            file_sha256=hashlib.sha256(capture_path.read_bytes()).hexdigest(),
            config_sha256=hashlib.sha256(captured_config).hexdigest()),indent=2))
    def call(name,*args):
        pose_reads[0]=0
        hyperfocal = name=='FM_FocusPreset_hyperfocalTarget'
        body = (name.startswith('FM_FocusPreset_') and not hyperfocal) or name=='snap_bound_position'
        capture = name == 'FM_FocusXpp_captureReference'
        aim = name == 'FM_FocusXpp_aimReference'
        distance = name in ('FM_FocusScale_scalarToReference','FM_FocusScale_scalarScaleIndex',
                            'FM_FocusScale_referenceToScalar')
        window = name in ('FM_FocusXpp_windowBegin','FM_FocusXpp_windowStep')
        if (capture or aim or window or distance or body or hyperfocal) and reference_search is None:
            pytest.skip('needs pinned XPP Arm GNU 13.2.Rel1 compiler')
        allowed = ((0x202350,0x202358),) if aim else ((0x202220,0x202224),) if capture or distance else \
            ((0x202300,0x202334),(0x202340,0x202348)) if window else ()
        if body:
            allowed=((symbols['pose'],symbols['pose']+reference_search[2]),(0x202220,0x202224))
            if harness.read(0x203043,1)[0]:allowed+=((0x203000,0x203020),)
        if hyperfocal:allowed=((0x202220,0x202224),)
        result = harness.call(symbols[name],args,max_instructions=500000 if window or body else 60000 if capture or distance else 10000,
            record_stores=True,allowed_stores=allowed,
            registers={'cpacr':15<<20,'fpexc':1<<30,**{f'r{i}':0x12340000+i for i in range(4,12)}})
        receipt_name = f'call-{len(receipts):04d}.json'
        (root/receipt_name).write_text(json.dumps(dict(name=name,args=args,result=result),indent=2))
        receipts.append(dict(name=name,args=args,file=receipt_name))
        (root/'receipts.json').write_text(json.dumps(receipts,indent=2))
        assert result['returned'] and result['failure'] is None,result
        if not (capture or aim or window or distance or body or hyperfocal): assert not result['stores']
        assert all(result['registers'][f'r{i}'] == 0x12340000+i for i in range(4,12))
        assert result['registers']['sp'] == stack
        return struct.unpack('<i',struct.pack('<I',result['return_value']))[0]
    call.pose_symbols=symbols
    call.pose_size=reference_search[2] if reference_search is not None else 0
    yield call,calls,harness
    board.close()


@pytest.mark.parametrize('direction',[0,1])
@pytest.mark.parametrize('index',range(7))
def test_native_profile_map_and_reverse_roundtrip_nonuniform_knots(mapping,direction,index):
    call,_,_ = mapping
    position = 100*(index+1)
    mapped = position+OFFSETS[index]//10
    shift = 21 if direction == 0 else 0
    actual = call('lens_map_profile_position',position+shift,0,0,1,0,0,direction)
    assert actual == mapped+shift
    assert call('lens_map_profile_position',actual,0,1,0,0,0,direction) == position+shift


@pytest.mark.parametrize('direction',[0,1])
@pytest.mark.parametrize('position,expected',[(50,55),(150,165),(350,388),(450,503),(850,980)])
def test_profile_mapping_interpolates_and_extrapolates_without_optical_clamp(mapping,direction,position,expected):
    call,_,_ = mapping
    shift = 21 if direction == 0 else 0
    assert call('lens_map_profile_position',position+shift,0,0,1,0,0,direction) == expected+shift


@pytest.mark.parametrize('profile',[-1,0,1,2,30,31,32,33])
def test_mapping_profile_selector_normalization_uses_native_count_and_special_encoding(mapping,profile):
    call,_,_ = mapping
    expected = -1 if profile == -1 else 1 if profile in (1,32) else 0
    assert call('lens_normalize_mapping_profile',profile&0xffffffff) == expected


@pytest.mark.parametrize('direction',[0,1])
def test_native_mapper_accepts_encoded_profile_aliases(mapping,direction):
    call,_,_ = mapping
    shift = 21 if direction == 0 else 0
    assert call('lens_map_profile_position',350+shift,0,31,32,0,0,direction) == 388+shift
    assert call('lens_map_profile_position',388+shift,0,32,31,0,0,direction) == 350+shift


@pytest.mark.parametrize('code,expected',[(0,0),(1,1),(2,0),(31,0),(32,1),(33,0),(255,0)])
def test_native_mapping_selector_comes_from_iris_cache_and_uses_native_normalization(mapping,code,expected):
    call,_,harness = mapping
    harness.write(0x113d424,bytes([code]))
    assert call('lens_cached_mapping_profile') == expected
    assert call('lens_mapping_profile') == expected


@pytest.mark.parametrize('position',[-32768,-200,0,123,32767])
def test_equal_profile_bypass_preserves_signed_position_without_knot_reads(mapping,position):
    call,calls,_ = mapping
    calls.clear()
    assert call('lens_map_profile_position',position&0xffffffff,0,0,0,0,0,1) == position
    assert calls == [('cfg16',0x1a0240)]*2


@pytest.mark.parametrize('tenths,expected',[(-16,-2),(-15,-2),(-14,-1),(-5,-1),(-4,0),
    (4,0),(5,1),(14,1),(15,2),(16,2)])
def test_native_tenths_rounding_is_symmetric_with_ties_away_from_zero(mapping,tenths,expected):
    call,_,_ = mapping
    assert call('lens_round_tenths',tenths&0xffffffff) == expected


@pytest.mark.parametrize('context',[25,0x40000000,0x80000000,0xffffffff])
@pytest.mark.parametrize('position',[-32768,-100,0,700,32767])
def test_native_context_reference_or_flagged_value_bypasses_all_knots(mapping,context,position):
    call,calls,_ = mapping
    calls.clear()
    assert call('lens_correct_reference_context',0,0,context,position&0xffffffff) == position
    assert calls == []


@pytest.mark.parametrize('context,position,expected',[(26,100,110),(26,250,275),(26,400,440),
    (26,600,660),(26,800,880),(26,1000,1100),(24,100,90),(24,250,225),
    (24,400,360),(24,600,540),(24,800,720),(24,1000,900),(26,105,116),(26,95,105),
    (26,94,104)])
def test_native_context_correction_executes_knot_and_coefficient_chains(mapping,context,position,expected):
    call,_,harness = mapping
    harness.write(0x201010,b'\0')
    assert call('lens_correct_reference_context',0,0,context,position) == expected


@pytest.mark.parametrize('context,expected',[(26,1080),(24,920)])
def test_native_context_fourth_knot_changes_upper_segment(mapping,context,expected):
    call,_,harness = mapping
    harness.write(0x201010,b'\1')
    try: assert call('lens_correct_reference_context',0,0,context,1000) == expected
    finally: harness.write(0x201010,b'\0')


@pytest.mark.parametrize('context,position,expected',[(26,182,182),(24,149,149),(25,165,165)])
def test_absolute_resolver_uses_actual_profile_and_context_mapping_when_capturing_same_position(mapping,context,position,expected):
    call,_,_ = mapping
    assert call('lens_resolve_reference_focus_target',50,position,1,1,context) == expected


@pytest.mark.parametrize('position,direction,iris,context',[(182,1,1,26),(149,1,1,24),
    (165,1,1,25),(200,0,1,26),(186,0,0,26)])
def test_compiled_reference_search_roundtrips_through_actual_absolute_resolver(mapping,position,direction,iris,context):
    call,_,harness = mapping
    harness.write(0x202200,struct.pack('<iIII',position,direction,iris,context))
    harness.write(0x202210,struct.pack('<ii',0,700))
    harness.write(0x202220,b'\xa5'*4)
    assert call('FM_FocusXpp_captureReference',0x202200,0x202210,0x202220) == 1
    target = struct.unpack('<i',harness.read(0x202220,4))[0]
    assert target == 50
    assert call('lens_resolve_reference_focus_target',target,position,direction,iris,context) == position


def test_reference_search_chooses_nearest_quantized_target_with_lower_tie(mapping):
    call,_,harness = mapping
    harness.write(0x202200,struct.pack('<iIII',181,1,1,26))
    harness.write(0x202210,struct.pack('<ii',0,700))
    assert call('FM_FocusXpp_captureReference',0x202200,0x202210,0x202220) == 1
    assert struct.unpack('<i',harness.read(0x202220,4))[0] == 49


@pytest.mark.parametrize('position,direction,iris,minimum,maximum',[
    (-32768,1,1,0,700),(32768,1,1,0,700),(182,2,1,0,700),(182,1,2,0,700),
    (182,1,1,700,0),(182,1,1,-32769,700),(182,1,1,0,32768),
    (182,1,1,0,32767),(0,1,1,0,700),(3000,1,1,0,700)])
def test_reference_search_refuses_invalid_input_wrap_or_outside_window_without_publication(mapping,position,direction,iris,minimum,maximum):
    call,_,harness = mapping
    harness.write(0x202200,struct.pack('<iIII',position,direction,iris,26))
    harness.write(0x202210,struct.pack('<ii',minimum,maximum))
    harness.write(0x202220,b'\xa5'*4)
    assert call('FM_FocusXpp_captureReference',0x202200,0x202210,0x202220) == 0
    assert harness.read(0x202220,4) == b'\xa5'*4


@pytest.mark.parametrize('position,minimum,maximum,expected',[(110,0,700,0),(920,0,700,700),
    (165,50,50,50)])
def test_reference_search_handles_window_endpoints_and_single_candidate(mapping,position,minimum,maximum,expected):
    call,_,harness = mapping
    harness.write(0x202200,struct.pack('<iIII',position,1,1,25))
    harness.write(0x202210,struct.pack('<ii',minimum,maximum))
    assert call('FM_FocusXpp_captureReference',0x202200,0x202210,0x202220) == 1
    assert struct.unpack('<i',harness.read(0x202220,4))[0] == expected


@pytest.mark.parametrize('frame,window,output',[(0,0x202210,0x202220),
    (0x202200,0,0x202220),(0x202200,0x202210,0)])
def test_reference_search_refuses_missing_objects_without_publication(mapping,frame,window,output):
    call,_,harness = mapping
    harness.write(0x202220,b'\xa5'*4)
    assert call('FM_FocusXpp_captureReference',frame,window,output) == 0
    assert harness.read(0x202220,4) == b'\xa5'*4


@pytest.mark.parametrize('coefficient,expected',[(0,100),(1,0),(-1,200)])
def test_native_reference_offset_executes_signed_configuration_arithmetic(mapping,coefficient,expected):
    call,_,harness = mapping
    harness.write(0x201014,struct.pack('<i',coefficient))
    try: assert call('lens_reference_offset',0,0) == expected
    finally: harness.write(0x201014,bytes(4))


@pytest.mark.parametrize('knot,magnitude,side,expected',[(0,0,0,0),(0,1,0,10),
    (0,10,0,100),(0,11,0,100),(0,30,1,-100),(3,1,0,80),(3,1,1,-80)])
def test_native_context_delta_caps_weight_and_preserves_coefficient_sign(mapping,knot,magnitude,side,expected):
    call,_,_ = mapping
    assert call('lens_reference_context_delta',0,knot,magnitude,side) == expected


@pytest.mark.parametrize('value,expected',[(-100,-5),(-5,-5),(-1,-1),(25,25),(55,55),
    (127,55),(128,-5),(0x119,25)])
def test_native_context_clamp_uses_signed_low_byte(mapping,value,expected):
    call,_,_ = mapping
    assert call('lens_clamp_reference_context',value&0xffffffff) == expected


@pytest.mark.parametrize('iris,context',[(0,25),(1,25),(1,26),(1,24)])
def test_incremental_native_af_window_checks_every_reference_in_both_directions_before_publication(mapping,iris,context):
    call,_,harness = mapping
    harness.write(0x202200,struct.pack('<iIII',182,1,iris,context))
    harness.write(0x202300,b'\xa5'*52)
    harness.write(0x202340,b'\xa5'*8)
    assert call('FM_FocusXpp_windowBegin',0x202300,0x202200) == 1
    # Stock normal-AF key range is 100..800 in this fixture. Subtract the
    # actual stock reference base100: reference domain0..700, 701 candidates.
    assert struct.unpack('<ii',harness.read(0x202310,8)) == (0,700)
    for index in range(22):
        result = call('FM_FocusXpp_windowStep',0x202300,0x202340)
        assert result == (1 if index == 21 else 0)
        assert struct.unpack('<i',harness.read(0x20231c,4))[0] == min(32*(index+1),701)
        if index != 21: assert harness.read(0x202340,8) == b'\xa5'*8
    assert struct.unpack('<ii',harness.read(0x202340,8)) == (0,700)
    assert call('FM_FocusXpp_captureReference',0x202200,0x202340,0x202220) == 1
    assert call('FM_FocusXpp_windowStep',0x202300,0x202340) == 1


def test_incremental_window_rejects_flat_native_context_without_publishing(mapping):
    call,_,harness = mapping
    # Fixture coefficients at context0 saturate negative deltas and collapse
    # every context-corrected knot to0. Numeric endpoints must not certify it.
    harness.write(0x202200,struct.pack('<iIII',0,1,1,0))
    harness.write(0x202340,b'\xa5'*8)
    assert call('FM_FocusXpp_windowBegin',0x202300,0x202200) == 1
    for _ in range(22): result = call('FM_FocusXpp_windowStep',0x202300,0x202340)
    assert result == -1
    assert harness.read(0x202340,8) == b'\xa5'*8
    assert call('FM_FocusXpp_windowStep',0x202300,0x202340) == -1


def test_window_rejects_an_interior_reversal_even_when_endpoints_are_ordered(mapping):
    call,_,harness = mapping
    harness.write(0x20101b,b'\1') # nonuniform profile point4 drops below point3
    try:
        harness.write(0x202200,struct.pack('<iIII',165,1,1,25))
        harness.write(0x202340,b'\xa5'*8)
        assert call('FM_FocusXpp_windowBegin',0x202300,0x202200) == 1
        for _ in range(22):
            status = call('FM_FocusXpp_windowStep',0x202300,0x202340)
            if status: break
        assert status == -1
        assert harness.read(0x202340,8) == b'\xa5'*8
    finally: harness.write(0x20101b,b'\0')


def test_window_checks_the_other_direction_and_rejects_wrapping(mapping):
    call,_,harness = mapping
    harness.write(0x201018,struct.pack('<HB',0x8008,1)) # native base -32760
    try:
        harness.write(0x202200,struct.pack('<iIII',-32750,1,1,25))
        harness.write(0x202210,struct.pack('<ii',0,700))
        # This direction's search looks valid. The opposite direction crosses
        # signed-halfword wrapping inside the same reference interval.
        assert call('FM_FocusXpp_captureReference',0x202200,0x202210,0x202220) == 1
        harness.write(0x202340,b'\xa5'*8)
        assert call('FM_FocusXpp_windowBegin',0x202300,0x202200) == 1
        assert call('FM_FocusXpp_windowStep',0x202300,0x202340) == -1
        assert harness.read(0x202340,8) == b'\xa5'*8
    finally: harness.write(0x20101a,b'\0')


@pytest.mark.parametrize('span',[0,0xffff])
def test_window_begin_refuses_collapsed_or_wrapped_native_af_range(mapping,span):
    call,_,harness = mapping
    harness.write(0x20101c,struct.pack('<HB',span,1))
    try:
        harness.write(0x202200,struct.pack('<iIII',165,1,1,25))
        harness.write(0x202340,b'\xa5'*8)
        assert call('FM_FocusXpp_windowBegin',0x202300,0x202200) == 0
        assert call('FM_FocusXpp_windowStep',0x202300,0x202340) == -1
        assert harness.read(0x202340,8) == b'\xa5'*8
    finally: harness.write(0x20101e,b'\0')


@pytest.mark.parametrize('mapping',['captured'],indirect=True)
@pytest.mark.parametrize('iris,context',[(0,25),(1,28)])
def test_captured_configuration_certifies_native_af_window_and_reference_round_trip(mapping,iris,context):
    call,_,h = mapping
    h.write(0x202200,struct.pack('<iIII',0,1,iris,context))
    h.write(0x202340,b'\xa5'*8)
    assert call('FM_FocusXpp_windowBegin',0x202300,0x202200) == 1
    low,high = struct.unpack('<ii',h.read(0x202310,8))
    steps = (high-low+32)//32
    for i in range(steps):
        status = call('FM_FocusXpp_windowStep',0x202300,0x202340)
        assert status == (1 if i == steps-1 else 0)
        if i != steps-1: assert h.read(0x202340,8) == b'\xa5'*8
    assert struct.unpack('<ii',h.read(0x202340,8)) == (low,high)
    offset = call('lens_reference_offset',0,0)
    for direction in (0,1):
        for target in (low,(low+high)//2,high):
            position = call('lens_map_profile_position',target+offset,0,0,iris,0,0,direction)
            position = call('lens_correct_reference_context',0,0,context,position)
            position = call('lens_correct_focus_direction',position,1,direction)
            h.write(0x202200,struct.pack('<iIII',position,direction,iris,context))
            assert call('FM_FocusXpp_captureReference',0x202200,0x202340,0x202220) == 1
            captured = struct.unpack('<i',h.read(0x202220,4))[0]
            # Quantization may choose a different reference with the same
            # native physical-position mapping. The resolver must retain it.
            assert call('lens_resolve_reference_focus_target',captured,position,direction,iris,context) == position


@pytest.mark.parametrize('value',[-128,-1,0,1,127])
def test_native_signed_byte_configuration_getter_matches_its_width(mapping,value):
    call,_,h = mapping
    h.write(0x201014,struct.pack('<i',value))
    try: assert call('cfgstore_get_signed8',0x1fc) == value
    finally: h.write(0x201014,bytes(4))




@pytest.fixture(scope='module')
def scale_artwork():
    from tools.gvff import GVFF
    image,_,_ = xpp_mods.base_image('xt20-211')
    rows = {r['name']:r for r in csv.DictReader(
        stock_facts.ledger_file('xt20-211', 'symbols.tsv').open(),delimiter='\t')}
    artwork = {}
    for unit,resource in (('meter',0xff000133),('feet',0xff000134)):
        parts = {}
        for suffix in ('artwork','resource_record','object'):
            row = rows[f'focus_scale_{unit}_{suffix}']
            data = image.data[int(row['address'],16):int(row['end'],16)]
            assert hashlib.sha256(data).hexdigest() == row['sha256']
            parts[suffix] = data
        width,height,kind,pointer = struct.unpack('<HHII',parts['resource_record'])
        assert (width,height,kind) == (400,30,1)
        assert pointer == int(rows[f'focus_scale_{unit}_artwork']['address'],16)
        assert struct.unpack_from('<I',parts['object'],4)[0] == resource
        assert struct.unpack_from('<hh',parts['object'],0x10) == (170,422)
        artwork[unit] = GVFF.parse(parts['artwork'])
    # Glyph group identities are read from the stock GVFF artwork. Their
    # coordinates come from the checked payload, not a synthetic scale.
    def center(unit,paths):
        xs = [x for index in paths for x in artwork[unit].paths[index].coordinates[::2]]
        return (min(xs)+max(xs))/2
    return center

@pytest.mark.parametrize('mapping',['captured'],indirect=True)
@pytest.mark.parametrize('scalar,glyphs',[(500,(21,16,19)),(1000,(23,25,24)),
    (1500,(22,15,6)),(2000,(4,5,3)),(3000,(2,1,14)),(5000,(9,10,11)),(10000,(13,12))])
def test_native_distance_scalar_in_millimeters_aligns_with_stock_meter_scale(mapping,scale_artwork,scalar,glyphs):
    label_center = scale_artwork('meter',glyphs)
    call,_,h = mapping
    position = call('lens_table_value_to_position',scalar,0,0,25,1,0)
    index = call('lens_focus_scale_index',position,0)
    h.write(0x109b214,struct.pack('<I',0x203000))
    h.write(0x114b3bc,struct.pack('<I',0x204000))
    h.write(0x20409a,b'\0') # LCD: native scale width400, marker width4
    h.write(0x203e7c,struct.pack('<I',index))
    marker = call('ui_focus_scale_marker_offset')
    assert abs(marker+2-label_center) <= 6,(scalar,position,index,marker,label_center)


@pytest.mark.parametrize('mapping',['captured'],indirect=True)
@pytest.mark.parametrize('scalar,glyphs',[(610,(1,)),(914,(7,)),(1524,(12,)),
    (2134,(2,)),(3048,(5,6)),(4572,(10,11)),(9144,(8,9))])
def test_native_millimeters_also_align_with_companion_stock_feet_scale(mapping,scale_artwork,scalar,glyphs):
    label_center = scale_artwork('feet',glyphs)
    call,_,h = mapping
    position = call('lens_table_value_to_position',scalar,0,0,25,1,0)
    index = call('lens_focus_scale_index',position,0)
    h.write(0x109b214,struct.pack('<I',0x203000))
    h.write(0x114b3bc,struct.pack('<I',0x204000))
    h.write(0x20409a,b'\0')
    h.write(0x203e7c,struct.pack('<I',index))
    marker = call('ui_focus_scale_marker_offset')
    assert abs(marker+2-label_center) <= 6,(scalar,position,index,marker,label_center)


@pytest.mark.parametrize('mapping',['captured'],indirect=True)
@pytest.mark.parametrize('scalar',[100,10000])
def test_centimeter_and_tenth_millimeter_interpretations_miss_the_one_meter_label(mapping,scale_artwork,scalar):
    call,_,_ = mapping
    position = call('lens_table_value_to_position',scalar,0,0,25,1,0)
    index = call('lens_focus_scale_index',position,0)
    assert abs(index*4-scale_artwork('meter',(23,25,24))) > 40


@pytest.mark.parametrize('mapping',['captured'],indirect=True)
def test_terminal_scalar_maps_to_stock_infinity_end_of_scale(mapping,scale_artwork):
    call,_,_ = mapping
    position = call('lens_table_value_to_position',65535,0,0,25,1,0)
    assert call('lens_focus_scale_index',position,0) == 100
    assert call('lens_position_to_table_value',position,0,0,25,1,0) == 65535
    assert 386 <= scale_artwork('meter',(8,)) <= 400
    assert 386 <= scale_artwork('feet',(15,)) <= 400


@pytest.mark.parametrize('mapping',['captured'],indirect=True)
@pytest.mark.parametrize('scalar',[500,1000,1500,2000,3000,5000,10000,65535])
def test_native_distance_scalar_publishes_stock_focus_scale_index(mapping,scalar):
    call,_,h = mapping
    output = 0x202220
    canaries = b'\x91\x92\x93\x94' + struct.pack('<I',0xdeadbeef) + b'\xa1\xa2\xa3\xa4'
    h.write(output-4,canaries)
    assert call('FM_FocusScale_scalarScaleIndex',scalar,output) == 1
    actual = struct.unpack('<I',h.read(output,4))[0]
    position = call('lens_table_value_to_position',scalar,0,0,25,1,0)
    expected = call('lens_focus_scale_index',position,0)
    assert actual == expected <= 100
    if scalar == 65535:
        assert actual == 100
    assert h.read(output-4,4) == canaries[:4]
    assert h.read(output+4,4) == canaries[8:]


@pytest.mark.parametrize('mapping',['captured'],indirect=True)
def test_native_distance_scalar_scale_index_refuses_without_publishing(mapping):
    call,_,h = mapping
    output = 0x202220
    canaries = b'\x91\x92\x93\x94' + struct.pack('<I',0xdeadbeef) + b'\xa1\xa2\xa3\xa4'
    for scalar in (0,65536):
        h.write(output-4,canaries)
        assert call('FM_FocusScale_scalarScaleIndex',scalar,output) == 0
        assert h.read(output-4,12) == canaries
    h.write(output-4,canaries)
    assert call('FM_FocusScale_scalarScaleIndex',1000,0) == 0
    assert h.read(output-4,12) == canaries

    table = 0x11e3828
    saved = h.read(table,2)
    h.write(table,b'\0\0')  # an invalid first scalar makes table_ready refuse
    try:
        h.write(output-4,canaries)
        assert call('FM_FocusScale_scalarScaleIndex',1000,output) == 0
        assert h.read(output-4,12) == canaries
    finally:
        h.write(table,saved)


@pytest.mark.parametrize('raw',[0,1,9,10,185,230,550,8000,65535])
def test_native_attached_lens_focal_getter_decodes_tenths_and_truncates_whole_mm(mapping,raw):
    call,calls,h = mapping
    h.write(0x11e4264,struct.pack('<H',raw))
    calls.clear()
    assert call('lens_focal_length_mm') == raw//10
    assert calls == []  # byte decoder and divide execute as actual native code


@pytest.mark.parametrize('f_number_100',[0,80,100,140,180,200,280,320,560,800,1000,1600,2200])
@pytest.mark.parametrize('blocked',[0,1])
@pytest.mark.parametrize('lens_execution',[0,1])
def test_native_aperture_formatter_proves_hundredths_and_unavailable_paths(mapping,f_number_100,blocked,lens_execution):
    call,calls,h = mapping
    destination=0x202300
    h.write(0x109b214,struct.pack('<I',0x203000))
    h.write(0x2031da,struct.pack('<H',f_number_100))
    h.write(0x216b7d5,bytes([blocked]))
    h.write(0x109b210,struct.pack('<I',0x204000))
    h.write(0x20c3f1,bytes([lens_execution]))
    calls.clear();call('overlay_append_aperture_label',destination)
    if blocked:
        expected=[('geometry_copy',destination,0x2693014)]  # ---
    else:
        expected=[('geometry_number',destination,f_number_100//100,10,4)]
        if f_number_100 < 1000:
            expected += [('geometry_append',destination,0x26923c4),  # decimal point
                ('geometry_number',destination,(f_number_100%100)//10,10,4)]
    if not lens_execution:
        expected.append(('geometry_copy',destination,0x2692af0))  # 0
    assert calls == expected


@pytest.mark.parametrize('mapping',['captured'],indirect=True)
@pytest.mark.parametrize('scalar',[65535,300,1000,1500,2000,2500,3500,5000])
def test_canonical_distance_bridge_preserves_native_targets_and_settings_closure(mapping,scalar):
    call,_,h = mapping
    h.write(0x202220,b'\xa5'*4)
    assert call('FM_FocusScale_scalarToReference',scalar,0x202220) == 1
    target = struct.unpack('<i',h.read(0x202220,4))[0]
    native = call('lens_table_value_to_position',scalar,0,0,25,1,0)
    offset = call('lens_reference_offset',0,0)
    assert target+offset == native
    assert call('lens_resolve_reference_focus_target',target,native,1,0,25) == native
    for _ in range(3):
        assert call('FM_FocusScale_referenceToScalar',target,0x202220) == 1
        encoded = struct.unpack('<I',h.read(0x202220,4))[0]
        assert call('FM_FocusScale_scalarToReference',encoded,0x202220) == 1
        restored = struct.unpack('<i',h.read(0x202220,4))[0]
        assert restored == target


@pytest.mark.parametrize('mapping',['captured'],indirect=True)
@pytest.mark.parametrize('kind',['zero_scalar','wide_scalar','missing_output','missing_inverse_output',
    'sentinel_position','flat_positions','reversed_positions','zero_table_scalar','duplicate_scalar',
    'missing_infinity'])
def test_distance_bridge_refuses_invalid_input_or_table_without_publication(mapping,kind):
    call,_,h = mapping
    ranges = ((0x11e3828,202),(0x11464d4,202))
    saved = [(a,h.read(a,n)) for a,n in ranges]
    try:
        scalar,output = 1000,0x202220
        if kind == 'zero_scalar': scalar=0
        if kind == 'wide_scalar': scalar=65536
        if kind == 'missing_output': output=0
        if kind == 'sentinel_position': h.write(0x11464d4,struct.pack('<h',-32768))
        if kind == 'flat_positions': h.write(0x11464d4,bytes(202))
        if kind == 'reversed_positions': h.write(0x11464d4+20,struct.pack('<h',16000))
        if kind == 'zero_table_scalar': h.write(0x11e3828,bytes(2))
        if kind == 'duplicate_scalar': h.write(0x11e3828+4,h.read(0x11e3828+2,2))
        if kind == 'missing_infinity': h.write(0x11e3828+198,struct.pack('<HH',65533,65534))
        h.write(0x202220,b'\xa5'*4)
        if kind == 'missing_inverse_output':
            assert call('FM_FocusScale_referenceToScalar',100,0) == 0
        else: assert call('FM_FocusScale_scalarToReference',scalar,output) == 0
        if kind not in ('zero_scalar','wide_scalar','missing_output','missing_inverse_output'):
            assert call('FM_FocusScale_referenceToScalar',100,0x202220) == 0
        assert h.read(0x202220,4) == b'\xa5'*4
    finally:
        for a,data in saved: h.write(a,data)


@pytest.mark.parametrize('coefficient,offset',[(-1,200),(0,100),(1,0)])
def test_distance_bridge_uses_reference_offset_rather_than_raw_position(mapping,coefficient,offset):
    call,_,h = mapping
    addresses = ((0x11e3828,202),(0x11464d4,202))
    saved = [(a,h.read(a,n)) for a,n in addresses]
    try:
        h.write(0x201014,struct.pack('<i',coefficient))
        h.write(0x11e3828,struct.pack('<101H',*[1+100*i for i in range(100)],65535))
        h.write(0x11464d4,struct.pack('<101h',*[1000-10*i for i in range(101)]))
        assert call('lens_reference_offset',0,0) == offset
        for scalar in (300,1000,5000,65535):
            native = call('lens_table_value_to_position',scalar,0,0,25,1,0)
            assert call('FM_FocusScale_scalarToReference',scalar,0x202220) == 1
            target = struct.unpack('<i',h.read(0x202220,4))[0]
            assert target+offset == native
            assert call('lens_resolve_reference_focus_target',target,native,1,0,25) == native
        if offset:
            h.write(0x11464d4,struct.pack('<h',32767))
            h.write(0x202220,b'\xa5'*4)
            assert call('FM_FocusScale_scalarToReference',1000,0x202220) == 0
            assert h.read(0x202220,4) == b'\xa5'*4
            h.write(0x11464d4,struct.pack('<h',1000))
        h.write(0x201020,b'\1')
        h.write(0x202220,b'\xa5'*4)
        assert call('FM_FocusScale_scalarToReference',1000,0x202220) == 0
        assert call('FM_FocusScale_referenceToScalar',100,0x202220) == 0
        assert h.read(0x202220,4) == b'\xa5'*4
    finally:
        h.write(0x201014,bytes(4));h.write(0x201020,b'\0')
        for a,data in saved: h.write(a,data)


@pytest.mark.parametrize('mapping',['captured'],indirect=True)
@pytest.mark.parametrize('target',[1,137,756,1712,3053,8001,14999])
def test_inverse_distance_bridge_chooses_nearest_representable_target_and_is_stable(mapping,target):
    call,_,h = mapping
    assert call('FM_FocusScale_referenceToScalar',target,0x202220) == 1
    scalar = struct.unpack('<I',h.read(0x202220,4))[0]
    assert call('FM_FocusScale_scalarToReference',scalar,0x202220) == 1
    normalized = struct.unpack('<i',h.read(0x202220,4))[0]
    for neighbor in (scalar-1,scalar+1):
        if not 1 <= neighbor <= 65535: continue
        assert call('FM_FocusScale_scalarToReference',neighbor,0x202220) == 1
        alternative = struct.unpack('<i',h.read(0x202220,4))[0]
        assert abs(normalized-target) <= abs(alternative-target)
    for _ in range(3):
        assert call('FM_FocusScale_referenceToScalar',normalized,0x202220) == 1
        scalar = struct.unpack('<I',h.read(0x202220,4))[0]
        assert call('FM_FocusScale_scalarToReference',scalar,0x202220) == 1
        assert struct.unpack('<i',h.read(0x202220,4))[0] == normalized


@pytest.mark.parametrize('mapping',['captured'],indirect=True)
@pytest.mark.parametrize('target',[-32768,-1,15011,32767])
def test_inverse_distance_bridge_refuses_reference_outside_loaded_table(mapping,target):
    call,_,h = mapping
    h.write(0x202220,b'\xa5'*4)
    assert call('FM_FocusScale_referenceToScalar',target&0xffffffff,0x202220) == 0
    assert h.read(0x202220,4) == b'\xa5'*4


@pytest.fixture(scope='module')
def aim_windows(mapping):
    call,_,h = mapping
    windows = {}
    for iris,context in ((0,25),(1,28)):
        h.write(0x202200,struct.pack('<iIII',0,1,iris,context))
        assert call('FM_FocusXpp_windowBegin',0x202300,0x202200) == 1
        while True:
            status = call('FM_FocusXpp_windowStep',0x202300,0x202340)
            assert status in (0,1)
            if status == 1: break
        windows[iris,context] = struct.unpack('<ii',h.read(0x202340,8))
    return windows


@pytest.mark.parametrize('mapping',['captured'],indirect=True)
@pytest.mark.parametrize('scalar',[300,1000,1500,2000,2500,3500,5000,65535])
@pytest.mark.parametrize('iris,context',[(0,25),(1,28)])
@pytest.mark.parametrize('direction',[0,1])
def test_all_presets_aim_with_native_lens_limit_clipping_without_changing_saved_reference(
        mapping,aim_windows,scalar,iris,context,direction):
    call,_,h = mapping
    low,high = aim_windows[iris,context]
    assert call('FM_FocusScale_scalarToReference',scalar,0x202220) == 1
    saved = h.read(0x202220,4)
    reference = struct.unpack('<i',saved)[0]
    clipped = max(low,min(high,reference))
    offset = call('lens_reference_offset',0,0)
    position = call('lens_map_profile_position',clipped+offset,0,0,iris,0,0,direction)
    position = call('lens_correct_reference_context',0,0,context,position)
    position = call('lens_correct_focus_direction',position,1,direction)
    # Arrived direction frame, not a simulated movement or completion.
    h.write(0x202200,struct.pack('<iIII',position,direction,iris,context))
    h.write(0x202340,struct.pack('<ii',low,high))
    h.write(0x202350,b'\xa5'*8)
    assert call('FM_FocusXpp_aimReference',0x202200,0x202340,reference,0x202350) == 1
    assert struct.unpack('<ii',h.read(0x202350,8)) == (clipped,position)
    assert h.read(0x202220,4) == saved
    assert call('lens_resolve_reference_focus_target',clipped,position,direction,iris,context) == position
    if scalar == 300:
        assert reference == 3053 and high == 1712 and clipped == high
    if scalar == 65535: assert reference == low == clipped


@pytest.mark.parametrize('reference,clipped',[(1,100),(100,100),(250,250),(700,700),(1000,700)])
def test_aim_clips_only_the_request_and_maps_nonzero_reference_base(mapping,reference,clipped):
    call,_,h = mapping
    h.write(0x202200,struct.pack('<iIII',200,1,1,25))
    h.write(0x202340,struct.pack('<ii',100,700))
    assert call('FM_FocusXpp_aimReference',0x202200,0x202340,reference,0x202350) == 1
    actual,mapped = struct.unpack('<ii',h.read(0x202350,8))
    offset = call('lens_reference_offset',0,0)
    assert offset == 100 and actual == clipped
    assert mapped == call('lens_map_profile_position',clipped+offset,0,0,1,0,0,1)


@pytest.mark.parametrize('kind',['missing_frame','missing_window','missing_output','invalid_position',
    'invalid_direction','invalid_iris','reversed_window','sentinel_window','wrapping_window',
    'unset_reference','sentinel_reference','wide_reference','clipped_unset_endpoint'])
def test_aim_refusal_preserves_both_output_words(mapping,kind):
    call,_,h = mapping
    frame,window,output,reference = 0x202200,0x202340,0x202350,200
    position,direction,iris,low,high = 200,1,1,100,700
    if kind == 'missing_frame': frame=0
    if kind == 'missing_window': window=0
    if kind == 'missing_output': output=0
    if kind == 'invalid_position': position=-32768
    if kind == 'invalid_direction': direction=2
    if kind == 'invalid_iris': iris=2
    if kind == 'reversed_window': low,high=700,100
    if kind == 'sentinel_window': low=-32768
    if kind == 'wrapping_window': high=32767
    if kind == 'unset_reference': reference=30000
    if kind == 'sentinel_reference': reference=-32768
    if kind == 'wide_reference': reference=32768
    if kind == 'clipped_unset_endpoint': low,high,reference=30000,30001,29999
    h.write(0x202200,struct.pack('<iIII',position,direction,iris,25))
    h.write(0x202340,struct.pack('<ii',low,high))
    h.write(0x202350,b'\xa5'*8)
    assert call('FM_FocusXpp_aimReference',frame,window,reference&0xffffffff,output) == 0
    assert h.read(0x202350,8) == b'\xa5'*8



def reference_position(call,reference,direction,iris=0,context=25):
    # A measured frame has its existing direction. The full resolver also
    # chooses ARRIVAL direction from a requested move; it is not an oracle
    # for constructing an arbitrary captured direction frame.
    offset=call('lens_reference_offset',0,0)
    position=call('lens_map_profile_position',reference+offset,0,0,iris,0,0,direction)
    position=call('lens_correct_reference_context',0,0,context,position)
    return call('lens_correct_focus_direction',position,1,direction)

@pytest.fixture
def pose_input(mapping,aim_windows,request):
    call,calls,h=mapping
    direction,iris,context=getattr(request,"param",(1,0,25))
    low,high=aim_windows[iris,context]
    h.write(0x11cf044,b'\3');h.write(0x203040,b'\1\1\1\0\0')
    # Reference100 in the native canonical frame; cache/window publication is
    # explicit while all subsequent distance/profile/context math is native.
    position=reference_position(call,100,direction,iris,context)
    h.write(0x203000,struct.pack('<IIiIIIii',1,1,position,direction,iris,context,low,high))
    h.write(0x202220,b'\xa5'*4)
    h.write(call.pose_symbols['pose'],bytes(call.pose_size))
    select_target(h,call.pose_symbols,0,coc_um=0)  # ordinary saved target until a test selects H
    calls.clear()
    return call,calls,h,position


@pytest.mark.parametrize('mapping',['captured'],indirect=True)
@pytest.mark.parametrize('pose_input',[(0,0,25),(1,0,25),(0,1,28),(1,1,28)],indirect=True)
@pytest.mark.parametrize('scalar',[300,1000,1500,2000,2500,3500,5000,65535])
def test_position_body_joins_saved_mm_native_mapping_and_reference_submission(pose_input,scalar):
    call,calls,h,position=pose_input
    direction,iris,context=struct.unpack('<III',h.read(0x20300c,12))
    assert call('FM_FocusPreset_context')==1
    assert call('FM_FocusPreset_position')==position
    aimed=call('FM_FocusPreset_aim',scalar)
    assert aimed!=-32768 and call('FM_FocusPreset_positionMatches',position)==1
    assert call('snap_bound_position',aimed)==aimed
    assert call('FM_FocusPreset_move',position,aimed,4,0x202220)==1
    assert struct.unpack('<i',h.read(0x202220,4))[0]==17
    submission=[event for event in calls if event[0]=='pose-submit']
    assert len(submission)==1
    expected,reference=submission[0][1:]
    assert expected[0]==1 and expected[2:]==(position,direction,iris,context)
    assert call('lens_resolve_reference_focus_target',reference,aimed,direction,iris,context)==aimed
    if scalar==300:assert reference==1712 # clip request, keep configured mm
    assert struct.unpack('<i',h.read(call.pose_symbols['snap_target'],4))[0]==1000


@pytest.mark.parametrize('mapping',['captured'],indirect=True)
@pytest.mark.parametrize('mutation',range(1,6))
def test_position_body_refuses_frame_change_during_aim_without_submission(pose_input,mutation):
    call,calls,h,position=pose_input
    assert call('FM_FocusPreset_position')==position
    h.write(0x203043,bytes([mutation,1]))
    assert call('FM_FocusPreset_aim',1000)==-32768
    h.write(0x203043,b'\0\0')
    assert call('FM_FocusPreset_positionMatches',position)==0
    assert call('FM_FocusPreset_move',position,position,4,0x202220)==0
    assert h.read(0x202220,4)==b'\xa5'*4
    assert not any(event[0]=='pose-submit' for event in calls)


@pytest.mark.parametrize('mapping',['captured'],indirect=True)
@pytest.mark.parametrize('direction',[0,1])
def test_position_body_captures_the_presnap_frame_after_position_and_direction_change(pose_input,direction):
    call,calls,h,position=pose_input
    captured=reference_position(call,100,direction)
    # The currently accepted frame differs; capture uses the engine's saved
    # physical position/direction, not the most recently arrived position.
    h.write(0x203008,struct.pack('<iI',position+20,1-direction))
    assert call('FM_FocusPreset_savedTarget',captured,direction,0x202220)==1
    scalar=struct.unpack('<I',h.read(0x202220,4))[0]
    assert call('FM_FocusScale_referenceToScalar',100,0x202220)==1
    assert struct.unpack('<I',h.read(0x202220,4))[0]==scalar


@pytest.mark.parametrize('mapping',['captured'],indirect=True)
@pytest.mark.parametrize('mutation',[1,4,5,6])
def test_position_body_capture_refuses_calibration_or_window_change_without_output(pose_input,mutation):
    call,calls,h,position=pose_input
    h.write(0x203043,bytes([mutation,2]))
    assert call('FM_FocusPreset_savedTarget',position,1,0x202220)==0
    assert h.read(0x202220,4)==b'\xa5'*4


@pytest.mark.parametrize('mapping',['captured'],indirect=True)
@pytest.mark.parametrize('mode,task',[(0,1),(1,1),(4,1),(5,1),(6,1),(9,1),(10,1),(12,1),(14,1),(3,0),(3,0x41)])
def test_position_body_refuses_other_modes_and_tasks_without_writing(pose_input,mode,task):
    call,calls,h,position=pose_input
    h.write(0x11cf044,bytes([mode]));h.write(0x203040,bytes([task]))
    before=h.read(call.pose_symbols['pose'],call.pose_size)
    assert call('FM_FocusPreset_context')==0
    assert call('FM_FocusPreset_position')==-32768
    assert call('FM_FocusPreset_aim',1000)==-32768
    assert call('FM_FocusPreset_positionMatches',position)==0
    assert call('FM_FocusPreset_savedTarget',position,1,0x202220)==0
    assert call('FM_FocusPreset_move',position,position,4,0x202220)==0
    assert h.read(call.pose_symbols['pose'],call.pose_size)==before
    assert h.read(0x202220,4)==b'\xa5'*4 and not calls


@pytest.mark.parametrize('mapping',['captured'],indirect=True)
@pytest.mark.parametrize('offset,value',[(0,2),(8,201),(12,0),(16,1),(20,26)])
def test_position_body_move_rechecks_the_frame_after_aim(pose_input,offset,value):
    call,calls,h,position=pose_input
    assert call('FM_FocusPreset_position')==position
    aimed=call('FM_FocusPreset_aim',1000)
    assert aimed!=-32768
    h.write(0x203000+offset,struct.pack('<I',value))
    assert call('FM_FocusPreset_move',position,aimed,4,0x202220)==0
    assert h.read(0x202220,4)==b'\xa5'*4
    assert not any(event[0]=='pose-submit' for event in calls)


@pytest.mark.parametrize('mapping',['captured'],indirect=True)
@pytest.mark.parametrize('frame_available,target_available',[(0,1),(1,0),(0,0)])
def test_position_body_refuses_missing_position_or_uncertified_window(pose_input,frame_available,target_available):
    call,calls,h,position=pose_input
    h.write(0x203041,bytes([frame_available,target_available]))
    assert call('FM_FocusPreset_position')==-32768
    assert call('FM_FocusPreset_positionMatches',position)==0
    assert call('FM_FocusPreset_aim',1000)==-32768
    assert call('FM_FocusPreset_savedTarget',position,1,0x202220)==0
    assert call('FM_FocusPreset_move',position,position,4,0x202220)==0
    assert h.read(0x202220,4)==b'\xa5'*4
    assert not any(event[0]=='pose-submit' for event in calls)


@pytest.mark.parametrize('mapping',['captured'],indirect=True)
def test_position_body_keeps_measured_direction_paired_with_the_start_during_background_changes(pose_input):
    call,calls,h,position=pose_input
    assert call('FM_FocusPreset_position')==position
    assert call('FM_FocusPreset_measuredDirection')==1
    h.write(0x20300c,struct.pack('<I',0))
    assert call('FM_FocusPreset_direction')==0 # diagnostic live direction
    assert call('FM_FocusPreset_measuredDirection')==1 # saved position's frame
    assert call('FM_FocusPreset_positionMatches',position)==0
    h.write(0x20300c,struct.pack('<I',1))
    assert call('FM_FocusPreset_positionMatches',position)==1
    assert call('FM_FocusPreset_measuredDirection')==1


def select_target(h,symbols,hyperfocal,once=0,coc_um=20):
    for name,value in (('snap_hyperfocal',hyperfocal),('snap_hyperfocal_once',once),('snap_coc_um',coc_um)):
        h.write(symbols[name],struct.pack('<I',value))


def seed_hyperfocal_optics(h,symbols):
    # Explicit native optical inputs and display snapshots. Position/frame
    # publication remains the existing fixture; conversion/math code is real.
    h.write(0x109b214,struct.pack('<I',0x205000))
    h.write(0x205000,bytes(4));h.write(0x2051da,struct.pack('<H',560))
    h.write(0x109b210,struct.pack('<I',0x206000))
    h.write(0x20e3f1,b'\1')
    h.write(0x11e4264,struct.pack('<H',230))
    h.write(0x216b7d5,b'\0');h.write(0x11cf4d1,b'\1')
    h.write(0x11cf4d3,bytes(4))
    select_target(h,symbols,1)


@pytest.mark.parametrize('mapping',['captured'],indirect=True)
def test_native_hyperfocal_body_and_pose_retain_geometry_with_the_reference_request(pose_input):
    call,calls,h,position=pose_input
    seed_hyperfocal_optics(h,call.pose_symbols)
    assert call('FM_FocusPreset_hyperfocalTarget',0x202220)==1
    target=struct.unpack('<I',h.read(0x202220,4))[0]
    assert target==4747
    assert call('FM_FocusPreset_position')==position
    aimed=call('FM_FocusPreset_aim',target)
    assert aimed!=-32768 and call('FM_FocusPreset_positionMatches',position)==1
    calls.clear()
    assert call('FM_FocusPreset_move',position,aimed,4,0x202220)==1
    assert any(event[0]=='pose-geometry' and event[1] for event in calls)
    assert struct.unpack('<i',h.read(0x202220,4))[0]==17


@pytest.mark.parametrize('mapping',['captured'],indirect=True)
@pytest.mark.parametrize('change',['focal','aperture','coc','error','unavailable','pointer'])
def test_native_position_body_refuses_changed_optics_after_hyperfocal_aim(pose_input,change):
    call,calls,h,position=pose_input
    seed_hyperfocal_optics(h,call.pose_symbols)
    assert call('FM_FocusPreset_position')==position
    aimed=call('FM_FocusPreset_aim',4747)
    assert aimed!=-32768
    if change=='focal':h.write(0x11e4264,struct.pack('<H',550))
    elif change=='aperture':h.write(0x2051da,struct.pack('<H',800))
    elif change=='coc':h.write(call.pose_symbols['snap_coc_um'],struct.pack('<I',30))
    elif change=='error':h.write(0x11cf4d4,b'\1')
    elif change=='unavailable':h.write(0x216b7d5,b'\1')
    else:h.write(0x109b214,struct.pack('<I',0x205100))
    calls.clear();h.write(0x202220,b'\xa5'*4)
    assert call('FM_FocusPreset_positionMatches',position)==0
    assert call('FM_FocusPreset_move',position,aimed,4,0x202220)==0
    assert h.read(0x202220,4)==b'\xa5'*4
    assert not any(event[0]=='pose-submit' for event in calls)


@pytest.mark.parametrize('mapping',['captured'],indirect=True)
def test_native_hyperfocal_body_is_read_only_outside_ui_task_and_refuses_missing_lens(pose_input):
    call,_,h,_=pose_input
    seed_hyperfocal_optics(h,call.pose_symbols)
    h.write(0x203040,b'\x41')  # render-like caller; no UI1-only action
    assert call('FM_FocusPreset_hyperfocalTarget',0x202220)==1
    assert struct.unpack('<I',h.read(0x202220,4))[0]==4747
    for address in (0x11cf4d1,0x20e3f1):
        h.write(address,b'\0');h.write(0x202220,b'\xa5'*4)
        assert call('FM_FocusPreset_hyperfocalTarget',0x202220)==0
        assert h.read(0x202220,4)==b'\xa5'*4
        h.write(address,b'\1')


@pytest.mark.parametrize('mapping',['captured'],indirect=True)
@pytest.mark.parametrize('hyper',[0,1])
def test_native_position_refresh_requires_a_new_aim_before_submission(pose_input,hyper):
    call,calls,h,position=pose_input
    if hyper:seed_hyperfocal_optics(h,call.pose_symbols)
    target=4747 if hyper else 1000
    assert call('FM_FocusPreset_position')==position
    aimed=call('FM_FocusPreset_aim',target)
    assert aimed!=-32768
    assert call('FM_FocusPreset_position')==position
    if hyper:
        h.write(0x2051da,struct.pack('<H',800))
        target=3330
    calls.clear();h.write(0x202220,b'\xa5'*4)
    assert call('FM_FocusPreset_move',position,aimed,4,0x202220)==0
    assert h.read(0x202220,4)==b'\xa5'*4
    assert not any(event[0]=='pose-submit' for event in calls)
    aimed=call('FM_FocusPreset_aim',target)
    assert aimed!=-32768
    assert call('FM_FocusPreset_move',position,aimed,4,0x202220)==1
