"""Commit both F-Log choices through native movie-button recording."""
from tools.walkthroughs.card_json import card_json
import json
from pathlib import Path
import re

import numpy as np
from fujimod.walkthroughs import ref, walkthrough
from emulator import film_stage
from tools.walkthroughs.navigation import select_value
from tools.walkthroughs.fixtures import card_files, movie_recording_inputs
from tools.walkthroughs.display import capture_display
from tools.walkthroughs.films.observe import film_stage_decoder
from tools.walkthroughs.movies import avc_state
from tools.walkthroughs.menu_labels import new_style, open_value, select_reference
from .lcd import scene, log_look
from .movie import record as _record, start as start_movie, stop as stop_movie, saved as saved_movie

PROFILE = Path(__file__).resolve().parents[2]/'lib/development/exr2/movie-log'
SETTING = ref(menu='f_log_recording_item')

def _settings(*, f_log_recording=None):
    settings = {}
    if f_log_recording is not None:
        settings['f_log'] = {'recording': f_log_recording}
    return json.dumps(settings, separators=(',', ':'), sort_keys=True).encode('ascii')


def _fields():
    rows = re.findall(r'\{0x([0-9a-f]+)U, 0x([0-9a-f]+)U, 0x([0-9a-f]+)U\}',
                      (PROFILE/'profile.generated.h').read_text())
    result = [(int(offset, 16), int(mask, 16), int(value, 16)) for offset, mask, value in rows]
    result += [(int(row['offset'], 0), int(row['mask'], 0), row['value'])
               for row in card_json((PROFILE/'processing.json').read_text())['fields']]
    assert len(result) > 40
    return result


def _bank_state(camera, active):
    decoder, shadow_address, shadow_size = film_stage_decoder(camera)
    shadow = bytes(camera.board.read_memory(shadow_address, shadow_size, 0))
    stock = decoder.registers_from_shadow(shadow)
    bank, = card_json(camera.board.native.device_states('exr2-isp-parameters'))
    expected = {offset: (stock[offset] & ~mask) | value if active else stock[offset]
                for offset, mask, value in _fields()}
    return bank, expected


