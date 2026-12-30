"""Observe every stock display publication during retained-overlay holds.

Instruction points are passive observations at the two stock dispatcher
returns. Repeated refreshes between commits retain the same programmed windows.
No observer writes guest state or supplies display pixels.
"""
from contextlib import contextmanager
from importlib import import_module
import struct
import numpy as np
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.fixtures import card_files, hdmi_inputs, settings_loaded, still_capture_inputs
from tools.walkthroughs.build_overlay import identity_pixels


PUBLICATION_RETURN_OFFSET = 0x10
PUBLICATION_RETURN_WORD = 0xe8bd8800  # pop {fp, pc}
SCREEN_CACHE_COMPOSITOR = 0
SCREEN_CACHE_COPY = 1
SCREEN_CACHE_OFF = 2
BUILD_OVERLAY_ON = {'FUJIMOD/SETTINGS.JSN': b'{"dev_tools":{"build_overlay":true}}'}


def publication_points(camera):
    """Resolve passive commit probes from the selected image's checked wrappers."""
    points = {}
    for engine in (0, 1):
        entry = camera.symbols[f'display_apply_saved_engine{engine}']
        address = entry + PUBLICATION_RETURN_OFFSET
        word, = struct.unpack('<I', camera.board.read_memory(address, 4, 0))
        assert word == PUBLICATION_RETURN_WORD, (
            'display publication probe is not the checked wrapper return',
            engine, hex(entry), hex(address), hex(word))
        points[address] = engine
    assert len(points) == 2, ('display engine wrappers share one return probe', points)
    return points


def _graphics_sources(frame):
    return {int(plane['source'], 0) & 0x3fffffff
            for plane in frame.state.get('graphics', [])}


def _identity_fraction(rgb, mask):
    ink, expected = mask
    return float((np.abs(rgb[ink[:, 0], ink[:, 1]].astype(int) - expected).max(axis=1) < 5).mean())


def _cache_fields(camera, name):
    return struct.unpack('<15I', camera.board.read_memory(camera.symbols[name], 60, 0))


def _retained_fraction(frame, mode, source, y, x, expected, surface):
    sources = _graphics_sources(frame)
    if mode == SCREEN_CACHE_COMPOSITOR:
        assert source in sources, (surface, 'retained window absent', sources)
    else:
        assert mode == SCREEN_CACHE_COPY, (
            surface, 'retained window is not presented', mode)
    return float((np.abs(frame.rgb[y, x].astype(int) - expected).max(axis=1) < 5).mean())


def _visible_identity_candidates(camera, frame, mode, masks):
    sources = _graphics_sources(frame)
    candidates = []
    for name, live in (('note_shown_cache', False), ('note_kept_cache', True)):
        fields = _cache_fields(camera, name)
        if not fields[1]:
            continue
        source = fields[6 + fields[8]] & 0x3fffffff
        if mode == SCREEN_CACHE_COMPOSITOR and source not in sources:
            continue
        if mode == SCREEN_CACHE_COPY:
            # COPY blends the ready cache into stock's full-screen OSD, so
            # its bitmap address is intentionally absent from scanout planes.
            candidates.append(_identity_fraction(frame.rgb, masks[live]))
        elif mode == SCREEN_CACHE_COMPOSITOR and source in sources:
            candidates.append(_identity_fraction(frame.rgb, masks[live]))
    return candidates


def _assert_identity_hidden(camera, frame, mode, masks, surface):
    sources = _graphics_sources(frame)
    for name in ('note_shown_cache', 'note_kept_cache'):
        fields = _cache_fields(camera, name)
        source = fields[6 + fields[8]] & 0x3fffffff
        assert not fields[1] or source not in sources, (
            surface, 'build identity covers playback', sources)
    if mode in (SCREEN_CACHE_COPY, SCREEN_CACHE_OFF):
        fractions = {live: _identity_fraction(frame.rgb, masks[live])
                     for live in (False, True)}
        assert max(fractions.values()) < .2, (
            surface, 'build identity pixels remain in composed output', fractions)


