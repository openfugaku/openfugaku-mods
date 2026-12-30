"""Native X-T20 report menu, display and SD card checks."""
import base64
from hashlib import file_digest, sha256
import importlib
import io
import json
import os
from pathlib import Path
import tarfile
from urllib.parse import parse_qs, urlsplit

import pytest

from decomp.tools import mod_ninja_xpp
from tools import firmware_registry as registry
from tools.sd_boot import xpp_mods

FIRMWARE = 'xt20-211'
MODS = ('bug-report', 'usb-debug')
NATIVE = importlib.import_module('decomp.mods.usb-debug.xpp.tests.test_native')
REQUEST = mod_ninja_xpp.Request(MODS, target=FIRMWARE, region='located-0')
# Stock message-queue words happen to fall inside the broad custom slots watch:
# the enqueue/dequeue cursors, the entry count both update (str at +0x148), and the
# header metering_queue_receive copies into its caller's buffer. Which values they
# hold at the end depends on the messages in flight. Their instruction ranges are
# pinned by the byte test.
QUEUE_CURSOR_WRITERS = {
    0x1158380: {0xc7b750, 0xc7b758},
    0x1158384: {0xc7b8e4, 0xc7b8f4},
    0x1158388: {0xc7b768, 0xc7b908},
    0x1157f58: {0xce2f98, 0xce2fa0, 0xce2fa8},
}


@pytest.fixture(scope='module')
def build():
    directory = mod_ninja_xpp.build(REQUEST)
    manifest = json.loads((directory / 'manifest.json').read_text())
    return directory, manifest


@pytest.fixture(scope='module')
def card(build, tmp_path_factory):
    directory, manifest = build
    root = tmp_path_factory.mktemp('xt20-bug-report')
    xpp_mods.compose_card(FIRMWARE, directory, root / 'card')
    return (root / 'card' / 'ffboot.bin').read_bytes(), manifest


def test_build_declares_only_sd_card_archive(build):
    directory, manifest = build
    report = next(item for item in manifest['audit']['mods'] if item['name'] == 'bug-report')
    # The shared menu checkpoint inherits these two stock settings banks.
    assert report['persistent_writes'] == [
        {'name': 'settings_bank0', 'start': '0x114c36c', 'end': '0x114da94'},
        {'name': 'settings_bank_slots', 'start': '0x114da94', 'end': '0x11593d4'},
    ]
    assert report['exceptions'] == []
    assert 'bug_report_item' in manifest['symbols']
    assert 'bug_report_shortcut' not in manifest['symbols']
    assert 'x70_file_api' not in manifest['symbols']
    inventory = json.loads((directory / 'menu-manifest.json').read_text())
    assert 'bug_report_item' in json.dumps(inventory)
    assert 'BUG REPORT SHORTCUT' not in json.dumps(inventory)


