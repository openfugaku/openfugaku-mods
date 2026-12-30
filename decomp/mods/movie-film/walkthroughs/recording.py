"""A saved monochrome movie and F-Log OFF/ON/OFF through native controls."""
from tools.walkthroughs.card_json import card_json
from hashlib import sha256
from io import BytesIO
from pathlib import Path
import re
import subprocess
import struct
import numpy as np
from PIL import Image,ImageChops
from fujimod.walkthroughs import ref,walkthrough
from tools.emulator.prepare.card import CardFiles
from tools.walkthroughs.navigation import menu_key,select_value
from tools.walkthroughs.films.effects import recording_thumbnail
from .choices import prepared
from .helpers import SETTING,recording,choose,movie,monochrome_choice,stills,thumbnail,color_std
from tools.walkthroughs.films.selection import selected_film
from tools.walkthroughs.movies import avc_state,saved_movie


def _paths(entries):
    for entry in entries:
        if entry['kind']=='directory':yield from _paths(entry['children'])
        elif entry['path'].lower().endswith('.mov'):yield entry['path']


def _assert_f_log_bank(camera,guide):
    directory=Path(__file__).resolve().parents[2]/'lib/development/exr2/movie-log'
    fields=[tuple(int(value,16) for value in row) for row in re.findall(
        r'\{0x([0-9a-f]+)U, 0x([0-9a-f]+)U, 0x([0-9a-f]+)U\}',
        (directory/'profile.generated.h').read_text())]
    fields += [(int(row['offset'],0),int(row['mask'],0),row['value'])
               for row in card_json((directory/'processing.json').read_text())['fields']]
    assert len(fields)>40,'Incomplete F-Log profile oracle'
    bank,=card_json(camera.board.native.device_states('exr2-isp-parameters'))
    differences={hex(offset):dict(actual=bank['words'][offset//4]&mask,expected=value)
                 for offset,mask,value in fields if bank['words'][offset//4]&mask!=value}
    guide.report['f_log_profile_differences']=differences
    assert not differences,'F-Log processing bank differs from its profile'


def _maker_short_tags(exif):
    maker=exif.get_ifd(0x8769).get(0x927c,b'')
    assert maker[:8]==b'FUJIFILM','Captured file lacks native Fuji MakerNote'
    offset=struct.unpack_from('<I',maker,8)[0]
    assert offset<=len(maker)-2
    count=struct.unpack_from('<H',maker,offset)[0]
    assert count<=512 and offset+2+count*12<=len(maker)
    result={}
    for index in range(count):
        tag,kind,length,value=struct.unpack_from('<HHII',maker,offset+2+index*12)
        if kind==3 and length==1:
            result[tag]=value&0xffff
    return result


def _assert_photo_film(image,expected_film):
    tags=_maker_short_tags(image.getexif())
    if expected_film==7:
        assert 0x1401 not in tags,tags
        assert tags.get(0x1003)==0x300,tags
        red,green,blue=image.convert('RGB').split()
        assert ImageChops.difference(red,green).getextrema()==(0,0)
        assert ImageChops.difference(green,blue).getextrema()==(0,0)
    else:
        assert tags.get(0x1401)=={0:0,1:288,3:512,11:1280,12:1281,13:1536}[expected_film],tags


@walkthrough('Record with the movie film',start_from=prepared,role='hero',feature='movie_film',hero=SETTING)
def recorded_movie(camera,guide):
    # MONOCHROME's place in the picker follows the film catalog, which card
    # films and added films extend; its still value is the stock one.
    choice,monochrome,label=monochrome_choice(camera)
    choose(camera,guide,choice)
    card=CardFiles.for_board(camera.board)
    camera.wait_until(lambda:not card.state()['busy'],'drained SD before recording')
    before=set(_paths(card.tree()['entries']))
    reference=movie(camera,guide,monochrome,label)
    frames=avc_state(camera)['frames']
    with guide.step('Record thirty monochrome frames'):
        camera.wait_until(lambda:avc_state(camera)['frames']>=frames+30,'thirty recorded movie frames',seconds=30)
        assert recording(camera),'Movie recording ended before stop'
        reference=thumbnail(camera)
        assert color_std(camera,reference)<3
        visible_reference=reference[camera._movie_film_visible].mean(axis=1)
    with guide.step('Press the movie-record button to stop'):
        with guide.action(),camera.movie_record_input():
            camera._record_key_contact('movie_record_button')
        camera.wait_until(saved_movie(camera,frozenset(before),30),
                          'native movie stop',seconds=45)
        camera.wait_until(lambda:not card.state()['busy'],'drained saved movie')
    tree=card.tree()
    path,=set(_paths(tree['entries']))-before
    raw=card.read(path,revision=tree['revision'])
    artifact=camera.output/'recorded.mov'
    artifact.write_bytes(raw)
    probe=card_json(subprocess.run(['ffprobe','-v','error','-count_frames','-show_entries',
        'stream=codec_type,codec_name,width,height,nb_read_frames','-of','json',str(artifact)],
        check=True,capture_output=True,text=True).stdout)
    stream,=(s for s in probe['streams'] if s['codec_type']=='video')
    assert stream['codec_name']=='h264' and int(stream['nb_read_frames'])>=30
    assert (stream['width'],stream['height'])==(1920,1080)
    decoded=subprocess.run(['ffmpeg','-nostdin','-v','error','-xerror','-err_detect','explode',
        '-i',str(artifact),'-map','0:v:0','-vf','scale=48:32','-pix_fmt','rgb24',
        '-fps_mode','passthrough','-f','rawvideo','-'],check=True,capture_output=True).stdout
    frames=np.frombuffer(decoded,np.uint8).reshape(-1,32,48,3).astype(float)
    assert len(frames)==int(stream['nb_read_frames'])
    assert float(frames.std(axis=3).mean())<3,'Saved movie lost the monochrome look'
    assert float(frames[-1].std())>12,'Saved movie is flat'
    # LCD chrome covers unused main-buffer rows, and its crop differs from
    # the encoded raster. Compare scene tones without treating those rows as video.
    quantiles=(.1,.25,.5,.75,.9)
    difference=float(np.abs(np.quantile(frames[-1].mean(axis=2),quantiles)
                            -np.quantile(visible_reference,quantiles)).mean())
    assert difference<15,('Recorded movie tones differ from selected live look',difference)
    Image.fromarray(frames[-1].astype(np.uint8)).save(camera.output/'movie-last-frame.png')
    guide.report['movie_film_recording']=dict(path=path,sha256=sha256(raw).hexdigest(),
        bytes=len(raw),decoded_frames=len(frames),luma_quantile_difference=difference,stream=stream)
    stills(camera)
    with guide.step('View the unchanged stills look'):
        assert selected_film(camera)!=monochrome
        assert float(recording_thumbnail(camera).std(axis=2).mean())>3


@walkthrough('Record the movie film with F-Log OFF',start_from=prepared)
def f_log_baseline(camera,guide):
    assert 'f_log_recording_item' in camera.symbols,'This interaction guide requires F-Log'
    assert camera.word('f_log_enabled')==0
    choice,monochrome,_=monochrome_choice(camera)
    choose(camera,guide,choice)
    movie(camera,guide,monochrome,'MONOCHROME')
    stills(camera)


@walkthrough('Keep the movie film fixed during recording',start_from=f_log_baseline)
def recording_locked(camera,guide):
    movie(camera,guide,monochrome_choice(camera)[1],'MONOCHROME')
    preference=bytes(camera.board.read_memory(camera.symbols['movie_film_preferences'],64,0))
    frames=avc_state(camera)['frames']
    with guide.step('Press MENU/OK while recording'):
        # Remote MENU intentionally refuses this UI category. Press its checked
        # physical contacts so stock scanning, rather than remote readiness,
        # decides whether the recording UI accepts the key.
        control='menu_ok_button'
        native=camera.board.native
        with guide.action():
            camera._sample_recording(force=True)
            camera.input_index=guide.input(control,True,camera._seconds())
            native.set_position(control,'pressed')
            try:
                camera.wait_until(lambda:card_json(native.control_state())['positions'][control]=='pressed',
                                  'physical MENU contact pressed',seconds=1)
                camera.wait_until(lambda:avc_state(camera)['frames']>frames+4,'recording to continue',seconds=3)
            finally:
                native.set_position(control,'released')
                guide.input(control,False,camera._seconds())
            camera.wait_until(lambda:card_json(native.control_state())['positions'][control]=='released',
                              'physical MENU contact released',seconds=1)
        assert not camera.word(camera.symbols['menu_cursor']+camera.inventory.menu['cursor_active'])
        assert camera.word('ui_input_settings')==0x2c
        assert bytes(camera.board.read_memory(camera.symbols['movie_film_preferences'],64,0))==preference
    stills(camera)


@walkthrough('Take a color photo after recording monochrome',start_from=f_log_baseline)
def stills_after_movie(camera,guide):
    still_value=selected_film(camera)
    assert still_value==0
    with guide.step('Press the shutter to take a photo'):
        photo=camera.take_photo()
        with Image.open(BytesIO(camera.card_file(photo['path']))) as image:
            image.load()
            _assert_photo_film(image,still_value)
            rgb=np.asarray(image.convert('RGB'),dtype=float)
            color=float(rgb.std(axis=2).mean())
            assert color>5,'The movie monochrome look leaked into the saved photo'
        guide.report['stills_after_movie']=dict(film=still_value,photo=photo,color_std=color)
    assert selected_film(camera)==still_value


def _toggle_f_log(camera,guide,enabled):
    setting=ref(menu='f_log_recording_item')
    camera.open_menu_item(setting)
    with guide.step('Choose ON' if enabled else 'Choose OFF'):
        select_value(camera,enabled)
    camera.press('menu')
    with guide.step('View the movie film row'):
        rows=camera.menu()['raw_items']
        statuses=camera.menu()['item_statuses']
        key=menu_key(camera,SETTING)
        status,=[status for row,status in zip(rows,statuses) if row['value']==key]
        assert status==(2 if enabled else 0)
        assert camera.word('f_log_enabled')==enabled
        rgb=np.asarray(Image.open(BytesIO(camera.capture().png())).convert('RGB'),dtype=int)
        Image.fromarray(rgb.astype(np.uint8)).save(camera.output/'movie-menu-value.png')
        guide.report['movie_menu_palette']=dict(white_fraction=float(
            (rgb[290:336,90:675].min(axis=2)>240).mean()),
            right_edge_max=int(rgb[60:370,712:720].max()),
            pending_choice_redraw=camera.word('choice_redraw_pending'))
        assert float((rgb[290:336,90:675].min(axis=2)>240).mean())>.6, (
            'The enabled F-Log row lost its white selection')
        assert int(rgb[60:370,712:720].max())<50,'An outgoing pane remains at the right edge'
        if enabled:
            value=rgb[340:380,420:665]
            assert int((value.max(axis=2)>40).sum())>100,'Disabled film value is blank'
            assert int(np.ptp(value,axis=2).max())<4,'Disabled film value remains colored'
    def verify(camera,guide):
        shown=movie(camera,guide,0 if enabled else monochrome_choice(camera)[1],
                    'F-Log' if enabled else 'MONOCHROME')
        if enabled:
            _assert_f_log_bank(camera,guide)
            assert color_std(camera,shown)>.5,'F-Log inherited monochrome'
        else:
            assert color_std(camera,shown)<3,'F-Log OFF lost the selected film'
        stills(camera)
    camera.verify_option('f_log_recording_item',enabled,verify)


@walkthrough('F-Log overrides the saved movie film',start_from=f_log_baseline)
def f_log_on(camera,guide):
    _toggle_f_log(camera,guide,1)


@walkthrough('F-Log OFF restores the saved movie film',start_from=f_log_on)
def f_log(camera,guide):
    _toggle_f_log(camera,guide,0)
