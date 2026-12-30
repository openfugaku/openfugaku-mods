"""Native high-detail JPEG saves and durable quality identity."""
from hashlib import sha256
import json
from io import BytesIO
import struct
from PIL import Image
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.drive import CONTINUOUS, select_burst_drive
from tools.walkthroughs.fixtures import SETTINGS, card_files, sd_card_transfer, still_capture_inputs
from tools.walkthroughs.framing.outcomes import ASPECTS, apply_menu_choice, select_choice
from tools.walkthroughs.stock_settings import controller_pointer, offset, value
from tools.walkthroughs.target import built, stock_setting_row

QUALITY = stock_setting_row('ui_shooting_menu_node', 'UI_SETP_QUALITY')
SIZE_ITEM = stock_setting_row('ui_shooting_menu_node', 'UI_SETP_PIXEL')
SIZE_KEYS = (1,5,9)
SIZES = ('L','M','S')
# SHAPE & ASPECT chooses the aspect when the build has the aspect-ratio mod;
# otherwise SIZE_KEYS are stock IMAGE SIZE's 3:2 rows. The X70 and X100T
# share these keys: value = size*4 + aspect (X100T table 0xabb458).
MOD_ASPECTS = built('aspect-ratio')


def choose_aspect(camera, guide, index):
    if MOD_ASPECTS:
        apply_menu_choice(camera, guide, 'shape_aspect_item', index, ASPECTS[index].label)
        camera.return_to_shooting()


def choose_size(camera,guide,size):
    with guide.step(t'Choose {SIZE_ITEM.path()}'):
        camera.select_menu_item(SIZE_ITEM)
    camera.press('right',navigation=True)
    with guide.step(f'Choose {SIZES[size]}'):
        current=camera.menu()['selected_item']['value']
        key=SIZE_KEYS[size]
        camera.until('up' if key<current else 'down',
                     lambda menu:menu['selected_item']['value']==key,8)
    camera.press('menu')
    assert value(camera,'ea_pixel')==size


def jpeg_inspector():
    import importlib.util
    from pathlib import Path
    spec=importlib.util.spec_from_file_location('jpeg_max_inspect_jpeg',
        Path(__file__).resolve().parents[1]/'inspect_jpeg.py')
    inspector=importlib.util.module_from_spec(spec)
    spec.loader.exec_module(inspector)
    return inspector


def request_result(camera):
    address = camera.word(camera.symbols['metadata_request_state'] + 0x28)
    header = struct.unpack('<8I', camera.board.read_memory(address, 32, 0))
    channel = struct.unpack('<8I', camera.board.read_memory(address + 0xa0, 32, 0))
    count = min(header[2], 15)
    history = struct.unpack('<' + 'i' * (2 * (count + 1)),
                            camera.board.read_memory(address + 0x20, (count + 1) * 8, 0))
    return dict(address=hex(address), kind=header[3], attempt=header[2],
                width=channel[0], height=channel[1], capacity_word=hex(channel[3]),
                desired=channel[4], produced=channel[6], error=channel[7],
                history=[dict(scale=history[2*i], bytes=history[2*i+1])
                         for i in range(1, count + 1)])


def detail_scene(camera, guide, levels):
    import numpy as np
    # Explicit external sensor input: a fixed monochrome noise field, never
    # a patched capture plane or a substituted encoder/file result.
    random = np.random.default_rng(0x7070)
    lower = (256-levels)//2
    noise = random.integers(lower, lower+levels, (3264, 4896, 1), dtype=np.uint8)
    # The noise averages to a flat field at live-view scale; an 8x6
    # checkerboard of +-swing gives the shooting view visible detail
    # without a lens's vignetting.
    swing = min(lower, 32)
    rows, columns = np.indices((6, 8))
    blocks = np.where((rows+columns) % 2, swing, -swing).astype(np.int16)
    offset = np.repeat(np.repeat(blocks, 544, axis=0), 612, axis=1)[..., None]
    noise = (noise+offset).astype(np.uint8)
    rgb = np.repeat(noise, 3, axis=2).tobytes()
    camera.set_scene_rgb(4896, 3264, rgb)
    guide.report['detail_scene'] = dict(width=4896, height=3264,
        generator=(f'numpy PCG64 seed 0x7070; monochrome uniform [{lower},{lower+levels}) '
                   f'plus an 8x6 checkerboard of +-{swing}'),
        sha256=sha256(rgb).hexdigest())


