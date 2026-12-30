"""Native movie-button recording, drained guest media and decoded pixel proof."""
from tools.walkthroughs.card_json import card_json
from dataclasses import dataclass
from io import BytesIO
import subprocess

import numpy as np
from PIL import Image

from tools.emulator.prepare.card import CardFiles
from tools.walkthroughs.movies import avc_state
from tools.walkthroughs.waits import wait_focalized_ui_started, wait_until
from .lcd import scene

MIN_PREVIEW_FRAMES = 30
MIN_RECORDED_FRAMES = 90


def _movies(entries):
    for entry in entries:
        if entry['kind'] == 'directory':
            yield from _movies(entry['children'])
        elif entry['path'].lower().endswith('.mov'):
            yield entry['path']


def _recording_light(png):
    rgb = np.asarray(Image.open(BytesIO(png)).convert('RGB'))
    assert rgb.shape == (480, 720, 3)
    lamp = rgb[14:36, 292:315].astype(float)
    red = (lamp[:, :, 0] > 140) & (lamp[:, :, 0] > 2*lamp[:, :, 1]) & (lamp[:, :, 0] > 2*lamp[:, :, 2])
    return int(red.sum()) >= 100


@dataclass(frozen=True)
class Recording:
    existing_paths: frozenset[str]
    encoded_frames: int
    encoded_bytes: int


def start(camera, guide):
    card = CardFiles.for_board(camera.board)
    camera.wait_until(lambda: not card.state()['busy'], 'drained SD media before recording')
    wait_focalized_ui_started(camera)
    encoder = avc_state(camera)
    recording = Recording(frozenset(_movies(card.tree()['entries'])), encoder['frames'], encoder['output_bytes'])
    assert camera.word('ui_input_settings') != 0x2c

    def active():
        encoder = avc_state(camera)
        guide.report['f_log_recording_progress'] = dict(frames=encoder['frames'], output_bytes=encoder['output_bytes'],
            ticks=camera.board.virtual_ticks)
        return (camera.word('ui_input_settings') == 0x2c
                and encoder['frames'] - recording.encoded_frames >= MIN_PREVIEW_FRAMES
                and encoder['output_bytes'] > recording.encoded_bytes)
    started = lambda: (camera.word('ui_input_settings') == 0x2c
                       and avc_state(camera)['frames'] > recording.encoded_frames)
    with guide.step('Press the movie-record button'):
        if camera.catalog.firmware_id == 'x70-110':
            with guide.action(), camera._input(movie_record_button=True):
                camera.set_input('movie_record_button', 'pressed', edge=True)
                try:
                    camera.wait_until(started, 'movie button held until recording starts', seconds=10)
                finally:
                    camera.set_input('movie_record_button', 'released', edge=False)
                camera.wait_until(active, 'native movie recording', seconds=30)
                camera._capture(allow_selection_change=True)
        else:
            # Located native catalogs (X30): one declared contact pulse of the
            # body's movie-record binding; stock keeps a REC request pending
            # while recording, so the press does not wait for input readiness.
            with guide.action(), camera._input():
                camera._record_key_contact('movie_record_button')
                camera.wait_until(started, 'movie button pulse starts recording', seconds=10)
                camera.wait_until(active, 'native movie recording', seconds=30)
                camera._capture(allow_selection_change=True)
    return recording


def stop(camera, guide):
    card = CardFiles.for_board(camera.board)
    from .recording import _shooting_ready
    with guide.step('Press the movie-record button to stop'):
        if camera.catalog.firmware_id == 'x70-110':
            camera.tap_control('movie_record_button')
        else:
            with guide.action(capture=False), camera._input():
                camera._record_key_contact('movie_record_button')
        # Stock holds its REC request for the whole recording and releases
        # it once the movie is saved, so REC readiness marks the saved movie.
        camera.wait_until(lambda: _shooting_ready(camera), 'native movie saved', seconds=45)
        camera.wait_until(lambda: not card.state()['busy'], 'drained recorded movie')
        camera.wait_until(lambda: _shooting_ready(camera) and camera.word('ui_input_settings') != 0x2c,
                          'native still live view after recording', seconds=15)


def _saved_movie(camera, recording):
    card = CardFiles.for_board(camera.board)
    tree = card.tree()
    paths = set(_movies(tree['entries'])) - recording.existing_paths
    assert len(paths) == 1, ('Expected one newly recorded movie', paths)
    path, = paths
    return path, card.read(path, revision=tree['revision'])


