"""X-T20 movie standby captures a microphone scene through the stock DMA ring."""

import json
import math
import os
from pathlib import Path
import struct
import wave

import pytest

from decomp.mods.lib.menu.xpp.tests.xt20_camera import boot_seeded
from decomp.mods.date_folders.xpp.tests.date_folders_camera import Camera
from decomp.mods.date_folders.xpp.tests.test_date_folders_movies import drive_dial
from tools import firmware_registry as registry
from tools.sd_boot import xpp_mods, xpp_test_inputs

FIRMWARE = 'xt20-211'
pytestmark = [
    pytest.mark.skipif(xpp_test_inputs.missing() is not None, reason='needs X-T20 graph inputs'),
    pytest.mark.timeout(180),
]
RATE = 48_000
BLOCK_BYTES = RATE * 4
TICKS_PER_SECOND = 48_000_000
WAVE_COMPLETE = 0xffa4e0
RECORDER_READ = 0x1a80bf4
RECORDER_WRITE = 0x1a80b2c


class TraceCamera(Camera):
    """Native instruction witnesses without instrumenting bulk memory traffic."""

    _trace = None

    def trace(self, *addresses):
        for core in range(len(self.board.native.instructions)):
            self.board.native.instruction_points(core, list(addresses))
        self._trace = {}

    def run(self, instructions):
        if self._trace is None:
            super().run(instructions)
            return
        native = self.board.native
        for _ in range(instructions // 1_000_000):
            super().run(1_000_000)
            while (event := native.instruction_event()) is not None:
                core, address = event
                self._trace.setdefault(address, []).append(self.board.virtual_ticks)
                native.instruction_resume(core, address)

    def ticks(self, address):
        assert address in self._trace, (hex(address), self._trace)
        return self._trace[address]


@pytest.fixture(scope='module')
def probe_build():
    image = os.environ.get('FUJIMOD_XT20_AUDIO_PROBE_IMAGE')
    if not image:
        pytest.skip('set FUJIMOD_XT20_AUDIO_PROBE_IMAGE to the X-T20 audio reader-probe image')
    directory = Path(image)
    assert (directory / 'mods.elf').is_file(), directory
    symbols = json.loads((directory / 'manifest.json').read_text())['symbols']
    return directory, {name: int(address, 16) for name, address in symbols.items()}


def boot(tmp_path, probe_build, microphone_wav=None):
    directory, symbols = probe_build
    output = tmp_path / 'sd-card'
    xpp_mods.compose_card(FIRMWARE, directory, output)
    board, options = boot_seeded((output / 'ffboot.bin').read_bytes(), {},
                                 microphone_wav=microphone_wav)
    camera = TraceCamera(board, options, symbols)
    camera.run(400_000_000)
    return camera


def capture(camera, seconds):
    board = camera.board
    assert camera.word(WAVE_COMPLETE) == 0
    assert camera.word(camera.symbols['audio_probe_blocks']) == 0
    drive_dial(camera)
    start = board.virtual_ticks
    chunks = []
    completions = []
    recorder_cursors = set()
    while board.virtual_ticks < start + seconds * TICKS_PER_SECOND:
        camera.run(2_000_000)
        recorder_cursors.add((camera.word(RECORDER_READ), camera.word(RECORDER_WRITE)))
        complete = camera.word(WAVE_COMPLETE)
        if complete != len(completions):
            assert complete == len(completions) + 1
            completions.append(board.virtual_ticks)
        count = probe_word(camera, 'blocks')
        if count != len(chunks):
            assert count == len(chunks) + 1
            frames = probe_word(camera, 'frames')
            assert 0 < frames <= RATE
            address = probe_word(camera, 'samples')
            chunks.append((board.virtual_ticks, complete, camera.bytes(address, frames * 4)))
    return chunks, completions, recorder_cursors


@pytest.fixture
def tone(tmp_path):
    # Offset the channels and encode the second in the gain so byte comparison
    # detects channel swaps, replayed blocks and gaps, as well as a lost tone.
    path = tmp_path / 'tone.wav'
    blocks = []
    for second in range(8):
        period = b''.join(struct.pack(
            '<hh', round((6000 + second * 200) * math.sin(math.tau * frame / 48)),
            round(4000 * math.cos(math.tau * frame / 48)),
        ) for frame in range(48))
        blocks.append(period * (RATE // 48))
    with wave.open(str(path), 'wb') as out:
        out.setparams((2, 2, RATE, 0, 'NONE', 'not compressed'))
        out.writeframes(b''.join(blocks))

    return path, blocks


def test_movie_standby_reader_returns_stereo_wav(tmp_path, probe_build, tone):
    path, blocks = tone
    # Begin the tone mid-block. A poisoned buffer distinguishes captured
    # silence from a zero-initialized or previously used destination.
    blocks[0] = bytes(BLOCK_BYTES // 2) + blocks[0][BLOCK_BYTES // 2:]
    with wave.open(str(path), 'wb') as out:
        out.setparams((2, 2, RATE, 0, 'NONE', 'not compressed'))
        out.writeframes(b''.join(blocks))
    camera = boot(tmp_path, probe_build, microphone_wav=path)
    try:
        for index in range(7):
            camera.board.write_physical(0x28000000 + index * 0x24b6000, b'\xa5' * BLOCK_BYTES)
        actual, completed, recorder_cursors = capture(camera, 8.5)
        assert len(completed) >= 7
        for first, second in zip(completed, completed[1:]):
            assert abs(second - first - TICKS_PER_SECOND) < TICKS_PER_SECOND // 10
        reads, writes = zip(*recorder_cursors)
        assert len(set(reads)) >= 5
        assert len(set(writes)) >= 5
        stream = b''.join(pcm for _, _, pcm in actual)
        first_block_partial = b''.join(pcm for _, complete, pcm in actual if complete == 0)
        assert BLOCK_BYTES // 2 < len(first_block_partial) < BLOCK_BYTES
        assert len(stream) >= 7 * BLOCK_BYTES
        assert stream == b''.join(blocks)[:len(stream)]
        print(f'{len(first_block_partial) // 4} frames returned before the first completion, '
              f'{len(stream) // 4} bit-exact movie frames across {len(actual)} reads')
    finally:
        camera.board.close()


def test_movie_standby_reader_defaults_to_silence(tmp_path, probe_build):
    camera = boot(tmp_path, probe_build)
    try:
        actual, _, _ = capture(camera, 3)
        assert actual
        assert all(pcm == bytes(len(pcm)) for _, _, pcm in actual)
    finally:
        camera.board.close()


SOUND_STATE = 0xff4ed8
WAVE_STATE = 0xffa49c
DRIVER_STATE = 0xf7cc6c
MENU_OPEN = 0x113b0d0
WAVE_DESCRIPTORS = 0xffa4f4
RECORDER_RING = 0x1a80a78


def await_state(camera, condition, seconds=4):
    limit = camera.board.virtual_ticks + seconds * TICKS_PER_SECOND
    while not condition():
        assert camera.board.virtual_ticks < limit, 'timed out waiting for audio state'
        camera.run(5_000_000)


def command(camera, value):
    camera.set_word(camera.symbols['audio_probe_command'], value)


def probe_word(camera, name):
    return camera.word(camera.symbols[f'audio_probe_{name}'])


def start_owned(camera):
    command(camera, 1)
    await_state(camera, lambda: probe_word(camera, 'command') == 4)
    assert probe_word(camera, 'start_result') == 0
    assert (camera.bytes(SOUND_STATE, 1), camera.bytes(WAVE_STATE, 1)) == (b'\x03', b'\x02')


def idle(camera):
    return (camera.bytes(SOUND_STATE, 1), camera.bytes(WAVE_STATE, 1),
            camera.bytes(DRIVER_STATE, 1)) == (b'\x01', b'\x01', b'\x00')


def record_snapshot(camera):
    return camera.bytes(RECORDER_RING, 0x18c), camera.bytes(0x1a86290, 16)


def stop_owned(camera):
    command(camera, 2)
    await_state(camera, lambda: probe_word(camera, 'command') == 3)
    assert idle(camera)
    dma = json.loads(camera.board.native.device_states('pl330'))[0]['threads']
    assert not dma[2]['running']
    assert camera.bytes(WAVE_COMPLETE, 12) == bytes(12)
    assert camera.bytes(0xffaaf4, 12) == bytes(12)


def test_stills_rec_wav_and_quiescent_stop(tmp_path, probe_build, tone):
    path, expected = tone
    camera = boot(tmp_path, probe_build, microphone_wav=path)
    try:
        assert idle(camera)
        baseline = record_snapshot(camera)
        start_owned(camera)
        actual = bytearray()
        want = b''.join(expected)
        count = 0
        while len(actual) < 7 * BLOCK_BYTES:
            await_state(camera, lambda: probe_word(camera, 'blocks') > count)
            count += 1
            assert probe_word(camera, 'blocks') == count
            frames = probe_word(camera, 'frames')
            assert frames >= 2400 and frames % 2400 == 0
            samples = camera.bytes(probe_word(camera, 'samples'), frames * 4)
            assert samples == want[len(actual):len(actual) + len(samples)], (count, frames)
            actual.extend(samples)
        stop_owned(camera)
        assert record_snapshot(camera) == baseline
        print(f'{len(actual) // 4} bit-exact stills frames across {count} reads')

    finally:
        camera.board.close()


SOUND_CLOSE = 0xcc8ff0
WAVE_CLOSE = 0xcd5988
RECORDER_OPEN = 0x1678b0c
WAVE_PUBLISH = 0xcd5a04
WAVE_FINISH = 0xcd5678


def movie_observation(camera):
    camera.trace(SOUND_CLOSE, WAVE_CLOSE, RECORDER_OPEN, WAVE_PUBLISH, WAVE_FINISH)
    drive_dial(camera)
    tick = camera.board.virtual_ticks
    await_state(camera, lambda: camera.word(WAVE_DESCRIPTORS) == 0x28000000 and
                camera.word(WAVE_COMPLETE) != 0)
    await_state(camera, lambda: camera.word(RECORDER_READ) != 0)
    descriptors = struct.unpack('<9I', camera.bytes(WAVE_DESCRIPTORS, 36))
    assert descriptors[::3] == (0x28000000, 0x2a4b6000, 0x2c96c000)
    assert descriptors[1::3] == (RATE,) * 3
    stock_open = camera.ticks(RECORDER_OPEN)[0]
    stock_descriptor = next(t for t in camera.ticks(WAVE_PUBLISH) if t >= stock_open)
    completion = next(t for t in camera.ticks(WAVE_FINISH) if t >= stock_descriptor)
    return (completion - tick, completion - stock_descriptor, descriptors,
            camera.bytes(WAVE_COMPLETE, 12), camera.word(RECORDER_READ),
            camera.word(RECORDER_WRITE))


def test_movie_dial_hands_back_owned_capture(tmp_path, probe_build):
    camera = boot(tmp_path, probe_build)
    try:
        start_owned(camera)
        await_state(camera, lambda: probe_word(camera, 'blocks') > 0)
        observed = movie_observation(camera)
        close = max(camera.ticks(WAVE_CLOSE)[0], camera.ticks(SOUND_CLOSE)[0])
        stock = camera.ticks(RECORDER_OPEN)[0]
        assert close <= stock
        print('MOV dial during capture:', observed, 'close tick', close, 'stock open tick', stock)
    finally:
        camera.board.close()


def test_movie_after_owned_stop_matches_stock(tmp_path, probe_build):
    from fujimod import recovery

    camera = boot(tmp_path, probe_build)
    try:
        start_owned(camera)
        await_state(camera, lambda: probe_word(camera, 'blocks') > 0)
        stop_owned(camera)
        observed = movie_observation(camera)
    finally:
        camera.board.close()

    source = registry.source_path(registry.load(FIRMWARE)).read_bytes()
    ffboot = recovery.build(FIRMWARE, source)['ffboot.bin']
    board, options = boot_seeded(ffboot, {})
    stock = TraceCamera(board, options, {})
    try:
        stock.run(400_000_000)
        expected = movie_observation(stock)
    finally:
        board.close()
    print('MOV from stopped and stock:', observed, expected)
    assert observed[2:] == expected[2:]
    assert abs(observed[1] - expected[1]) < TICKS_PER_SECOND // 20
    assert abs(observed[0] - expected[0]) < TICKS_PER_SECOND // 5


@pytest.mark.parametrize('key', ['K_PLAY', 'DISP_B'])
def test_owned_handoff_from_open_menu(tmp_path, probe_build, key):
    camera = boot(tmp_path, probe_build)
    try:
        camera.press('EXE_M', after=40_000_000)
        await_state(camera, lambda: camera.bytes(MENU_OPEN, 1) == b'\x01')
        start_owned(camera)
        await_state(camera, lambda: probe_word(camera, 'blocks') > 0)
        transitions = (0xc08b64, 0xbfb348) if key == 'K_PLAY' else (0x138ee58, 0x138ee98)
        camera.trace(WAVE_CLOSE, SOUND_CLOSE, *transitions)
        camera.press(key, after=40_000_000)
        await_state(camera, lambda: idle(camera) and camera.bytes(MENU_OPEN, 1) == b'\x00')
        if key == 'K_PLAY':
            assert camera.wait_mode('play')
        closed = max(camera.ticks(WAVE_CLOSE)[0], camera.ticks(SOUND_CLOSE)[0])
        reached = [t for address in transitions for t in camera._trace.get(address, [])]
        assert reached and closed <= min(reached), camera._trace
        print(key, 'close tick', closed, 'stock transition tick', min(reached))
    finally:
        camera.board.close()


@pytest.mark.parametrize('beep', [0xba, 0xc5, 0xbb], ids=['af', 'confirmation', 'electronic-shutter'])
def test_owned_capture_yields_to_stock_beep_request(tmp_path, probe_build, beep):
    camera = boot(tmp_path, probe_build)
    try:
        start_owned(camera)
        await_state(camera, lambda: probe_word(camera, 'blocks') > 0)
        command(camera, beep)
        await_state(camera, lambda: probe_word(camera, 'command') == 5)
        await_state(camera, lambda: camera.bytes(0x11dfd94, 1) == b'\x02')
        assert camera.bytes(SOUND_STATE, 1) == b'\x01'
        count = probe_word(camera, 'blocks')
        print(hex(beep), 'playback request active at', camera.board.virtual_ticks,
              'WAVE', camera.bytes(WAVE_STATE, 1).hex())
        camera.run(40_000_000)
        assert count == probe_word(camera, 'blocks')
        threads = json.loads(camera.board.native.device_states('pl330'))[0]['threads']
        print('PL330 audio channels:', [(row['bytes'], hex(row['dar']), row['running'])
                                       for row in threads[2:4]])
    finally:
        camera.board.close()


def test_owned_handoff_to_native_shutdown_request(tmp_path, probe_build):
    from fujimod._native.emulator import NativeError

    camera = boot(tmp_path, probe_build)
    try:
        start_owned(camera)
        await_state(camera, lambda: probe_word(camera, 'blocks') > 0)
        stock_shutdown = 0x156d2a8  # first original instruction after the guarded hook
        camera.trace(WAVE_CLOSE, SOUND_CLOSE, stock_shutdown)
        command(camera, 6)
        try:
            await_state(camera, lambda: probe_word(camera, 'command') == 7)
        except NativeError as error:
            assert 'supply off: power hold' in str(error)
        else:
            assert probe_word(camera, 'start_result') == 0
        closed = max(camera.ticks(WAVE_CLOSE)[0], camera.ticks(SOUND_CLOSE)[0])
        request = camera.ticks(stock_shutdown)[0]
        assert closed <= request
        print('shutdown close tick', closed, 'stock submit tick', request)
    finally:
        camera.board.close()


def test_stills_capture_in_setup_from_rec(tmp_path, probe_build):
    from decomp.mods.lib.menu.xpp.tests.xt20_menu import SETUP_TAB, move_to, step

    camera = boot(tmp_path, probe_build)
    try:
        step(camera, 'EXE_M')
        step(camera, 'LEFT')
        move_to(camera, SETUP_TAB)
        step(camera, 'RIGHT')
        assert camera.wait_mode('setup_rec')
        assert camera.bytes(0x11cf044, 2) == b'\x05\x03'
        baseline = record_snapshot(camera)
        start_owned(camera)
        await_state(camera, lambda: probe_word(camera, 'blocks') > 0)
        stop_owned(camera)
        assert record_snapshot(camera) == baseline
    finally:
        camera.board.close()