def detail_capture(camera, guide, key, *, levels=192, expect_retry=False):
    camera.set_focus_mode('mf')
    camera.prepare_still_capture()
    detail_scene(camera, guide, levels)
    choose_aspect(camera, guide, 4)
    choose_size(camera, guide, 0)
    with guide.step(t'Choose {QUALITY}'):
        camera.select_menu_item(QUALITY)
    camera.open_menu_item(QUALITY)
    label = {6:'ULTRAFINE',0:'FINE',1:'NORMAL'}[key]
    with guide.step('Choose ' + label):
        select_choice(camera, key)
    camera.press('menu')
    camera.return_to_shooting()
    with guide.step('Save the high-detail L 3:2 photo'):
        assert camera.word('jpeg_max_enabled') == int(key == 6)
    try:
        photo = camera.take_photo()
    finally:
        guide.report['jpeg_request'] = request_result(camera)
        records=[]
        for i in range(512):
            values=struct.unpack('<hHIIhH7I',camera.board.read_memory(camera.symbols['record_group_object_records']+i*44,44,0))
            if not values[0]: break
            if values[2]==0x22:
                records.append(dict(frame=values[0],mode=values[3],code=values[4],base=hex(values[7]),bytes=values[8],flags=hex(values[12])))
        guide.report['output_records']=records

    data = camera.card_file(photo['path'])
    (guide.output / 'capture.jpg').write_bytes(data)
    with Image.open(BytesIO(data)) as image:
        image.load()
        assert image.size == (4896,3264), image.size
        assert set(image.quantization) == {0,1}
        if key == 6:
            values = [value for table in image.quantization.values() for value in table]
            if expect_retry:
                assert max(values) > 1
            else:
                assert set(values) == {1}
            maker = image.getexif().get_ifd(0x8769).get(0x927c)
            assert isinstance(maker,bytes) and b'ULTRA  \0' in maker
        guide.report['jpeg_file'] = dict(path=photo['path'],bytes=len(data),
            sha256=sha256(data).hexdigest(),dimensions=list(image.size),
            max_quantizer=max(max(table) for table in image.quantization.values()))
    request=guide.report['jpeg_request']
    assert request['kind'] == 1 and request['error'] == 0, request
    assert 0 < request['produced'] <= request['desired'], request
    if key == 6:
        assert (request['attempt'] > 1 if expect_retry else request['attempt'] == 1), request
        assert 0 < request['desired'] < 33786368, request
        assert len(data) <= 33786368, len(data)
        assert len(data) > 12000000, 'Scene must exceed the old stock-sized JPEG budget'
        guide.report['output_allocation'] = dict(
            bytes=camera.word('jpeg_output_reserved'),base=hex(camera.word('jpeg_output_base')),
            owner=camera.word('jpeg_output_owner'))
        assert guide.report['output_allocation']['bytes'] == 33786368
        offset=(int(request['capacity_word'],16)&0x3fffffff) - (camera.word('jpeg_output_base')&0x3fffffff)
        assert offset + request['desired'] + 64 <= 33786368, (offset,request)
    camera.enter_playback(photo)
    with guide.step('View the saved ' + label + ' photo'):
        assert camera.word('jpeg_ultra_fine_playback') == int(key == 6)
    camera.show_photo_information()
    with guide.step('View ' + label + ' photo information'):
        assert camera.word('jpeg_ultra_fine_playback') == int(key == 6)


@still_capture_inputs
@walkthrough('Save a high-detail L 3:2 ULTRAFINE JPEG without a coarser retry')
def full_detail(camera, guide):
    detail_capture(camera,guide,6,levels=32)


@still_capture_inputs
@walkthrough('Save an over-capacity noise scene through the stock retry without a failed shot')
def capacity_retry(camera,guide):
    detail_capture(camera,guide,6,expect_retry=True)


@still_capture_inputs
@walkthrough('Keep the high-detail FINE JPEG identical to stock')
def fine_detail(camera, guide):
    detail_capture(camera,guide,0)


@still_capture_inputs
@walkthrough('Keep the high-detail NORMAL JPEG identical to stock')
def normal_detail(camera, guide):
    detail_capture(camera,guide,1)