def _bank_ready(camera, active):
    bank, expected = _bank_state(camera, active)
    differences = {hex(offset): dict(actual=bank['words'][offset//4], expected=value)
                   for offset, value in expected.items() if bank['words'][offset//4] != value}
    camera.guide.report['f_log_bank_differences'] = differences
    camera.guide.report['f_log_bank_policy'] = {name: camera.word(name) for name in
        ('f_log_enabled', 'FM_Development_movieLogStatus', 'f_log_mode_refresh_status', 'ui_input_settings')}
    return not differences


def _bank(camera, active):
    bank, expected = _bank_state(camera, active)
    for offset, value in expected.items():
        assert bank['words'][offset//4] == value, (hex(offset), active)
    return bank


def _shooting_ready(camera):
    # The mode binding's real indicator is a valid shooting overlay. Require
    # the idle native controller without insisting on the unobscured page.
    if camera.catalog.firmware_id == 'x70-110':
        from emulator.viewer.x70_110.input_readiness import record_parameters_pending
        return (not camera.word(camera.symbols['menu_cursor'] + camera.inventory.menu['cursor_active'])
                and camera.word(0xcbd3e0) == 3 and not camera.word(0xcbd3ec)
                and not camera.word(0xcbf3a0) and camera.word(0x15e4f48) & 0xffff == 4
                and camera.word(camera.catalog.data['observation']['system_mode']) == 1
                and not record_parameters_pending(camera.board))

    from tools.bringup.ui_readiness import state as readiness_state
    lifecycle = camera.catalog.data['observation']['record_input']
    if lifecycle['state_width'] != 2 or not lifecycle['states']:
        raise ValueError('F-Log requires a checked halfword REC-input state binding')
    record_input = int.from_bytes(camera.board.read_memory(
        lifecycle['state_address'], lifecycle['state_width'], 0), 'little')
    return (not camera.word(camera.symbols['menu_cursor'] + camera.inventory.menu['cursor_active'])
            and camera.word(camera.plan['ui_mode']) == camera.catalog.modes['record']
            and not camera.word(camera.plan['pending_ui_mode'])
            and not readiness_state(camera.board.read_memory, camera.plan['ui_readiness'])['pending']
            and record_input in lifecycle['states']
            and camera.word(camera.catalog.data['observation']['system_mode']) == 1)


def _native_scene_source(metadata):
    """Require the actual main plane in either qualified capture path."""
    assert metadata['source_kind'] in ('native display composition', 'settled display scanout')
    main = metadata['scanout']['main']
    assert main and main.get('source') and main.get('width') and main.get('height'), (
        'The scene capture has no native main plane')
    if metadata['source_kind'] == 'settled display scanout':
        assert metadata['quiet_frames'] >= 3, 'The scene scanout has not settled'
    return metadata['source_kind']


def _visible_scene(camera, guide, enabled, mode):
    def ready():
        if mode == 'stills' and (not _shooting_ready(camera)
                or camera.render_probe()['current_page'] not in camera._shooting_pages()):
            return False
        display = capture_display(camera, diagnostics=False)
        if display is None or not card_json(display.state).get('main'):
            return False
        try:
            scene(display.png())
        except AssertionError:
            return False
        return True
    camera.wait_until(ready, 'visible native '+mode+' scene')
    frame = camera.capture()
    rgb, metrics = scene(frame.png())
    capture = guide.report['captures'][-1]
    _native_scene_source(capture['output_metadata'])
    guide.report.setdefault('f_log_lcd_scenes', []).append(dict(enabled=enabled, mode=mode,
        **metrics))
    return rgb


def _current_recording_thumbnail(camera):
    """Read one already-published main frame without advancing or waiting."""
    if camera.check(camera.session.sample(False)) is None:
        return None
    from tools.walkthroughs.framing.memory import main_image
    main = main_image(camera)
    if (main is None or main.rgb is None or not main.state.get('source')
            or not main.state.get('width') or not main.state.get('height')):
        return None
    from PIL import Image
    return np.asarray(Image.fromarray(main.rgb).resize((48, 32), Image.Resampling.BOX), dtype=float)


def _sensor_film(image):
    pixels = image.get('pixels')
    assert isinstance(pixels, dict), 'F-Log movie frame has no pixel-source evidence'
    assert 'sensor' in pixels, (
        'F-Log movie frame uses packed RGB and cannot provide required sensor-film evidence'
        if 'packed' in pixels else
        'F-Log movie frame has no required sensor-film evidence')
    return pixels['sensor']['film']


def _movie_scene(camera, expected, previous):
    frame = None
    def ready():
        nonlocal frame
        image = card_json(camera.board.native.device_state_values('external-image-frames'))[0]['images']
        if _sensor_film(image) != expected:
            return False
        frame = _current_recording_thumbnail(camera)
        if frame is None:
            return False
        display = capture_display(camera, diagnostics=False)
        if display is None or float(frame.std(axis=(0, 1)).mean()) <= 8:
            return False
        try:
            shown, _ = scene(display.png())
        except AssertionError:
            return False
        # A static subject can publish byte-identical movie rasters. Qualify
        # the current visible result, rather than requiring a content change
        # from the still view. ON must still differ visibly from OFF.
        return previous is None or float(np.abs(shown-previous).mean()) > 3
    camera.wait_until(ready, 'visible movie scene carrying the selected film')
    image = camera.board.complete_state_json()['resources']['images']['live_image']
    assert _sensor_film(image) == expected, 'Sensor frame used another processing bank'
    return frame


def _movie(camera, guide, enabled, previous, *, show_preview=True, return_to_stills=True):
    if camera.word(camera.symbols['menu_cursor'] + camera.inventory.menu['cursor_active']):
        with guide.step('Return to shooting'):
            camera.half_press_shutter()
    camera.wait_until(lambda: _shooting_ready(camera), 'idle native shooting controller')
    assert camera.word('f_log_enabled') == enabled
    _bank(camera, False)
    if show_preview:
        with guide.step('View F-Log '+('ON' if enabled else 'OFF')+' in still live view'):
            _visible_scene(camera, guide, enabled, 'stills')
    recording = start_movie(camera, guide)
    camera.wait_until(lambda: _bank_ready(camera, bool(enabled)), 'selected native movie processing bank')
    bank = _bank(camera, bool(enabled))
    expected = [bank['words'][offset//4] for offset in film_stage.FRAME_WORDS]
    if not show_preview:
        return None, recording
    camera.wait_until(lambda: not camera.word('bindings_indicator_shown'),
                      'native mode indicator timeout')
    with guide.step('View F-Log '+('ON' if enabled else 'OFF')+' in movie live view'):
        frame = _movie_scene(camera, expected, previous)
        assert camera.word(camera.symbols['record_primary_halfword_source'] + 0x20) != 0, (
            'Movie controller did not enter recording')
        guide.report.setdefault('f_log_movie_previews', []).append(dict(
            enabled=enabled, pixel_mean=float(frame.mean()), spatial_std=float(frame.std(axis=(0, 1)).mean())))
        shown = _visible_scene(camera, guide, enabled, 'movie')
        assert previous is None or float(np.abs(shown-previous).mean()) > 3, 'LCD did not show the F-Log change'
    if not enabled and return_to_stills:
        stop_movie(camera, guide)
        camera.wait_until(lambda: _bank_ready(camera, False), 'stock still processing bank')
        _bank(camera, False)
    return shown, recording


def _choose_recording(camera, guide, enabled):
    if camera.word(camera.symbols['menu_cursor'] + camera.inventory.menu['cursor_active']):
        camera.half_press_shutter()
    camera.wait_until(lambda: _shooting_ready(camera), 'idle shooting before F-Log selection')
    with guide.step(t'Choose {SETTING.path()}'):
        row = select_reference(camera, SETTING)
    open_value(camera, SETTING, row=row)
    with guide.step('Choose ON' if enabled else 'Choose OFF'):
        select_value(camera, enabled)
    camera.press('menu')
    assert camera.word('f_log_enabled') == enabled
    if new_style(camera):
        # Focalized UI leaves its page open after the commit; stock's native
        # menu closes on its own and the movie button's half-press handles it.
        camera.return_to_shooting()


@card_files({'FUJIMOD/SETTINGS.JSN': _settings()})
@movie_recording_inputs
@walkthrough('Capture the F-Log OFF reference', role='test', feature='f_log')
def off_reference(camera, guide):
    camera.set_focus_mode('mf')
    assert camera.word('f_log_enabled') == 0
    _movie(camera, guide, 0, None, return_to_stills=False)
    _capture_reference(camera, guide, 0)
    stop_movie(camera, guide)


def _capture_reference(camera, guide, enabled):
    label = 'on' if enabled else 'off'
    with guide.step('View F-Log '+label.upper()+' while recording'):
        frames = avc_state(camera)['frames']
        camera.wait_until(lambda: avc_state(camera)['frames'] > frames,
                          'next native '+label.upper()+' movie frame')
        reference = camera.capture()
        _, metrics = scene(reference.png())
    capture = guide.report['captures'][-1]
    _native_scene_source(capture['output_metadata'])
    (camera.output/f'f-log-{label}.png').write_bytes(reference.png())
    guide.report[f'f_log_{label}_reference'] = dict(
        source_kind=capture['output_metadata']['source_kind'], source_receipt=capture['output_metadata'],
        artifact=f'f-log-{label}.png',
        virtual_ticks=camera.board.virtual_ticks,
        mode='movie', enabled=bool(enabled), metrics=metrics)
    (camera.output/f'f-log-{label}.json').write_text(json.dumps(guide.report[f'f_log_{label}_reference']))


def _read_reference(camera, guide, enabled):
    label = 'on' if enabled else 'off'
    from fujimod.recording import Frame
    prerequisite, = [row for row in guide.report['prerequisites']
                     if row['walkthrough'] == f'f-log/recording/{label}_reference']
    assert prerequisite['passed']
    directory = camera.output.parent/f'{label}_reference' if prerequisite.get('restored') else camera.output
    raw = (directory/f'f-log-{label}.png').read_bytes()
    metadata_bytes = (directory/f'f-log-{label}.json').read_bytes()
    metadata = card_json(metadata_bytes)
    assert metadata['source_kind'] == _native_scene_source(metadata['source_receipt'])
    assert metadata['mode'] == 'movie' and metadata['enabled'] is bool(enabled)
    if prerequisite.get('restored'):
        report = card_json((directory/'guide.json').read_bytes())
        assert report['passed']
    (camera.output/f'f-log-{label}.png').write_bytes(raw)
    guide.report[f'f_log_{label}_reference'] = dict(metadata, walkthrough=prerequisite['walkthrough'])
    return Frame.from_png(raw)


# Start from the shipped OFF default and retain the reference's manual focus.
@walkthrough('Record an F-Log movie', start_from=off_reference, role='hero', feature='f_log', hero=SETTING)
def recording(camera, guide):
    assert camera.word('f_log_enabled') == 0
    assert camera.word('ui_input_settings') != 0x2c
    _bank(camera, False)
    reference = _read_reference(camera, guide, 0)
    _choose_recording(camera, guide, 1)

    def verify(camera, guide):
        _, recording = _movie(camera, guide, 1, None, show_preview=False)
        panel = guide.show_display(reference, label='F-Log OFF', width=.42)
        try:
            _record(camera, guide, recording, reference=reference)
        finally:
            panel.hide()
    camera.verify_option('f_log_recording_item', 1, verify)


@walkthrough('Play the saved F-Log movie', start_from=recording, role='test', feature='f_log')
def playback(camera, guide):
    movie = saved_movie(camera, guide)
    with guide.step('Play the recorded F-Log movie', hold=2):
        playback = camera.enter_movie_playback(movie)
        assert playback['path'] == movie['path']
        assert camera.card_file(playback['path']) == (camera.output/movie['artifact']).read_bytes()
        assert playback['displayed_frames'] >= 2
        from PIL import Image
        from tools.walkthroughs.movies import displayed_thumbnail
        actual = displayed_thumbnail(camera, playback)
        expected = np.asarray(Image.open(camera.output/movie['decoded_reference']).convert('RGB'), dtype=float)
        difference = float(np.abs(actual-expected).mean())
        assert difference < 15, ('Playback differs from the actual saved F-Log movie', difference)
        guide.report['f_log_playback_pixel_difference'] = difference


@card_files({'FUJIMOD/SETTINGS.JSN': _settings(f_log_recording=True)})
@movie_recording_inputs
@walkthrough('Capture the F-Log ON reference', role='test', feature='f_log')
def on_reference(camera, guide):
    camera.set_focus_mode('mf')
    _movie(camera, guide, 1, None)
    _capture_reference(camera, guide, 1)
    stop_movie(camera, guide)


@walkthrough('Turn F-Log recording off', start_from=on_reference)
def disable(camera, guide):
    assert camera.word('f_log_enabled') == 1
    assert camera.word('ui_input_settings') != 0x2c
    _bank(camera, False)
    reference = _read_reference(camera, guide, 1)
    enabled, _ = scene(reference.png())
    _choose_recording(camera, guide, 0)
    def verify(camera, guide):
        stock, _ = _movie(camera, guide, 0, None, return_to_stills=False)
        guide.report['f_log_visible_tone_shape'] = log_look(stock, enabled)
    camera.verify_option('f_log_recording_item', 0, verify)


@walkthrough('Return to stills after F-Log OFF', start_from=disable, role='test', feature='f_log')
def stills(camera, guide):
    assert camera.word('f_log_enabled') == 0
    assert camera.word('ui_input_settings') == 0x2c
    _bank(camera, False)
    stop_movie(camera, guide)
    with guide.step('View still live view'):
        assert camera.word('ui_input_settings') != 0x2c
        _bank(camera, False)
        _visible_scene(camera, guide, 0, 'stills')
