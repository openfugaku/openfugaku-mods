"""Native movie navigation and passive processing/output observations."""
from tools.walkthroughs.card_json import card_json
import struct
from hashlib import sha256
import numpy as np
from PIL import Image
from fujimod.walkthroughs import ref
from tools.walkthroughs.navigation import select_value
from tools.emulator.prepare.card import CardFiles
from tools.walkthroughs.films.observe import film_stage_decoder, processing_film
from tools.walkthroughs.films.selection import selected_film
from tools.walkthroughs.films.visibility import offered_ids
from tools.bringup.film_observation_inputs import layout as film_layout
from tools.walkthroughs.movies import avc_state, rec_controller_idle
from tools.walkthroughs.waits import wait_focalized_ui_started
from tools.walkthroughs.films.catalog import CARD_FILES

SETTING=ref(menu='movie_film_item')
# Every film shown: a release hides some of its built-in films until HIDE FILMS shows them.
FILES={**CARD_FILES,'FUJIMOD/SETTINGS.JSN':b'{"films":{"hidden":[]}}\n'}

NEUTRAL,ETERNA=19,14 # stock film values


def recording(camera):
    """A movie records: movie mode while stock holds its REC request, which it
    releases once the movie is saved."""
    return camera.word('ui_input_settings')==0x2c and not ready(camera)


def eddc_override(camera):
    """frame_policy's EDDC flag: stock sets it while the EDDC override holds the
    REC input snapshot, and ui_restore_input_snapshot_after_eddc_override clears
    it after the whole copy. Its offset is the body's reviewed field."""
    from tools.walkthroughs.stock_settings import policy_fields
    offset=policy_fields(camera.catalog.entry['id'])['eddc_override']
    return camera.word(camera.symbols['frame_policy']+offset)


def listed_choice(camera,label):
    """The movie picker place (1-based) of the listed film named `label`.

    The picker order is the mod's own catalog order, which differs per body
    (the X70 lists Neutral 17th, the X100T earlier)."""
    from tools.walkthroughs.films.catalog import catalog
    film,=[film for film in catalog(camera).films if film.label==label]
    choice=film_choice(camera,film.value)
    assert choice is not None,('The movie picker does not list',label)
    return choice


def monochrome_choice(camera):
    """A listed monochrome film's picker place, stock value and label.

    The picker's row order comes from the mod's own catalog, where card films
    can displace the monochrome rows; read that order instead of the oracle
    catalog's, and fall back to ACROS when MONOCHROME is not listed."""
    from tools.walkthroughs.films.catalog import catalog
    films={film.label:film for film in catalog(camera).films}
    for label in ('MONOCHROME','ACROS'):
        film=films.get(label)
        if film is None:continue
        index=film_choice(camera,film.value)
        if index is not None:return index,film.value,label
    raise RuntimeError('The movie picker lists no monochrome film')


def film_choice(camera,value):
    """The movie picker's choice for a film's stock or SD card value, or None
    when it is not listed. Choice 0 is SAME AS STILLS; SD card films, hidden
    films and the build's film set change the order that follows, so a guide
    asks for a film by value, never by a picker place."""
    films=offered_ids(camera)
    return films.index(value)+1 if value in films else None


def added_film(camera):
    """(value, SETTINGS.JSN name) of a film Fujimod adds to this body: Neutral, or
    ETERNA on a body whose build leaves Neutral out (lib/films target_films.json)."""
    return (NEUTRAL,'Neutral') if film_choice(camera,NEUTRAL) is not None else (ETERNA,'Eterna')


def added_film(camera):
    """(value, SETTINGS.JSN name) of a film Fujimod adds to this body: Neutral, or
    ETERNA on a body whose build leaves Neutral out (lib/films target_films.json)."""
    return (NEUTRAL,'Neutral') if film_choice(camera,NEUTRAL) is not None else (ETERNA,'Eterna')