@still_capture_inputs
@walkthrough('Read saved ULTRAFINE identity after selecting FINE for shooting')
def saved_identity(camera, guide):
    import importlib.util
    from pathlib import Path
    spec = importlib.util.spec_from_file_location('ultra_file_inspector',
        Path(__file__).resolve().parents[1] / 'inspect_jpeg.py')
    inspector = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(inspector)
    camera.set_focus_mode('mf')
    camera.prepare_still_capture()
    choose_aspect(camera, guide, 1)
    choose_size(camera, guide, 2)
    with guide.step(t'Choose {QUALITY}'):
        camera.select_menu_item(QUALITY)
    camera.open_menu_item(QUALITY)
    with guide.step('Choose ULTRAFINE'):
        select_choice(camera, 6)
    camera.press('menu')
    camera.return_to_shooting()
    photo = camera.take_photo()
    data = camera.card_file(photo['path'])
    (guide.output / 'ultra.jpg').write_bytes(data)
    with Image.open(BytesIO(data)) as image:
        image.load()
        assert inspector.fujifilm_quality(image) == 'ULTRA'
    camera.select_menu_item(QUALITY)
    camera.open_menu_item(QUALITY)
    select_choice(camera, 0)
    camera.press('menu')
    assert camera.word('jpeg_max_value') == 0
    for _ in range(4):
        if not camera.word(camera.symbols['menu_cursor'] + camera.inventory.menu['cursor_active']):
            break
        camera.press('back', navigation=True)
    assert camera.session.state['ui']['mode'] == 3
    assert not camera.word(camera.symbols['menu_cursor'] + camera.inventory.menu['cursor_active'])
    assert camera.word('jpeg_max_enabled') == 0
    camera.enter_playback(photo)
    with guide.step('View saved ULTRAFINE'):
        assert camera.word('jpeg_ultra_fine_playback') == 1
    camera.show_photo_information()
    with guide.step('Read ULTRAFINE information'):
        assert camera.word('jpeg_ultra_fine_playback') == 1


def choose_quality(camera, guide, key):
    with guide.step(t'Choose {QUALITY}'):
        camera.select_menu_item(QUALITY)
    camera.open_menu_item(QUALITY)
    with guide.step('Choose ' + {0:'FINE',2:'FINE+RAW',4:'RAW',
                                6:'ULTRAFINE',7:'ULTRAFINE+RAW'}[key]):
        select_choice(camera,key)
    camera.press('menu')
    camera.return_to_shooting()


@still_capture_inputs
@walkthrough('Prepare native continuous ULTRAFINE capture')
def prepare_burst(camera,guide):
    camera.set_focus_mode('mf')
    camera.prepare_still_capture()
    choose_size(camera,guide,2)
    choose_quality(camera,guide,6)
    assert select_burst_drive(camera,guide,rate=5)['value'] == 5
    assert value(camera,'cont_mode') == CONTINUOUS
    with guide.step('Ready for an ULTRAFINE burst'):
        assert camera.word('jpeg_max_enabled') == 1


@still_capture_inputs
@walkthrough('Save two ULTRAFINE burst frames with separate output allocations',start_from=prepare_burst)
def burst(camera,guide):
    with guide.step('Hold the shutter for a two-frame burst'):
        pass
    before=camera.word('jpeg_max_encodes')
    photo=camera.take_photo(expected_count=2,hold_frames=2)
    assert len(photo['photos']) >= 2
    assert camera.word('jpeg_max_encodes') >= before+len(photo['photos'])
    assert camera.word('jpeg_output_reserved') == 33786368
    for index,saved in enumerate(photo['photos']):
        data=camera.card_file(saved['path'])
        (guide.output / f'burst-{index+1}.jpg').write_bytes(data)
        with Image.open(BytesIO(data)) as image:
            image.load()
            assert image.size == (2496,1664)
            assert all(value == 1 for table in image.quantization.values() for value in table)
    camera.enter_playback(photo)
    with guide.step('View the second saved ULTRAFINE burst photo'):
        assert camera.word('jpeg_ultra_fine_playback') == 1


@still_capture_inputs
@walkthrough('Prepare native FINE+RAW capture')
def prepare_raw_pair(camera,guide):
    camera.set_focus_mode('mf')
    camera.prepare_still_capture()
    detail_scene(camera,guide,4)
    choose_size(camera,guide,2)
    choose_quality(camera,guide,2)
    with guide.step('Ready for FINE+RAW'):
        assert camera.word('jpeg_max_enabled') == 0