@contextmanager
def publications(camera, guide, surface, engine=1, cache=None, hidden=False):
    board=camera.board
    points=publication_points(camera)
    masks={live:identity_pixels(camera,live=live)[:2] for live in (False,True)}
    rows=[]
    retained=None
    if cache:
        fields=struct.unpack('<15I',board.read_memory(camera.symbols[cache],60,0))
        assert fields[1] and fields[12]==1,fields
        width,height,front=fields[2],fields[3],fields[8]
        source=fields[6+front]&0x3fffffff
        bitmap=np.frombuffer(board.read_memory(source,width*height*4,0),np.uint8).reshape(height,width,4)
        y,x=np.nonzero(bitmap[:,:,0]>250)
        stride=max(1,len(x)//2000)
        x,y=x[::stride],y[::stride]
        assert len(x)>20,(cache,'missing opaque native artwork')
        retained=(source,y+fields[10],x+fields[9],bitmap[y,x,3:0:-1].astype(int))
    def observe(cpu,core,pc):
        if points[pc]!=engine:return
        frame=board.scanout(engine,diagnostics=True)
        assert frame is not None,(surface,'missing native output')
        mode=camera.word('x70_screen_cache_mode')
        assert mode in (SCREEN_CACHE_COMPOSITOR,SCREEN_CACHE_COPY,SCREEN_CACHE_OFF),(
            surface,'unknown screen-cache presentation mode',mode)
        candidates=[]
        if retained is not None:
            source,y,x,expected=retained
            fraction=_retained_fraction(frame,mode,source,y,x,expected,surface)
            assert fraction>.98,(surface,'retained artwork incomplete',fraction)
            candidates.append(fraction)
        if hidden:
            _assert_identity_hidden(camera,frame,mode,masks,surface)
            candidates=[1.0]
        elif mode != SCREEN_CACHE_OFF:
            candidates.extend(_visible_identity_candidates(camera,frame,mode,masks))
        assert candidates and max(candidates)>.98,(surface,engine,frame.state.get('graphics'),candidates)
        rows.append(dict(ticks=board.virtual_ticks,matching_fraction=max(candidates)))
    with camera.pause_menu_probes():
        board.instruction_observer=observe
        for core in (0,1):board._native.instruction_points(core,list(points))
        try:yield
        finally:
            board.instruction_observer=None
            for core in (0,1):board._native.instruction_points(core,[])
    assert len(rows)>=5,(surface,'too few real display publications',len(rows))
    guide.report.setdefault('overlay_publications',[]).append(dict(surface=surface,engine=engine,
        count=len(rows),expectation='absent' if hidden else 'visible',minimum_matching_fraction=min(row['matching_fraction'] for row in rows),
        first_tick=rows[0]['ticks'],last_tick=rows[-1]['ticks']))


def hold(camera,guide,surface,engine=1):
    camera.capture()
    with publications(camera,guide,surface,engine):
        camera.advance(24_000_000)


@card_files(BUILD_OVERLAY_ON)
@walkthrough('Keep the build identity on every LCD presentation')
def lcd(camera,guide):
    settings_loaded(camera, 'build_overlay_settings')
    with guide.step('View live shooting'):
        hold(camera,guide,'live view')
    camera.shooting_menu()
    with guide.step('View the shooting menu'):
        hold(camera,guide,'shooting menu')
    camera.return_to_shooting()
    camera.press('q',navigation=True)
    camera.wait_until(lambda:camera.menu()['menu_id']==camera.catalog.grid['menu_code'],'stock Q menu')
    with guide.step('View the quick menu'):
        hold(camera,guide,'Q menu')
    camera.half_press_shutter()
    camera.return_to_shooting()
    # Returning to live view must reuse its original native raster.
    assert camera.word(camera.symbols['note_kept_cache']+52)==1
    # The menu footer releases its banks once menus close (fujimod
    # lib/screen-cache note_frame_complete), so each of the two menus shown
    # renders it once.
    footer=_cache_fields(camera,'note_shown_cache')
    assert footer[1]==0 and footer[6]==footer[7]==0,('Footer cache retained after the menus closed',footer)
    assert footer[12]==2,('Footer renders differ from the two menus shown',footer)


@still_capture_inputs
@card_files(BUILD_OVERLAY_ON)
@walkthrough('Keep stock playback information unobstructed')
def playback(camera,guide):
    settings_loaded(camera, 'build_overlay_settings')
    camera.prepare_still_capture()
    camera.set_focus_mode('mf')
    with guide.step('Press the shutter to take a photo'):
        photo=camera.take_photo()
    def clear(surface):
        camera.capture()
        with publications(camera,guide,surface,hidden=True):
            camera.advance(12_000_000)
    with guide.step('Press playback to view the photo'):
        camera.enter_playback(photo)
        clear('playback')
    with guide.step('Press DISP/BACK to view photo information'):
        shown=camera.show_photo_information()
        info=camera.catalog.data['observation']['photos']['playback']['info_screens']
        assert shown['info_page']==info['UILIB_SUB_SCR_PLAYINFO'] and shown['path']==photo['path']
        clear(shown['info_screen'])
    # X70 manual, Viewing Pictures: selector UP advances photo information.
    # https://fujifilm-dsc.com/en/manual/x70/basic_photo/photo_view/index.html
    with guide.step('Press up to view additional photo information'):
        camera.press('up',navigation=True)
        screen=camera.catalog.data['observation']['photos']['playback']['screen']
        detail=info['UILIB_SUB_SCR_PLAYINFO2']
        camera.wait_until(lambda:int.from_bytes(camera.board.read_memory(screen['address'],screen['width'],0),'little')==detail,
                          'native photo-information detail page')
        from tools.walkthroughs.photos import playback_consumer
        camera.wait_until(lambda:playback_consumer(camera,photo) is not None,'detail-page photo consumer',seconds=15)
        shown=camera.observe_playback(photo)
        assert shown['path']==photo['path'] and tuple(shown['dimensions'])==tuple(photo['dimensions'])
        guide.report.setdefault('photo_information',[]).append(dict(shown,info_display=True,info_page=detail,
            info_screen='UILIB_SUB_SCR_PLAYINFO2'))
        clear('UILIB_SUB_SCR_PLAYINFO2')


@needs_built('hdmi-rec')
@hdmi_inputs
@card_files(BUILD_OVERLAY_ON)
@walkthrough('Keep retained windows on every HDMI presentation')
def hdmi(camera,guide):
    settings_loaded(camera, 'build_overlay_settings')
    camera.connect_hdmi()
    with guide.step('View live shooting on HDMI'):
        hold(camera,guide,'HDMI live view',0)
    camera.shooting_menu()
    with guide.step('View the menu on HDMI'):
        camera.check_hdmi(live=False)
        hold(camera,guide,'HDMI shooting menu',0)
