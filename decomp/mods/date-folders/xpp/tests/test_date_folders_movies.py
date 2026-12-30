"""Movies while DATE FOLDERS is ON: where the X-T20 graph board stops (check only).

Check task date-folders-11. The movie route on the X-T20 is the drive dial at
MOV and the shutter; this file drives it through the board's native inputs
(the drive-dial ADC band from the input scanner's DRV-MOV witness, the shutter
on GPIO bank 0 bits 0/1). The board refuses the movie path before any card
write: the stock firmware programs a PL330 DMA program with opcode 0x5c, which
the emulator does not model, so no movie can be recorded and the movie
name/folder question stays unchecked.

`test_movie_drive_dial_reaches_movie_record_mode` and
`test_movie_recording_stops_before_the_card_is_written` record what the board
does today. `test_movie_recording_puts_a_dated_folder_on_the_card` is the
intended check, xfailed strictly on the DMA gap: it must be replaced when the
emulator models the movie DMA, and it fails loudly if the case starts working
without the movie behavior being checked.

Every card is seeded before the first instruction; the camera date on this
board is 2026-10-29. One strict graph-board boot per test (about half a minute).
"""
import pytest

from decomp.mods.date_folders.xpp.tests.date_folders_camera import Camera, JPEG, available, build_card  # noqa: E402
from fujimod._native.emulator import NativeError  # noqa: E402

pytestmark = pytest.mark.skipif(available() is not None,
                                reason='needs xt20-211 and Arm GNU 13.2.Rel1')

YESTERDAY = 'DCIM/101_1028/DSCF1001.JPG'
CONTEXT, SUFFIX = 0x33ff000, 0x216e
RECORD_MODE = 0x1158d54     # eRecordMode (INPUT +0x00): 0x2c is movie on the graph board
POLL_COUNTER = 0xfdb034


def boot(files, *, stock=False, root):
    board, options, symbols, manifest = build_card(root, files, stock=stock)
    camera = Camera(board, options, symbols)
    camera.manifest = manifest
    camera.root = root
    assert camera.wait_mode('rec', 700_000_000), 'REC not reached'
    camera.run(400_000_000)
    return camera


def drive_dial(camera, key='DRV-MOV'):
    """Hold the drive dial on a scanner witness position (not a press: it stays)."""
    witness = camera.rows[key]
    value = (camera.cfg(witness['upper']) + camera.cfg(witness['lower'])) // 2
    camera.board.native.xpp_adc_input('adc', witness['source'], value)
    camera.board.write_physical(POLL_COUNTER, (8).to_bytes(4, 'little'))


def to_movie(camera):
    drive_dial(camera)
    for _ in range(20):
        camera.run(5_000_000)
        if camera.word(RECORD_MODE) == 0x2c:
            return
    assert camera.board.failure is None, camera.board.failure
    assert camera.word(RECORD_MODE) == 0x2c, 'the drive dial did not reach movie mode'


def shutter_start(camera):
    gpio = lambda line, high: camera.board.native.xpp_gpio_input('gpio', *line, high)  # noqa: E731
    camera.board.write_physical(POLL_COUNTER, (8).to_bytes(4, 'little'))
    gpio((0, 1), False)                    # S2: start recording in movie mode
    camera.run(5_000_000)
    gpio((0, 1), True)


def movies(camera):
    return [path for path in camera.files() if path.upper().endswith('.MOV')]


@pytest.fixture
def mod_board(tmp_path):
    camera = boot({YESTERDAY: JPEG}, root=tmp_path)
    camera.set_enabled(1)
    camera.before = camera.files()
    yield camera
    camera.board.close()


@pytest.fixture
def stock_board(tmp_path):
    camera = boot({YESTERDAY: JPEG}, stock=True, root=tmp_path)
    camera.before = camera.files()
    yield camera
    camera.board.close()


def test_movie_drive_dial_reaches_movie_record_mode(mod_board):
    """MOV on the drive dial puts the camera in movie record mode (0x2c)."""
    camera = mod_board
    assert camera.word(RECORD_MODE) == 0x21      # still record mode on this board
    to_movie(camera)
    assert camera.word(RECORD_MODE) == 0x2c


def test_movie_recording_stops_before_the_card_is_written(mod_board, stock_board):
    """Both cards refuse at the unmodeled PL330 opcode; no movie, no hook call.

    The stop happens inside the movie mode/standby path, with or without a
    shutter press, about 40-45M instructions after eRecordMode turns 0x2c.
    Replace this test with the real movie check once the board models the DMA.
    """
    for camera in (mod_board, stock_board):
        to_movie(camera)
        calls = camera.word(camera.symbols['date_folders_calls']) if camera.symbols else None
        with pytest.raises(NativeError, match='Unmodeled PL330 instruction 0x5c'):
            shutter_start(camera)
            for _ in range(20):
                camera.run(5_000_000)
        assert camera.files() == camera.before, 'the movie path touched the card'
        assert movies(camera) == []
        if camera.symbols:
            assert camera.word(camera.symbols['date_folders_calls']) == calls == 0
            assert camera.bytes(CONTEXT + SUFFIX, 5) == b'_FUJI'


@pytest.mark.xfail(strict=True, raises=NativeError,
                   reason='the board refuses the movie path at PL330 0x5c before any card write')
def test_movie_recording_puts_a_dated_folder_on_the_card(mod_board):
    """Intended case 1: with no still before it, the movie gets stock's folder."""
    camera = mod_board
    to_movie(camera)
    shutter_start(camera)
    for _ in range(200):
        camera.run(10_000_000)
        if movies(camera):
            break
    assert len(movies(camera)) == 1, 'no movie on the card'