@still_capture_inputs
@walkthrough('Save stock FINE+RAW reference and record its RAF preview tables',start_from=prepare_raw_pair)
def raw_pair(camera,guide):
    with guide.step('Save a JPEG and RAF pair'):
        pass
    photo=camera.take_photo()
    jpeg=camera.card_file(photo['path'])
    raw=camera.card_file(photo['path'].rsplit('.',1)[0]+'.RAF')
    assert raw.startswith(b'FUJIFILMCCD-RAW ')
    assert len(raw) >= 32909312
    inspector=jpeg_inspector()
    preview=inspector.embedded_preview(raw)
    with Image.open(BytesIO(jpeg)) as image:
        image.load()
        assert image.size == (2496,1664)
        maker=image.getexif().get_ifd(0x8769).get(0x927c)
        assert isinstance(maker,bytes) and b'FINE' in maker and b'ULTRA' not in maker
    with Image.open(BytesIO(preview)) as image:
        image.load()
        assert image.size==(1920,1280),image.size
        preview_tables=inspector.quantization_tables(image)
        assert set(preview_tables)=={0,1}
        assert not inspector.is_all_ones(preview_tables)
    camera.jpeg_max_stock_preview_tables=preview_tables
    (guide.output/'stock-fine-raw-preview.jpg').write_bytes(preview)
    guide.report['raw_file']=dict(bytes=len(raw),sha256=sha256(raw).hexdigest())
    guide.report['preview_tables']={str(key):dict(min=min(table),max=max(table))
                                   for key,table in preview_tables.items()}
    with guide.step('Keep stock FINE+RAW selected'):
        assert camera.word('jpeg_max_enabled')==0
        assert value(camera,'quality')==1
        assert value(camera,'ccd_raw')==2


def remaining_count(camera):
    # Read the same selected row as record_selected_capture_summary_count.
    stock=next(row['stock_symbols'] for row in camera.inventory.manifest['availability']
               if row['name']=='jpeg-max')
    controller=int(stock['record_controller_state']['address'],16)
    # The controller's settings copy keeps ui_input_settings offsets.
    settings=controller_pointer(camera,controller,'settings')
    work=controller_pointer(camera,controller,'work')
    state=camera.word(settings+offset(camera,'ccd_raw'))
    operation=camera.word(settings+offset(camera,'media_write'))
    if state==2:
        state={2:1,3:0}.get(operation,state)
    if state==1:
        return camera.word(work+8)
    selector=camera.word(settings+offset(camera,'ea_pixel'))
    mode=camera.word(settings+offset(camera,'quality'))
    option=camera.word(settings+offset(camera,'aspect'))
    table=int(stock['record_capture_window_input_rows']['address'],16)
    for index in range(47):
        row=struct.unpack('<3I',camera.board.read_memory(table+28*index,12,0))
        if row==(selector,mode,option):
            return camera.word(work+8+index*4)
    raise AssertionError(('Missing native capture-count row',selector,mode,option))


@walkthrough('Compare remaining shots for FINE, ULTRAFINE and RAW')
def remaining(camera,guide):
    camera.set_focus_mode('mf')
    choose_aspect(camera,guide,4)
    choose_size(camera,guide,0)
    counts=[]
    for key,label in ((0,'FINE'),(6,'ULTRAFINE'),(4,'RAW'),(0,'FINE restored')):
        choose_quality(camera,guide,key)
        with guide.step('Remaining shots: '+label):
            count=remaining_count(camera)
            assert count>0,(label,count)
            counts.append(dict(quality=label,count=count))
            guide.report['remaining_shots']=counts
            if key==6:
                extent=camera.word('jpeg_remaining_extent')
                assert 33786368<=extent<33786368+65536,extent
                guide.report['remaining_extent']=extent
    assert counts[0]['count']==counts[3]['count'],counts
    assert counts[1]['count']<counts[0]['count'],counts