def added_film(camera):
    """(value, SETTINGS.JSN name) of a film Fujimod adds to this body: Neutral, or
    ETERNA on a body whose build leaves Neutral out (lib/films target_films.json)."""
    return (NEUTRAL,'Neutral') if film_choice(camera,NEUTRAL) is not None else (ETERNA,'Eterna')


def film_at(camera,choice):
    """The stock or card film value the movie picker lists at `choice` (1 or
    later): lib/films' order, which the oracle catalog's need not match once
    SD card or hidden films are listed."""
    films=offered_ids(camera)
    assert choice<=len(films),f'the movie picker lists no film at choice {choice}'
    return films[choice-1]


def thumbnail(camera):
    """Read the programmed movie main plane; its DMA source can bypass saved UI state."""
    from emulator.display import render_rgb
    from tools.walkthroughs.display import capture_display
    from tools.walkthroughs.framing.memory import main_image
    from tools.walkthroughs.scene import exposed_scene
    frame=capture_display(camera)
    assert frame is not None,'No native movie display'
    main=card_json(frame.state)['main']
    source=int(main['source'],0)
    size=(main['height']-1)*main['stride']+main['width']*2
    raw=bytes(camera.board.read_memory(source,size,0))
    rgb=render_rgb(raw,main['width'],main['height'],stride=main['stride'],
                   packing=main['packing'],matrix=main['matrix'])
    saved=main_image(camera,pixels=False)
    camera.guide.report['movie_film_main_plane']=dict(source=main['source'],
        saved_source=saved.state['source'] if saved else None,sha256=sha256(raw).hexdigest())
    Image.fromarray(rgb).save(camera.output/'movie-main-plane.png')
    visible=exposed_scene(camera,frame,card_json(frame.state))
    camera._movie_film_visible=np.asarray(Image.fromarray(visible).resize((48,32),Image.Resampling.NEAREST))
    return np.asarray(Image.fromarray(rgb).resize((48,32),Image.Resampling.BOX),dtype=float)


def color_std(camera,pixels):
    visible=camera._movie_film_visible
    assert float(visible.mean())>.2,'Movie HUD exposes too little scene'
    return float(pixels[visible].std(axis=1).mean())


def ready(camera):
    return rec_controller_idle(camera)


def stills(camera):
    # Movie live view persists after a completed recording, so the writer's
    # finish and frame count decide whether a movie still needs stopping.
    if recording(camera):
        with camera.guide.action(capture=False),camera.movie_record_input():
            camera._record_key_contact('movie_record_button')
        camera.wait_until(lambda:ready(camera),'native movie saved',seconds=45)
        card=CardFiles.for_board(camera.board)
        camera.wait_until(lambda:not card.state()['busy'],'drained saved movie')
    if camera.word(camera.symbols['menu_cursor']+camera.inventory.menu['cursor_active']):
        camera.half_press_shutter()
    # ui_restore_input_snapshot_after_eddc_override clears EDDC after the
    # whole 0x73c-byte copy; the first mode word alone is an early witness.
    camera.wait_until(lambda:ready(camera) and camera.word('ui_input_settings')!=0x2c
                      and not eddc_override(camera),
                      'idle still shooting controller')


def start_movie(camera,guide):
    # The movie-record button does nothing while any menu is open, and a menu
    # left at its list after DISP/BACK has no active stock cursor to test.
    camera.return_to_shooting()
    camera.wait_until(lambda:ready(camera),'idle shooting controller')
    wait_focalized_ui_started(camera)
    frames=avc_state(camera)['frames']
    with guide.step('Press the movie-record button'):
        with guide.action(),camera.movie_record_input():
            camera.start_movie_recording(lambda:camera.word('ui_input_settings')==0x2c
                                         and avc_state(camera)['frames']>frames,
                                         'movie-record press starts recording',10)
            camera.wait_until(lambda:recording(camera) and avc_state(camera)['frames']>frames,
                              'native movie recording',seconds=30)
            camera._capture(allow_selection_change=True)


