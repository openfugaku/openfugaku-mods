"""Native X-T20 recipe QR scan backend: grey control, then a QR scene.

The graph board takes its sensor scene only at construction
(`sensor_image`), so the control (plain grey) and the QR scene are two
boots of the same built card. The backend has no UI in this task: the
host drives the decided API (FM_RecipeQrScan_start/poll/stop) through the
probe block's request seam, which the guest supervisor runs in task
context (qr_scan_xpp.h). Values are probed live before assertions.
"""
import base64
import json
import os
import struct
from pathlib import Path

import numpy as np
import pytest
from PIL import Image
import zxingcpp

from decomp.mods.focalized_ui.tests.xt20_prebuilt import prebuilt_xt20_image
from tools import firmware_registry as registry
from tools.sd_boot import xpp_mods
from tools import stock_facts

FIRMWARE = 'xt20-211'
# Card selection for the prebuilt image (FUJIMOD_XT20_TEST_IMAGE, as in
# focalized-ui's receive-by-sound test): recipes, focalized-ui and
# recipe-qr-import, plus what they require (fujimod, controls and
# sd-boot-v2-runtime, projected by the build).
WIDTH, HEIGHT = 720, 480
SETTINGS = b'{"ui":{"grouped_shooting_menu":false},"recipes":{"stock_imported":true}}'

RECIPE = {
    'v': 1, 'name': 'Kodachrome 64', 'author': 'Photographer',
    'film_simulation': 'Classic Chrome', 'dynamic_range': 'dr200',
    'white_balance': 'daylight', 'white_balance_red': 2, 'white_balance_blue': -5,
    'highlight': 0, 'shadow': 1, 'color': 2, 'sharpness': 1, 'high_iso_nr': -2,
    'iso': -1, 'auto_iso1': {'base': 200, 'maximum': 3200, 'min_shutter_denominator': 60},
    'exposure_compensation_thirds': -1,
}

# FM_RecipeQrScanProbe word offsets (qr_scan_xpp.h).
PROBE_WORDS = (
    'request', 'start_result', 'poll_result', 'request_done', 'armed', 'want_armed',
    'extension_status', 'extension_error', 'worker_active', 'scan_width', 'scan_height',
    'held_bytes', 'copies', 'copy_refused', 'frames_seen', 'detections', 'candidates',
    'results', 'detect_ticks_last', 'detect_ticks_max', 'layout_refused', 'last_width',
    'last_rows', 'result_ready', 'result_length',
)
PROBE_URL_OFFSET = 100
PROBE_TAIL_OFFSET = 100 + 3200     # decimate_mode, read_fail, raw_fail, crop_fallbacks, area w/h, arena_bytes