@still_capture_inputs
@walkthrough('Save ULTRAFINE+RAW with its stock RAF preview and ULTRA JPEG',start_from=raw_pair)
def ultra_fine_raw_capture(camera,guide):
    camera.half_press_shutter()
    inspector=jpeg_inspector()
    stock_preview_tables=getattr(camera,'jpeg_max_stock_preview_tables',None)
    assert stock_preview_tables is not None,'Missing stock FINE+RAW RAF preview reference'
    stock_count=remaining_count(camera)
    choose_quality(camera,guide,7)
    count=remaining_count(camera)
    with guide.step('ULTRAFINE+RAW remaining shots are lower than FINE+RAW'):
        assert stock_count>0 and count>0
        assert count<stock_count,(stock_count,count)
        guide.report['remaining_shots_comparison']={
            'FINE+RAW':stock_count,'ULTRAFINE+RAW':count}
    with guide.step('Apply ULTRAFINE+RAW'):
        assert camera.word('jpeg_max_enabled')==1
        assert camera.word('jpeg_max_value')==7
        assert value(camera,'quality')==1
        assert value(camera,'ccd_raw')==2
    photo=camera.take_photo()
    jpeg=camera.card_file(photo['path'])
    raw=camera.card_file(photo['path'].rsplit('.',1)[0]+'.RAF')
    assert raw.startswith(b'FUJIFILMCCD-RAW ')
    assert len(raw)>=32909312
    ultra_preview=inspector.embedded_preview(raw)
    with Image.open(BytesIO(ultra_preview)) as image:
        image.load()
        assert image.size==(1920,1280),image.size
        ultra_preview_tables=inspector.quantization_tables(image)
        assert ultra_preview_tables==stock_preview_tables
        assert not inspector.is_all_ones(ultra_preview_tables)
    with Image.open(BytesIO(jpeg)) as image:
        image.load()
        assert image.size==(2496,1664),image.size
        assert inspector.fujifilm_quality(image)=='ULTRA'
        ultra_jpeg_tables=inspector.quantization_tables(image)
        assert inspector.is_all_ones(ultra_jpeg_tables)
        maker=image.getexif().get_ifd(0x8769).get(0x927c)
        assert isinstance(maker,bytes) and b'ULTRA  \0' in maker
    (guide.output/'ultra-fine-raw.jpg').write_bytes(jpeg)
    (guide.output/'ultra-fine-raw-preview.jpg').write_bytes(ultra_preview)
    guide.report['stock_preview_table_match']=True
    guide.report['stock_preview_tables']={str(key):dict(min=min(table),max=max(table))
                                           for key,table in stock_preview_tables.items()}
    guide.report['raw_file']=dict(bytes=len(raw),sha256=sha256(raw).hexdigest())
    guide.report['ultra_preview_tables']={str(key):dict(min=min(table),max=max(table))
                                           for key,table in ultra_preview_tables.items()}
    guide.report['jpeg_tables']={str(key):dict(min=min(table),max=max(table))
                                 for key,table in ultra_jpeg_tables.items()}
    guide.report['jpeg_file']=dict(bytes=len(jpeg),quality='ULTRA',dimensions=[2496,1664])
    camera.enter_playback(photo)
    with guide.step('View the ULTRAFINE+RAW JPEG'):
        assert camera.word('jpeg_ultra_fine_playback')==1


RAW_BURST_FRAMES = 6
# About 12 MB/s through the SD host's 4 KiB SDMA boundaries: the burst
# produces ULTRAFINE+RAW pairs several times faster than the SD card
# drains them, so pending writes back up behind the shutter.
RAW_BURST_SD_CARD_TICKS = 4000


@still_capture_inputs
@sd_card_transfer(RAW_BURST_SD_CARD_TICKS)
@walkthrough('Prepare a long ULTRAFINE+RAW burst of a high-detail L 3:2 scene')
def prepare_raw_burst(camera,guide):
    prepare_long_raw_burst(camera,guide)


def prepare_long_raw_burst(camera,guide):
    camera.set_focus_mode('mf')
    camera.prepare_still_capture()
    # The burst's pairs of this scene stay inside the virtual SD card's
    # nonzero sector bound; each JPEG still exceeds stock FINE's budget.
    detail_scene(camera,guide,32)
    choose_aspect(camera,guide,4)
    choose_size(camera,guide,0)
    choose_quality(camera,guide,7)
    drive=select_burst_drive(camera,guide)
    drive=select_burst_drive(camera,guide,rate=max(drive['rates']))
    guide.report['burst_drive']=dict(value=drive['value'],rates=drive['rates'])
    assert value(camera,'cont_mode') == CONTINUOUS
    with guide.step('Ready for a long burst'):
        assert camera.word('jpeg_max_enabled') == 1
        assert value(camera,'ccd_raw') == 2