def choose(camera,guide,index):
    stills(camera)
    with guide.step(t'Choose {SETTING.path()}'):
        camera.select_menu_item(SETTING)
    camera.open_menu_item(SETTING)
    with guide.step('SAME AS STILLS' if index==0 else f'Movie film {index}'):
        select_value(camera,index)
        assert camera.menu()['selected_item']['value']==index
    camera.press('menu')
    camera.half_press_shutter()


def movie(camera,guide,value,label):
    if camera.word('ui_input_settings')!=0x2c:
        start_movie(camera,guide)
    def selected():
        state=dict(mode=camera.word('ui_input_settings'),film=selected_film(camera),
                   page=camera.render_probe()['current_page'])
        guide.report['movie_film_mode_wait']=state
        return (state['mode']==0x2c and state['film']==value
                and recording(camera))
    camera.wait_until(selected,'selected movie film',seconds=5)
    if 'bindings_indicator_shown' in camera.symbols:
        camera.wait_until(lambda: not camera.word('bindings_indicator_shown'),'movie indicator timeout')
    preference=bytes(camera.board.read_memory(camera.symbols['movie_film_preferences'],64,0)).split(b'\0',1)[0]
    context=dict(automatic=camera.word(camera.symbols['ui_input_settings']+0xc)==1,
                 explicit_recipe=preference!=b'same_as_stills')
    processing_film(camera,**context)
    if value>=14:
        from tools.walkthroughs.films.catalog import catalog
        from tools.walkthroughs.films.choices import expected_recipe
        from tools.walkthroughs.films.observe import assert_recipe_applied
        index=next(i for i,film in enumerate(catalog(camera).films) if film.value==value)
        assert_recipe_applied(camera,expected_recipe(camera,index),**context)
    # The current sensor frame must carry the committed movie processing bank,
    # not just the menu enum or a changed RAM shadow.
    bank,=card_json(camera.board.native.device_states('exr2-isp-parameters'))
    from emulator import film_stage
    expected=[bank['words'][offset//4] for offset in film_stage.FRAME_WORDS]
    def frame_ready():
        state=card_json(camera.board.native.device_state_values('external-image-frames'))[0]['images']
        return state.get('pixels',{}).get('sensor',{}).get('film')==expected
    camera.wait_until(frame_ready,'sensor frame with the selected movie bank')
    stream=camera.board.live_preview_state()['frames']
    camera.wait_until(lambda:camera.board.live_preview_state()['frames']>stream,
                      'delivery of a new movie scene frame')
    camera._capture()
    decoder,shadow_address,shadow_size=film_stage_decoder(camera)
    shadow=decoder.registers_from_shadow(bytes(camera.board.read_memory(shadow_address,shadow_size,0)))
    guide.report['movie_film_bank']=dict(chroma=[bank['words'][offset//4]
        for offset in (0x604,0x608)],shadow_chroma=[shadow[offset] for offset in (0x604,0x608)],
        frames=camera.board.live_preview_state()['frames'])
    with guide.step(f'Record with {label}'):
        pixels=thumbnail(camera)
        guide.report['movie_film_color_std']=color_std(camera,pixels)
        assert float(pixels.std())>12,'Movie scene is empty'
        if value in (7,8,9,10):
            assert color_std(camera,pixels)<3,'Monochrome movie is colored'
        assert selected_film(camera)==value
        processing_film(camera,**context)
        guide.report.setdefault('movie_films',[]).append(dict(value=value,label=label,
            scan=[camera.word(film_layout(camera.catalog.firmware_id).options+offset) for offset in (0x108,0x114)],
            bank_sha256=sha256(struct.pack('<'+str(len(expected))+'I',*expected)).hexdigest(),
            mean=float(pixels.mean()),std=float(pixels.std())))
    return pixels
