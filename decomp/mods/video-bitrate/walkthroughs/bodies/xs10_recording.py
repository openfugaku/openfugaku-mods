"""X-S10 3.11: record a Full HD movie at the stock rate and at FHD BIT RATE 16 Mbps.

FHD BIT RATE is a row of the stills menu's MOVIE SETTING tab (RECMENU_MOVIE_TBL), after MIC/REMOTE RELEASE; it is
chosen on that tab of the Focal page, through the keypad. MENU/OK and the focus lever are the X-S10's ADC ladder keys,
DISP/BACK its GPIO key.

Each recording is checked where the rate goes. lib/movie-encoder/xp4 replaces
the encoder-table row match's rate read and records, in FM_MovieEncoder_rateEvidence, the rate id, the stock rate,
the rate it returned (kbit/s), the movie type and the stream that type selects. The movie type is the byte 0xa8c of
the record settings (movie_record_settings_pointer; 1 records 1920x1080); the guide also watches the stock movie
task pass that byte to its 4K judge, and both reads must agree. The recording setup then copies the scaled rate
(rate << 10 at these frame-rate factors) into the encoder parameter block, movie_encoder_params +0x10, which the
encoder driver sends as its target rate. The movie saved to the card is a 1920x1080 H.264 movie.

The movie is recorded at the mode dial's movie position; the guides select the movie recording inputs, whose sound
DMA the catalog graph does not declare otherwise.
"""
import json

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import movie_recording_inputs

from emulator.viewer.xs10_311 import focal_nav as nav

CHOICE_16 = 2           # FHD BIT RATE choices: STANDARD, 12, 16, 24, 50, 72, 100 Mbps
RATE_16 = 16000         # kbit/s
STOCK_RATE_ID = 0x8e8c  # the emulated camera's BIT RATE 100 Mbps row, the config store's 1080p rate id
STOCK_RATE = 99328      # kbit/s, what cfgstore_get24 returns for that id
FULL_HD_TYPE = 1        # movie type byte: 1 Full HD, 4..7 4K, 2 and 3 high speed
FULL_HD_STREAM = 0      # enum FM_MovieEncoder_Stream FM_MovieEncoder_FULL_HD
PARAMS_RATE = 0x10      # movie_encoder_params word the recording setup stores the scaled rate in
# The stock movie task's BL to recmvJudgeMovieType4kMovie, with the type byte it just read in r0
# (lib/movie-encoder/xp4/tests/test_xs10_movie_encoder.py checks the site).
JUDGE_CALL = 0x022d625c


def _record(camera, guide, expected):
    camera.return_to_shooting()
    evidence = camera.mod_address('FM_MovieEncoder_rateEvidence')
    params = camera.stock_address('movie_encoder_params')
    pointer = camera.stock_address('movie_record_settings_pointer')
    native = camera.board.native
    native.watch_pcs([JUDGE_CALL])
    before = camera.u32(pointer)
    with guide.step('Record a movie'):
        movie = camera.take_movie(1)
    rows = native.pc_entries()
    rows = json.loads(rows) if isinstance(rows, str) else rows
    rate_id, stock, returned, kind, stream = (camera.u32(evidence + 4 * n) for n in range(5))
    facts = dict(rate_id=hex(rate_id), stock_rate=stock, returned_rate=returned, movie_type=kind, stream=stream,
                 judged_types=[row['arguments'][0] for row in rows if row['pc'] == JUDGE_CALL],
                 settings_pointer=dict(before=hex(before), after=hex(camera.u32(pointer))),
                 params_rate=camera.u32(params + PARAMS_RATE), movie=movie)
    guide.report.setdefault('video_bitrate', []).append(facts)
    # The type byte the stock movie task judged is the one the hook read.
    assert facts['judged_types'] and set(facts['judged_types']) == {kind}, ('Another movie type was judged', facts)
    assert kind == FULL_HD_TYPE, ('Not a Full HD movie type', facts)
    assert stream == FULL_HD_STREAM, ('The movie type selected no Full HD stream', facts)
    assert (rate_id, stock) == (STOCK_RATE_ID, STOCK_RATE), ('The stock rate read changed', facts)
    assert returned == expected, ('The hook returned another rate', facts)
    assert facts['params_rate'] == expected << 10, ('The encoder received another rate', facts)
    assert (movie['codec'], movie['width'], movie['height']) == ('h264', 1920, 1080), movie
    assert movie['frames'] > 0, movie


@movie_recording_inputs
@walkthrough('Record a Full HD movie at the stock bitrate on the X-S10', role='test', feature='video_bitrate')
def stock(camera, guide):
    assert camera.mod_value('FM_VideoBitrate_choice') == 0
    _record(camera, guide, STOCK_RATE)


@movie_recording_inputs
@walkthrough('Record a Full HD movie at FHD BIT RATE 16 Mbps on the X-S10', role='test', feature='video_bitrate')
def low(camera, guide):
    camera.return_to_shooting()
    with guide.step('Choose FHD BIT RATE 16Mbps'):
        nav.open_page(camera)
        nav.rail_to(camera, nav.tab_index(camera, 'MOVIE SETTING'))
        nav.set_row(camera, 'FHD BIT RATE', '16Mbps')
        nav.close_page(camera)
    assert camera.mod_value('FM_VideoBitrate_choice') == CHOICE_16
    _record(camera, guide, RATE_16)