def _recording_thumbnail(camera):
    from tools.walkthroughs.films.observe import live_frame
    from tools.walkthroughs.framing.memory import main_image, main_canvas
    live_frame(camera)
    frame = main_image(camera)
    assert frame is not None and frame.rgb is not None
    Image.fromarray(frame.rgb).save(camera.output/'recording-main.png')
    state = frame.state
    x, y, width, height = _movie_rectangle(state)
    camera.guide.report['f_log_recording_rectangle'] = dict(x=x, y=y, width=width, height=height,
        main=frame.state)
    return np.asarray(main_canvas(frame).crop((x, y, x+width, y+height)).resize(
        (48, 32), Image.Resampling.BOX), dtype=float)


def _movie_rectangle(state):
    # FHD uses a rounded 408-row DMA inside a 480-row allocation. The
    # independently programmed channel-0 rectangle selects 405 visible rows.
    assert (state['width'], state['height'], state['stride']) == (720, 480, 1440)
    clip = state['clip_rectangle']
    rectangle = tuple(clip[key] for key in ('x', 'y', 'width', 'height'))
    assert rectangle == (0, 37, 720, 405), 'Native movie display clip differs from the checked FHD rectangle'
    return rectangle


def _record(camera, guide, recording, *, reference=None):
    assert camera.word('ui_input_settings') == 0x2c
    assert avc_state(camera)['frames'] > recording.encoded_frames
    # Require actual encoded output beyond the recording HUD or a requested
    # state; the saved movie's decoded frames prove the writer kept them.
    def recorded():
        encoder = avc_state(camera)
        guide.report['f_log_movie_progress'] = dict(frames=encoder['frames'],
            output_bytes=encoder['output_bytes'], ticks=camera.board.virtual_ticks)
        assert camera.word('ui_input_settings') == 0x2c, 'Movie recording ended before stop'
        return (encoder['frames'] - recording.encoded_frames >= MIN_RECORDED_FRAMES
                and encoder['output_bytes'] > recording.encoded_bytes)
    # Sample the native blink at most 60 times/second. Composing 720x480 on
    # every unrelated firmware store spends host time without new LCD pixels.
    deadline = camera.board.virtual_ticks + 24_000_000
    while not _recording_light(camera.capture().png()):
        assert camera.board.virtual_ticks < deadline, 'Native red REC indicator did not appear'
        tick = min(deadline, camera.board.virtual_ticks + 200_000)
        wait_until(camera, lambda: camera.board.virtual_ticks >= tick,
                   'next native REC blink sample', until_tick=tick, track_frames=False)
    with guide.step('Record with F-Log', hold=2):
        frame = camera.capture()
        assert _recording_light(frame.png()), 'Native REC indicator disappeared before the illustration'
        _, metrics = scene(frame.png())
        recorded_view = _recording_thumbnail(camera)
        from .recording import _bank_state
        bank, expected = _bank_state(camera, True)
        guide.report['f_log_recording_bank_differences'] = {hex(offset): dict(
            actual=bank['words'][offset//4], expected=value) for offset, value in expected.items()
            if bank['words'][offset//4] != value}
        # F-Log's effect, checked while the codec encodes (before the stop press and save).
        assert not guide.report['f_log_recording_bank_differences'], 'Recording lost the selected F-Log bank'
        guide.report['f_log_recording_scene'] = dict(metrics, red_recording_light=True)
        if reference is not None:
            from .lcd import log_look
            stock, _ = scene(reference.png())
            log, _ = scene(frame.png())
            guide.report['f_log_recording_tone_shape'] = log_look(stock, log)
    camera.wait_until(recorded, f'{MIN_RECORDED_FRAMES} native encoded movie frames', seconds=30)
    stop(camera, guide)
    path, raw = _saved_movie(camera, recording)
    movie = _inspect_movie(camera, guide, path, raw)
    # Match the same scene through independent native recording and LCD paths.
    decoded = np.asarray(Image.open(camera.output/movie['decoded_reference']).convert('RGB'), dtype=float)
    difference = float(np.abs(decoded - recorded_view).mean())
    assert difference < 15, ('Saved movie differs from the visible F-Log image', difference)
    guide.report['f_log_movie']['pixel_difference'] = difference
    return movie


def _inspect_movie(camera, guide, path, raw):
    from tools.walkthroughs.movies import movie_thumbnail
    thumbnail = movie_thumbnail(raw)
    (camera.output/'movie-thumbnail.jpg').write_bytes(raw[thumbnail['offset']:thumbnail['offset']+thumbnail['bytes']])
    movie = camera.output / 'recorded.mov'
    movie.write_bytes(raw)
    probe = subprocess.run(['ffprobe', '-v', 'error', '-count_frames',
        '-show_entries', 'stream=codec_type,codec_name,width,height,nb_read_frames,nb_frames,duration,sample_rate,channels',
        '-of', 'json', str(movie)], check=True, capture_output=True, text=True)
    streams = card_json(probe.stdout)['streams']
    stream, = (item for item in streams if item['codec_type'] == 'video')
    audio, = (item for item in streams if item['codec_type'] == 'audio')
    assert stream['codec_name'] == 'h264'
    assert int(stream['nb_read_frames']) >= MIN_RECORDED_FRAMES
    assert float(stream['duration']) >= MIN_RECORDED_FRAMES/60
    decoded = subprocess.run(['ffmpeg', '-nostdin', '-v', 'error', '-xerror', '-err_detect', 'explode',
        '-i', str(movie), '-map', '0:v:0', '-vf', 'scale=48:32', '-fps_mode', 'passthrough',
        '-pix_fmt', 'rgb24', '-f', 'rawvideo', '-'], check=True, capture_output=True).stdout
    frames = np.frombuffer(decoded, np.uint8).reshape(-1, 32, 48, 3)
    assert len(frames) == int(stream['nb_read_frames']), 'Incomplete movie decode'
    assert audio['codec_name'] == 'pcm_s16le' and int(audio['sample_rate']) == 48000 and audio['channels'] == 2
    pcm = subprocess.run(['ffmpeg', '-nostdin', '-v', 'error', '-xerror', '-err_detect', 'explode',
        '-i', str(movie), '-map', '0:a:0', '-acodec', 'pcm_s16le', '-f', 's16le', '-'],
        check=True, capture_output=True).stdout
    audio_samples, remainder = divmod(len(pcm), 4)
    assert not remainder and audio_samples == int(audio['nb_frames']), 'Incomplete movie audio decode'
    assert not any(pcm), 'Saved movie differs from the declared silent PCM input'
    assert abs(float(audio['duration']) - float(stream['duration'])) <= 1/48000, 'Movie A/V duration differs'

    Image.fromarray(frames[-1]).save(camera.output/'movie-last-frame.png')
    guide.report['f_log_movie'] = dict(path=path, bytes=len(raw),
        stream=stream, audio=audio, decoded_audio_samples=audio_samples,
        decoded_frames=len(frames), minimum_recorded_frames=MIN_RECORDED_FRAMES,
        thumbnail=thumbnail)
    return dict(guide.report['f_log_movie'], artifact='recorded.mov',
                frames=len(frames), dimensions=(int(stream['width']), int(stream['height'])),
                decoded_reference='movie-last-frame.png')



def saved(camera, guide):
    """Re-read the newest of the fixture's two native recordings for playback."""
    card = CardFiles.for_board(camera.board)
    camera.wait_until(lambda: not card.state()['busy'], 'drained saved movie before playback')
    tree = card.tree()
    paths = sorted(_movies(tree['entries']))
    assert len(paths) == 2, ('Expected the OFF reference and the saved F-Log movie', paths)
    reference = card.read(paths[0], revision=tree['revision'])
    (camera.output/'reference.mov').write_bytes(reference)
    guide.report['f_log_off_movie'] = dict(path=paths[0], bytes=len(reference))
    path = paths[-1]
    return _inspect_movie(camera, guide, path, card.read(path, revision=tree['revision']))



def record(camera, guide, recording, *, reference=None):
    try:
        return _record(camera, guide, recording, reference=reference)
    finally:
        encoder = avc_state(camera)
        guide.report['f_log_encoder_state'] = {name: encoder[name]
            for name in ('backend', 'frames', 'output_bytes', 'pending')}
        guide.report['f_log_mode_state'] = dict(enabled=camera.word('f_log_enabled'), mode=camera.word('ui_input_settings'))
