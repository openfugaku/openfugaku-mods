"""Record 1080p60 movies at the stock rate and at FHD BIT RATE 16 Mbps.

Each recording is one guide: the hook fired, 0xFFF60E08 and its derived
registers and the encoded frames within the rate budget are checked while the
codec encodes, and the saved MOV once the camera is idle again.
"""
from tools.walkthroughs.card_json import card_json

from fujimod.walkthroughs import ref, walkthrough
from tools.emulator.prepare.card import CardFiles
from tools.walkthroughs.fixtures import movie_recording_inputs
from tools.walkthroughs.movies import (avc_register, avc_state, movie_samples, probe_movie,
                                       record_native_movie)
from tools.walkthroughs.navigation import select_value

SETTING = ref(menu='video_bitrate_fhd_item')
FRAMES = 60
FPS = 60
STOCK_RATE = 35758   # 1080p cfgdata rate, 1024 bit/s units (36.62 Mbps)
RATE_16 = 15625      # 16 Mbps
CHOICE_16 = 2


def _check_encoding(hook, modes, registers, frames, frame_bytes, budget, expected):
    assert hook['calls'] >= 1, 'Encoder setup hook did not run at record start'
    assert modes['recording'] == 0x2c, ('Not the movie record mode', modes)
    assert registers['0xe00'] & 0x7ff == 1920 and registers['0xe0c'] == FPS - 1, ('Not a 1080p60 movie', registers)
    assert hook['stock_rate'] == STOCK_RATE, hook
    rate = registers['0xe08']
    assert rate == expected == hook['written_rate'], ('E08 rate', rate, expected, hook)
    # Stock derives both registers from the rate after the hook.
    assert registers['0xe20'] == min((rate >> 3) + 1, 0xfff), registers
    assert registers['0xe24'] == (rate * 3 // 2) & 0xffff, registers
    assert frames >= FRAMES, frames
    assert frame_bytes <= budget, ('Encoded frames exceed the rate budget', frame_bytes, budget)


def _record(camera, guide, expected, name):
    calls = camera.word('FM_MovieEncoderExr2_hookCalls')
    registers = {}
    mode = camera.symbols['ui_input_settings']
    modes = dict(before=camera.word(mode))
    # The rate's per-frame budget: 1024 bit/s units over 60 frames/s, in bytes.
    budget = expected * 1024 / 8 / FPS
    start = avc_state(camera)
    report = guide.report['video_bitrate_recording'] = dict(expected_rate=expected, frame_budget=budget)

    def hook():
        return dict(calls=camera.word('FM_MovieEncoderExr2_hookCalls') - calls,
                    stock_rate=camera.word('FM_MovieEncoderExr2_stockRate'),
                    written_rate=camera.word('FM_MovieEncoderExr2_writtenRate'))

    def sample(state):
        # The encode facts, checked while the codec encodes (before the stop
        # press and the save).
        modes['recording'] = camera.word(mode)
        registers.update({hex(offset): avc_register(state, offset)
                          for offset in (0xe00, 0xe04, 0xe08, 0xe0c, 0xe10, 0xe20, 0xe24, 0xe34)})
        frames = state['frames'] - start['frames']
        frame_bytes = (state['output_bytes'] - start['output_bytes']) / frames
        report.update(hook=hook(), registers=registers, record_modes=modes,
                      recording=dict(encoded_frames=frames, frame_bytes=frame_bytes))
        _check_encoding(report['hook'], modes, registers, frames, frame_bytes, budget, expected)
    movie = record_native_movie(camera, guide, frames=FRAMES, while_recording=sample)
    frame_bytes = movie['encoded_bytes'] / movie['encoded_frames']
    (camera.output / name).write_bytes(movie['raw'])
    stream = probe_movie(camera.output / name)
    sizes = movie_samples(movie['raw'])['sizes']
    report.update(
        hook=hook(), encoded_frames=movie['encoded_frames'], encoded_bytes=movie['encoded_bytes'],
        frame_bytes=frame_bytes, path=movie['path'], bytes=len(movie['raw']),
        samples=movie['samples'], video_bytes=sum(sizes), stream=stream, artifact=name)
    _check_encoding(report['hook'], modes, registers, movie['encoded_frames'], frame_bytes, budget, expected)
    assert stream['codec_name'] == 'h264' and (stream['width'], stream['height']) == (1920, 1080), stream
    assert int(stream['nb_read_frames']) >= FRAMES, stream


@movie_recording_inputs
@walkthrough('Record a 1080p60 movie at the stock bitrate', role='test', feature='video_bitrate')
def stock(camera, guide):
    assert camera.word('FM_VideoBitrate_choice') == 0
    _record(camera, guide, STOCK_RATE, 'stock.mov')


def _settings_value(camera):
    # A wait predicate: a card still writing is not saved yet (a nested wait
    # here fails, "A predicate read set is already active").
    media = CardFiles.for_board(camera.board)
    if media.state()['busy']:
        return None
    tree = media.tree()
    try:
        return card_json(media.read('FUJIMOD/SETTINGS.JSN', revision=tree['revision'])).get('video_bitrate')
    except (KeyError, FileNotFoundError, ValueError):
        return None


def _record_input(camera):
    """REC input state where the body's catalog locates it (X30), else None."""
    lifecycle = camera.catalog.data.get('observation', {}).get('record_input')
    if not lifecycle:
        return None
    return int.from_bytes(camera.board.read_memory(lifecycle['state_address'], lifecycle['state_width'], 0),
                          'little')


@movie_recording_inputs
@walkthrough('Record a 1080p60 movie at FHD BIT RATE 16 Mbps', role='hero', feature='video_bitrate',
             hero=SETTING)
def low(camera, guide):
    camera.return_to_shooting()
    camera.open_menu_item(SETTING)
    with guide.step('Choose 16Mbps'):
        select_value(camera, CHOICE_16)
    camera.press('menu')
    assert camera.word('FM_VideoBitrate_choice') == CHOICE_16
    camera.return_to_shooting()
    guide.report['record_input_after_menu'] = _record_input(camera)
    camera.wait_until(lambda: _settings_value(camera) == {'bitrate': '16mbps'},
                      'FHD BIT RATE saved to the card', seconds=10)
    _record(camera, guide, RATE_16, 'low.mov')