def test_report_target_facts_match_stock():
    entry = registry.load(FIRMWARE)
    with registry.source_path(entry).open('rb') as source:
        assert file_digest(source, 'sha256').hexdigest() == entry['source']['sha256']
    target = xpp_mods.load_target(FIRMWARE)
    stock = xpp_mods.stock_image(FIRMWARE)
    assert int(target['symbols']['report_lcd_output_registers'], 16) == 0xfff64000
    assert int(target['symbols']['report_sd_card_present_state'], 16) == 0xfff92224
    ranges = {
        # Mounted device and volume flags, free bytes and cluster size.
        (0x9652e8, 0x965a7c): '19abdd7e9a2eebb4d9c3c43b889949ec0836217664c17f39aaec4fb8532ba473',
        (0x965a7c, 0x965b7c): '0fe7664bf34055afd03af5f371b9a81923e63c66a5ee8f5aa3d31643401f1e94',
        (0x96a9bc, 0x96abcc): '33221243418086aebf567dd4ac5e64dd18623e85f5b860a36f823904a3427a4f',
        (0x9734bc, 0x9736a0): '2edfbd99d82dddb011f81fac8d4f9300e153f5c64b8dc8fbe74b465fa8f01928',
        # LCD register publication, SDHCI status and write protection.
        (0xca47ec, 0xca6154): '8f24fd9fb2436f6dd06653faafe07212f6a4d4c52e344af87a31e5e565458405',
        (0xc65d90, 0xc65d9c): '23eb831fc162b7327dcd8e641fee49abcdcfd9a2b0fb5a9e663bf472d36fa9c3',
        (0xc63d94, 0xc63e20): '0fe2d3d1c8a00da09c9a99e1f215dd34fe66d2de604371912fb542a657c7c4f7',
        # Native 16-entry message queue inside the coarse slots watch.
        (0xc7b6b0, 0xc7b784): '571b1c7791e9d1820369f65141fa10b2c2c676ba40f5a788ed0d724d301b4143',
        (0xc7b874, 0xc7b924): 'b0915309bbd05a63d5a55f1068c76698be77b4a7118d0c2ffae2990fb3e4f68a',
        (0xc73eac, 0xc73ebc): 'fab99704a5815b8cc1e7be824ce471a9e66962fac2d88cf0167001b1d479c3e5',
        # metering_queue_receive up to its header stores (strh/strb/strb into the caller's buffer).
        (0xce2f34, 0xce2fac): '4b512882c6bd87099626617a7a24e1285c1ec6d23b02bb805977e41a270b147a',
    }
    for (start, end), expected in ranges.items():
        assert sha256(stock[start:end]).hexdigest() == expected, hex(start)


def word(board, address):
    return int.from_bytes(board.read_memory(address, 4, 0), 'little')


def wait_frame(board, predicate, diagnostic=None, deadline_seconds=10):
    from PIL import Image

    image = None
    deadline = board.virtual_ticks + 144_000_000 * deadline_seconds
    while board.virtual_ticks < deadline:
        board.run(1_000_000, pause_at_tick=deadline)
        assert board.failure is None, board.failure
        for output, _, width, height, rgba in board.native.take_frames():
            if output == 0 and (width, height) == (720, 480):
                image = Image.frombytes('RGBA', (width, height), bytes(rgba), 'raw', 'BGRA')
                if predicate(image):
                    return image
    pytest.fail(f'No matching 720x480 frame. {diagnostic(image) if diagnostic else None}')


def open_developer(board, inputs, menu, symbols):
    settings = NATIVE.enter_mod_settings(board, inputs, menu, symbols)
    developer = next(row['index'] for row in settings['rows']
                     if NATIVE.mod_label(board, symbols, row) == 'DEVELOPER SETTING')
    return NATIVE.enter_row(board, inputs, menu, developer)


def report_asset(root, name, image):
    folder = Path(os.environ.get('FUJIMOD_BUG_REPORT_CAPTURES', root))
    folder.mkdir(parents=True, exist_ok=True)
    image.save(folder / name)


def decode_report(image):
    import zxingcpp

    qr = zxingcpp.read_barcode(image.convert('RGB'))
    if qr is None:
        return None
    return qr.text


def validate_report(payload, path, archive, selection):
    from PIL import Image, ImageChops

    url = urlsplit(payload)
    assert (url.scheme, url.netloc, url.path) == ('https', 'fujimod.com', '/bug')
    encoded = parse_qs(url.fragment.removeprefix('?'))['report'][0]
    link = json.loads(base64.urlsafe_b64decode(encoded + '=' * (-len(encoded) % 4)))
    assert link['n'] == len(archive)
    assert path.endswith('/R' + link['r'] + '.TAR')
    with tarfile.open(fileobj=io.BytesIO(archive)) as tar:
        assert tar.getnames() == ['screen.bmp', 'fujimod-log.bin', 'manifest.json']
        manifest = json.load(tar.extractfile('manifest.json'))
        assert manifest['firmware'] == FIRMWARE
        assert len(manifest['commit']) == 40
        assert manifest['commit'].startswith(link['b'])
        assert manifest['captured_at']
        screen = Image.open(tar.extractfile('screen.bmp')).convert('RGB')
        assert screen.size == (720, 480)
        assert len(screen.getcolors(720 * 480)) > 10
        # Compare the native menu captured before request with its archived
        # RGB565 image. Quantization and the background live view can differ.
        delta = ImageChops.difference(screen.crop((0, 0, 720, 420)),
                                     selection.convert('RGB').crop((0, 0, 720, 420)))
        assert sum(delta.convert('L').histogram()[:32]) > 720 * 420 * 0.9
        log = tar.extractfile('fujimod-log.bin').read()
        assert len(log) >= 40 * 5 and len(log) % 40 == 0
        assert all(tar.getmember(item['path']).size == item['bytes']
                   for item in manifest['files'])
    return screen