def share_url(recipe):
    raw = json.dumps(recipe, separators=(',', ':')).encode()
    bits = ''.join(f'1{byte:08b}' for byte in raw)
    bits += '0' * (-len(bits) % 8)
    compressed = int(bits, 2).to_bytes(len(bits) // 8, 'big')
    payload = base64.urlsafe_b64encode(compressed).rstrip(b'=').decode()
    return f'https://fujimod.com/recipe#?v1={payload}'


def scene_rgb(url=None, scale=4):
    image = Image.new('RGB', (WIDTH, HEIGHT), (180, 180, 180))
    if url is not None:
        code = zxingcpp.create_barcode(url, zxingcpp.BarcodeFormat.QRCode)
        raster = Image.fromarray(np.asarray(zxingcpp.write_barcode_to_image(code, scale=scale)))
        image.paste(raster, ((WIDTH - raster.width) // 2, (HEIGHT - raster.height) // 2))
    return image.tobytes()


@pytest.fixture(scope='session')
def card(tmp_path_factory):
    build = prebuilt_xt20_image()
    manifest = json.loads((build / 'manifest.json').read_text())
    assert not [r for r in manifest.get('availability', []) if not r['available']], manifest
    target = json.loads((registry.ROOT / 'decomp/mods/targets' / f'{FIRMWARE}.json').read_text())
    symbols = {n: int(v, 16) for n, v in {**target['symbols'], **manifest['symbols']}.items()}
    for name in ('FM_RecipeQrScan_start', 'FM_RecipeQrScan_stop', 'FM_RecipeQrScan_poll',
                 'FM_RecipeQrScan_probe', 'FM_RecipeQrScan_observed'):
        assert name in symbols, name
    root = tmp_path_factory.mktemp('xt20-qr-scan')
    xpp_mods.compose_card(FIRMWARE, build, root / 'card')
    pack = (build / 'extensions.bin').read_bytes()
    return (root / 'card' / 'ffboot.bin').read_bytes(), symbols, pack, build


class QrCamera:
    def __init__(self, board, facts, samples, symbols):
        from decomp.mods.lib.menu.xpp.tests.xt20_camera import Camera
        self.native = Camera(board, facts, samples)
        self.board = board
        self.symbols = symbols
        self.probe_addr = symbols['FM_RecipeQrScan_probe'] & ~1

    def run(self, instructions):
        self.native.run(instructions)
        assert self.board.failure is None, self.board.failure

    def probe(self):
        words = struct.unpack('<25I', bytes(self.board.read_physical(self.probe_addr, 100)))
        tail = struct.unpack('<7I', bytes(self.board.read_physical(
            self.probe_addr + PROBE_TAIL_OFFSET, 28)))
        state = dict(zip(PROBE_WORDS, words))
        (state['decimate_mode'], state['read_fail'], state['raw_fail'],
         state['crop_fallbacks'], state['area_width'], state['area_height'],
         state['arena_bytes']) = tail
        for key in ('start_result', 'poll_result', 'extension_error', 'result_length'):
            if state[key] >= 1 << 31:
                state[key] -= 1 << 32
        return state

    def url(self):
        raw = bytes(self.board.read_physical(self.probe_addr + PROBE_URL_OFFSET, 3200))
        return raw.split(b'\0', 1)[0].decode()

    def set_decimate(self, enabled):
        self.board.write_physical(self.probe_addr + PROBE_TAIL_OFFSET,
                                  struct.pack('<I', 1 if enabled else 0))

    def request(self, code):
        self.board.write_physical(self.probe_addr, struct.pack('<I', code))

    def wait_request(self, code, label, chunks=100):
        before = self.probe()['request_done']
        self.request(code)
        for _ in range(chunks):
            self.run(10_000_000)
            state = self.probe()
            if state['request_done'] > before:
                return state
        raise AssertionError((label, self.probe()))

    def wait_until(self, predicate, label, chunks=300):
        for _ in range(chunks):
            if predicate(self.probe()):
                return self.probe()
            self.run(10_000_000)
        raise AssertionError((label, self.probe()))

    def save_shot(self, tmp_path, name):
        path = tmp_path / name
        self.native.save(path)
        shots = os.environ.get('QR_SCAN_SHOTS')
        if shots:
            Path(shots).mkdir(parents=True, exist_ok=True)
            self.native.save(Path(shots) / name)
        return path


def boot(card, scene, tmp_path):
    from tools import verify_sd_boot_v1_xpp_emulator as verify
    ffboot, symbols, pack, _build = card
    board, options, result = verify.ready_board(
        FIRMWARE, ffboot, 600_000_000, 10_000_000,
        sensor_image=(WIDTH, HEIGHT, scene),
        card_files={'lib/EXTENSIO.BIN': pack, 'FUJIMOD/SETTINGS.JSN': SETTINGS},
        private=True)
    assert result['failure'] is None and result['rec_reached_at'] is not None, result
    facts = json.loads(stock_facts.firmware_file(registry.load(FIRMWARE), 'facts.json').read_text())['facts']
    cam = QrCamera(board, facts, options['xpp_adc']['samples'], symbols)
    cam.native.focus_manual()
    cam.run(400_000_000)
    # Live-view exposure settles slowly on a QR scene (black flicker first):
    # wait until the corner background is actually exposed.
    for _ in range(20):
        if cam.native.frame and cam.native.pixel(60, 60)[0] > 80:
            break
        cam.run(200_000_000)
    return cam


def arm(cam):
    state = cam.wait_request(1, 'start')
    assert state['start_result'] == 0, state
    return cam.wait_until(lambda p: p['worker_active'] and p['armed'] and p['extension_status'] == 2,
                          'armed with extension loaded')


def disarm(cam):
    cam.wait_request(3, 'stop')
    return cam.wait_until(
        lambda p: not p['worker_active'] and not p['armed'] and not p['want_armed']
        and p['held_bytes'] == 0 and p['extension_status'] == 0, 'disarmed, memory released')


def measure_copy_instructions(cam, label):
    """Guest instructions from observer entry to the copyFrame return.

    The observer contains two register-indirect Thumb calls (BLX r3: the
    supervisor start near the entry and copyFrame); the copy cost is the
    entry to the return of the second. Returns the median delta or None
    when the points never pair (reported, not asserted away).
    """
    board = cam.board
    entry = cam.symbols['FM_RecipeQrScan_observed'] & ~1
    code = bytes(board.read_physical(entry, 1024))
    blx = [entry + i for i in range(0, len(code) - 1, 2)
           if struct.unpack_from('<H', code, i)[0] == 0x4798]
    print(f'{label}: BLX r3 sites at {[hex(a) for a in blx]}', flush=True)
    if len(blx) < 2:
        return None
    points = [entry & ~1, blx[1] + 2]
    deltas, pending = [], None
    board.native.instruction_points(0, points)
    try:
        end = board.instructions + 400_000_000
        while board.instructions < end and len(deltas) < 8:
            board.run(1_000_000)
            assert board.failure is None, board.failure
            while event := board.native.instruction_event():
                core, pc = event
                board.native.instruction_resume(*event)
                if core != 0:
                    continue
                if pc == points[0]:
                    pending = board.instructions
                elif pc == points[1] and pending is not None:
                    if board.instructions > pending:
                        deltas.append(board.instructions - pending)
                    pending = None
    finally:
        board.native.instruction_points(0, [])
    if not deltas:
        print(f'{label}: no entry/return pairs observed', flush=True)
        return None
    deltas.sort()
    median = deltas[len(deltas) // 2]
    print(f'{label}: copy instruction deltas {deltas} median {median}', flush=True)
    return median


@pytest.mark.timeout(1800, method='thread')
def test_xt20_qr_scan_grey_control(card, tmp_path):
    # Control first: armed on a plain grey scene, poll stays 0.
    cam = boot(card, scene_rgb(), tmp_path)
    try:
        cam.save_shot(tmp_path, 'grey.png')
        # Decimated comparison mode first (360x240): polls stay 0 on grey.
        cam.set_decimate(True)
        state = arm(cam)
        assert (state['scan_width'], state['scan_height']) == (360, 240), state
        for _ in range(2):
            cam.run(50_000_000)
            state = cam.wait_request(2, 'poll grey decimated', chunks=50)
            assert state['poll_result'] == 0, state
        decimate_copy = measure_copy_instructions(cam, 'grey decimated copy')
        state = disarm(cam)
        assert state['held_bytes'] == 0 and state['extension_status'] == 0, state
        # Production crop mode (480x480): polls stay 0 on grey.
        cam.set_decimate(False)
        state = arm(cam)
        assert (state['scan_width'], state['scan_height']) == (480, 480), state
        for _ in range(4):
            cam.run(50_000_000)
            state = cam.wait_request(2, 'poll grey', chunks=50)
            assert state['poll_result'] == 0, state
        state = cam.probe()
        assert state['copies'] > 0 and state['detections'] > 0, state
        assert state['candidates'] == 0 and state['results'] == 0, state
        crop_copy = measure_copy_instructions(cam, 'grey crop copy')
        state = disarm(cam)
        copies = state['copies']
        cam.run(200_000_000)
        assert cam.probe()['copies'] == copies, cam.probe()
        print(f'grey control: {state} decimated-copy-instructions={decimate_copy} '
              f'crop-copy-instructions={crop_copy}', flush=True)
    finally:
        cam.board.close()


@pytest.mark.timeout(1800, method='thread')
def test_xt20_qr_scan_reads_the_url(card, tmp_path):
    # QR scene: the backend returns exactly the share URL.
    url = share_url(RECIPE)
    cam = boot(card, scene_rgb(url), tmp_path)
    try:
        cam.save_shot(tmp_path, 'qr.png')
        state = arm(cam)
        assert (state['scan_width'], state['scan_height']) == (480, 480), state
        got = None
        for _ in range(120):
            cam.run(20_000_000)
            state = cam.wait_request(2, 'poll qr', chunks=50)
            if state['poll_result'] > 0:
                got = cam.url()
                break
        assert got == url, (got, cam.probe())
        state = cam.probe()
        assert state['poll_result'] == len(url), state
        assert state['results'] >= 1, state      # `candidates` is the last pass's, not this one's
        assert state['copies'] >= 1 and state['detections'] >= 1, state
        # What a page marks over live view: the crop.
        assert (state['area_width'], state['area_height']) == (480, 480), state
        crop_copy = measure_copy_instructions(cam, 'qr crop')
        print(f'qr: url_len={len(url)} detect_ticks_last={state["detect_ticks_last"]} '
              f'detect_ticks_max={state["detect_ticks_max"]} copies={state["copies"]} '
              f'held_bytes={state["held_bytes"]} crop-copy-instructions={crop_copy} '
              f'read_fail={state["read_fail"]} raw_fail={state["raw_fail"]}', flush=True)
        state = disarm(cam)
        copies = state['copies']
        cam.run(200_000_000)
        assert cam.probe()['copies'] == copies, cam.probe()
        assert cam.board.failure is None, cam.board.failure
    finally:
        cam.board.close()


def poll_url(cam, rounds):
    for _ in range(rounds):
        cam.run(20_000_000)
        if cam.wait_request(2, 'poll qr in menu', chunks=50)['poll_result'] > 0:
            return cam.url()
    return None


@pytest.mark.timeout(1800, method='thread')
def test_xt20_qr_scan_reads_a_fine_code_in_the_menu(card, tmp_path):
    """With a menu open (where the import page lives) the heap has no block for
    the crop; it lies in the still effects' scratch. The code's modules are
    3 pixels wide, too fine for the decimated copy."""
    if 'FM_XppStillArena_reserve' not in card[1]:
        pytest.skip('a card without still effects has no scratch for the crop')
    url = share_url(RECIPE)
    cam = boot(card, scene_rgb(url, scale=3), tmp_path)
    try:
        cam.native.press('EXE_M', hold=30_000_000, after=300_000_000)
        cam.save_shot(tmp_path, 'qr-menu.png')
        cam.set_decimate(True)
        state = arm(cam)
        assert (state['scan_width'], state['scan_height']) == (360, 240), state
        coarse = poll_url(cam, 30)
        state = cam.probe()
        print(f'menu, decimated: read={coarse is not None} detections={state["detections"]} '
              f'read_fail={state["read_fail"]}', flush=True)
        assert state['detections'] > 3 and coarse is None, state
        disarm(cam)
        cam.set_decimate(False)
        # Twice: the scratch comes back and can be taken again.
        for attempt in range(2):
            state = arm(cam)
            assert (state['scan_width'], state['scan_height']) == (480, 480), state
            assert state['crop_fallbacks'] == 0 and state['arena_bytes'] == 480 * 480 * 2, state
            got = poll_url(cam, 120)
            assert got == url, (attempt, got, cam.probe())
            state = cam.probe()
            assert (state['area_width'], state['area_height']) == (480, 480), state
            print(f'menu, crop: detections={state["detections"]} '
                  f'detect_ticks_max={state["detect_ticks_max"]}', flush=True)
            state = disarm(cam)
            assert state['held_bytes'] == 0 and state['arena_bytes'] == 0, state
            assert (state['area_width'], state['area_height']) == (0, 0), state
        assert cam.board.failure is None, cam.board.failure
    finally:
        cam.board.close()