def held_output_records(camera):
    """Live 0x15/0x2c/0x2d RAW, 0x1a/0x1b color and 0x22 JPEG/preview allocations.

    The still passes' effect arena is not one of them: on the X70 it leases
    one main JPEG (0x22) slot, and keeps it across a burst's frames until the
    next single shot or leaving REC (lib/effect-arena)."""
    arena=camera.word('x70_effect_arena') & 0x3fffffff if 'x70_effect_arena' in camera.symbols else 0
    rows=[]
    for i in range(512):
        values=struct.unpack('<hHIIhH7I',camera.board.read_memory(camera.symbols['record_group_object_records']+i*44,44,0))
        if not values[0]: break
        if values[2] == 0x22 and arena and values[7] & 0x3fffffff == arena:
            continue
        if values[4] > 0 and values[2] in (0x15,0x2c,0x2d,0x1a,0x1b,0x22):
            rows.append(dict(frame=values[0],group=hex(values[2]),mode=values[3],base=hex(values[7]),bytes=values[8]))
    return rows


@still_capture_inputs
@sd_card_transfer(RAW_BURST_SD_CARD_TICKS)
@walkthrough('Save every frame of a long ULTRAFINE+RAW burst and return to REC',start_from=prepare_raw_burst)
def raw_burst(camera,guide):
    shoot_long_raw_burst(camera,guide)


def shoot_long_raw_burst(camera,guide):
    with guide.step(f'Hold the shutter for {RAW_BURST_FRAMES} ULTRAFINE+RAW frames'):
        pass
    before=camera.word('jpeg_max_encodes')
    photo=camera.take_photo(expected_count=2,hold_frames=RAW_BURST_FRAMES)
    saved=photo['photos']
    files=[]
    assert len(saved) >= RAW_BURST_FRAMES,len(saved)
    for row in saved:
        jpeg=camera.card_file(row['path'])
        raw=camera.card_file(row['path'].rsplit('.',1)[0]+'.RAF')
        assert raw.startswith(b'FUJIFILMCCD-RAW ') and len(raw) >= 32909312,len(raw)
        with Image.open(BytesIO(jpeg)) as image:
            image.load()
            assert image.size == (4896,3264),image.size
            maker=image.getexif().get_ifd(0x8769).get(0x927c)
            assert isinstance(maker,bytes) and b'ULTRA  \0' in maker
        files.append(dict(path=row['path'],jpeg_bytes=len(jpeg),raf_bytes=len(raw)))
    (guide.output/'burst.json').write_text(json.dumps(dict(sd_card_transfer_ticks=RAW_BURST_SD_CARD_TICKS,
                                                           files=files),indent=2)+'\n')
    assert camera.word('jpeg_max_encodes')-before >= len(saved)
    with guide.step('Every ULTRAFINE+RAW frame is on the SD card and REC is ready'):
        ui=camera.check(camera.session.state_reader(camera.board))['ui']
        assert ui['mode'] == camera.catalog.modes['record'] and not ui['busy'] and not ui['pending'],ui
        assert not held_output_records(camera),held_output_records(camera)
    camera.enter_playback(photo)
    with guide.step('View the last ULTRAFINE+RAW burst photo'):
        assert camera.word('jpeg_ultra_fine_playback') == 1


# Look passes on a high-detail scene: CLARITY with GRAIN once filled the RAF
# preview's fixed output at every stock attempt, and the camera then wrote
# neither file of the frame (lib/still-passes, RAF_PREVIEW_ATTEMPTS).
LOOK_PASSES = {'halation': {'strength': 'strong', 'color': 'warm'}, 'clarity': {'value': 5},
               'grain': {'roughness': 'strong'}}


@still_capture_inputs
@sd_card_transfer(RAW_BURST_SD_CARD_TICKS)
@card_files({SETTINGS: json.dumps(LOOK_PASSES).encode()})
@walkthrough('Prepare a long ULTRAFINE+RAW burst with HALATION, CLARITY and GRAIN')
def prepare_raw_burst_looks(camera,guide):
    prepare_long_raw_burst(camera,guide)


@still_capture_inputs
@sd_card_transfer(RAW_BURST_SD_CARD_TICKS)
@card_files({SETTINGS: json.dumps(LOOK_PASSES).encode()})
@walkthrough('Save every frame of a long ULTRAFINE+RAW burst with HALATION, CLARITY and GRAIN',
             start_from=prepare_raw_burst_looks)
def raw_burst_looks(camera,guide):
    shoot_long_raw_burst(camera,guide)