def assert_persistent_state(manifest, before, after, records):
    watched = manifest['audit']['target']['persistent']
    for name, original in before.items():
        base = watched[name]['start']
        for offset, (old, new) in enumerate(zip(original, after[name])):
            if old == new:
                continue
            address = base + offset
            assert name == 'settings_bank_slots' and (address & ~3) in QUEUE_CURSOR_WRITERS, (name, hex(address))
            writers = {record['pc'] for record in records if record['source'] == 'cpu-write'
                       and record['physical'] <= address < record['physical'] + record['size']}
            assert writers and writers <= QUEUE_CURSOR_WRITERS[address & ~3], (hex(address), writers)


@pytest.mark.timeout(500, method='thread')
def test_native_report_and_no_sd_card(card, tmp_path):
    from emulator.boards.boot_profile import resolve_boot
    from tools.emulator.prepare.xpp import card_definition

    ffboot, manifest = card
    entry = registry.load(FIRMWARE)
    facts = NATIVE.facts(entry)
    definition, assets, options = card_definition(
        resolve_boot(FIRMWARE), ffboot, storage_profile='profile', camera_settings=NATIVE.SETTINGS)
    symbols = {**{name: int(value, 16) for name, value in xpp_mods.load_target(FIRMWARE)['symbols'].items()},
               **{name: int(value, 16) for name, value in manifest['symbols'].items()}}

    with NATIVE.boot(definition, assets) as board:
        inputs, menu = NATIVE.scene(entry, facts, options, board, manifest)
        NATIVE.boot_to_rec(board, facts)
        assert NATIVE.f7_byte(board, facts) == 0
        page = open_developer(board, inputs, menu, symbols)
        captions = [NATIVE.mod_label(board, symbols, row) for row in page['rows']]
        assert captions.count('BUG REPORT') == 1
        assert 'BUG REPORT SHORTCUT' not in captions
        debug_row = captions.index('USB DEBUGGING')
        report_row = captions.index('BUG REPORT')

        NATIVE.enter_row(board, inputs, menu, debug_row)
        NATIVE.select_menu_row(board, inputs, menu, 1)
        NATIVE.tap(board, inputs, 'menu_ok_button')
        assert NATIVE.f7_byte(board, facts) == 1
        NATIVE.select_menu_row(board, inputs, menu, report_row)
        # The cursor arrives ahead of display. Wait for the highlighted
        # lower row of the two-row developer page to reach the LCD.
        def selected_report(image):
            return image.getpixel((700, 278))[0] >= 128

        selection = wait_frame(board, selected_report)
        report_asset(tmp_path, 'developer-setting.png', selection)

        def protected_state():
            return {name: bytes(board.read_memory(item['start'], item['size'], 0))
                    for name, item in manifest['audit']['target']['persistent'].items()}

        persistent_before = protected_state()
        cursor_words = [(address, address + 4) for address in QUEUE_CURSOR_WRITERS]
        board.native.memory_watch_begin(cursor_words, limit=10_000)
        inputs.press('menu_ok_button')
        def saving_screen(image):
            return (bool(word(board, symbols['report_loading'])) and
                    image.getpixel((700, 300))[:3] == (0, 0, 0) and
                    image.crop((34, 218, 248, 244)).getchannel('R').getextrema()[1] == 255)

        try:
            # A short save can finish between two presented frames; the QR panel then follows directly.
            saving = wait_frame(board, lambda image: saving_screen(image) or decode_report(image))
        finally:
            inputs.release()
        finished = decode_report(saving) is not None
        report_asset(tmp_path, 'report-qr.png' if finished else 'saving.png', saving)
        def diagnostic(image):
            if image is not None:
                report_asset(tmp_path, 'diagnostic-lcd.png', image)
            return {name: word(board, symbols[name]) for name in (
                'report_phase', 'report_error', 'report_bytes', 'report_total_bytes',
                'report_open_probes', 'report_visible', 'report_worker', 'FM_cardio_worker_error',
                'FM_cardioJobs', 'FM_cardioTimeouts', 'FM_cardioListFailure',
            )} | {'path': board.read_memory(symbols['report_path'], 64, 0)}

        panel = saving if finished else wait_frame(board, decode_report, diagnostic)
        report_asset(tmp_path, 'report-qr.png', panel)
        assert word(board, symbols['report_phase']) == 4
        assert NATIVE.f7_byte(board, facts) == 1

        raw_path = bytes(board.read_memory(symbols['report_path'], 64, 0)).split(b'\0')[0]
        path = raw_path.decode()[3:].replace('\\', '/')
        assert path.startswith('FUJIMOD/REPORTS/')
        archive = board.native.card_read('sd', path)
        screenshot = validate_report(decode_report(panel), path, archive, selection)
        report_asset(tmp_path, 'archive-screen.png', screenshot)

        # Let the panel settle like a reader would: a fast save can show it the moment OK is released,
        # and a DISP/BACK tap in that same instant is not seen.
        NATIVE.advance_ticks(board, 144_000_000)
        NATIVE.tap(board, inputs, 'disp_back_button')
        assert menu.current()['table']['address'] == page['address']
        assert menu.current()['cursor'] == report_row
        assert not word(board, symbols['report_visible'])
        assert NATIVE.f7_byte(board, facts) == 1
        visible_menu = wait_frame(board, selected_report)
        report_asset(tmp_path, 'returned-to-developer-setting.png', visible_menu)
        trace = board.native.memory_watch_state()
        board.native.memory_watch_end()
        assert not trace.get('violation'), trace.get('violation')
        assert_persistent_state(manifest, persistent_before, protected_state(), trace['records'])

        NATIVE.enter_row(board, inputs, menu, debug_row)
        NATIVE.select_menu_row(board, inputs, menu, 0)
        NATIVE.tap(board, inputs, 'menu_ok_button')
        assert NATIVE.f7_byte(board, facts) == 0
        NATIVE.select_menu_row(board, inputs, menu, report_row)
        before = json.loads(board.native.card_state('sd'))['revision']
        board.native.card_contacts('sd', False, False)
        NATIVE.advance_ticks(board, 48_000_000)
        NATIVE.tap(board, inputs, 'menu_ok_button')
        error = wait_frame(board, lambda image: word(board, symbols['report_phase']) == 5
                           and image.getpixel((700, 300))[:3] == (0, 0, 0)
                           and image.crop((34, 218, 310, 244)).getchannel('R').getextrema()[1] == 255,
                           diagnostic)
        report_asset(tmp_path, 'no-sd-card.png', error)
        assert word(board, symbols['report_error']) == (1 << 32) - 19, diagnostic(error)
        assert word(board, symbols['report_open_probes']) == 0
        assert json.loads(board.native.card_state('sd'))['revision'] == before
        assert NATIVE.f7_byte(board, facts) == 0
        NATIVE.tap(board, inputs, 'disp_back_button')
        assert menu.current()['table']['address'] == page['address']
        assert NATIVE.f7_byte(board, facts) == 0
