"""PIXEL MAPPING: hot pixels listed in FUJIMOD/HOTPIX.TXT, OFF and ON, in FINE+RAW captures.

The sensor input is the default scene RAF's own RAW samples, published as a
RAW raster (no radiometric resampling), with bright single samples (hot
pixels) at known coordinates. OFF: the saved RAF holds them and only the factory
passes run. ON (first: OFF is the default): after each factory strip pass, a second pass of the defect
unit runs with the card list (count, buffer, pitch and mode recorded by the
mod); cfgdata is byte-identical before and after each capture.

The native defect unit model is a declared identity transform (it completes
the stock register sequence but changes no sample), so the saved RAF is
checked against the mod's published list: applying the emulator's declared
repair law (emulator/raw_processing.py sparse_repair) with exactly the lists
and geometry the unit was given clears every injected pixel and changes
nothing else. Shot timing (instructions and virtual ticks from S2 to the
saved photo set) is reported for two shots each with ON and OFF."""
from hashlib import sha256
import struct

import numpy as np
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.framing.outcomes import manual_focus, select_choice
from tools.walkthroughs.target import stock_setting_row
from tools.walkthroughs.sd_presentation import hide_sd_card, show_sd_card
from tools.emulator_workflow.scene import reference_image

from emulator.raw_processing import sparse_records, sparse_repair
from tools.walkthroughs.input_settings import input_setting

ITEM = 'pixel_map_item'
LABELS = ('OFF', 'ON')
WIDTH, HEIGHT, SEAM = 4992, 3296, 3660
HOT_VALUE = 16000
# The still capture reads a 4992 x 3362 sensor window and the RAF keeps rows
# 62..3357 of it (measured: a 3296-row raster was resampled onto 3362 rows,
# hot samples landing at RAF row (raster row + 0.5) x 3362 / 3296 - 62.5).
# A raster of the window's size maps 1:1.
SENSOR_ROWS, RAF_TOP = 3362, 62
# Every (x % 3, y % 3) site, the seam overlap (3662..3673) and both sides of
# it, the edges of the mapped area.
HOT = [(600, 400), (601, 401), (602, 402), (1801, 1203), (2502, 2004), (3655, 900), (3661, 1501),
       (3667, 1203), (3673, 2100), (3680, 1700), (4400, 2200), (4931, 3291), (4, 4)]
HOTPIX = ('# walkthrough hot pixels\n' + ''.join(f'{x} {y}\n' for x, y in HOT)).encode('ascii')
CARD = {'FUJIMOD/HOTPIX.TXT': HOTPIX}
READY = 2                                   # pixel_map.c PM_READY
CFGDATA_BYTES = 0x420000                      # EXR II factory configuration image
STATE = struct.Struct('<6i10iI')              # struct pixel_map_state (pixel_map.c)
PASSES = struct.Struct('<i5I2i11I')           # defect_passes (lib/development/exr2/defects/defects.c)


def state(camera):
    def words(name, layout):
        return layout.unpack(bytes(camera.board.read_memory(camera.symbols[name] & 0x3fffffff, layout.size, 0)))
    v, p = words('pixel_map_state', STATE), words('defect_passes', PASSES)
    return dict(state=v[0], status=v[1], loads=v[4], seam=p[0],
                report=dict(zip(('status', 'lines', 'error_line', 'entries', 'out_of_range', 'duplicates',
                                 'unique', 'strip1', 'strip2', 'seam_pixels'), v[6:16])),
                passes=p[1:3], stock_passes=p[3:5], skipped=p[5], deferred=v[16], last_result=p[6:8],
                last_list=p[8:10], last_count=p[10:12], last_address=p[12:14], last_stride=p[14:16],
                last_mode=p[16:18])


def cfgdata_digest(camera):
    location = camera.catalog.configuration_location
    base = location['address']
    if location['kind'] == 'pointer':
        base = camera.word(base)
    if not base:
        raise RuntimeError('Native factory configuration is not initialized')
    return sha256(camera.board.read_memory(base & 0x3fffffff, CFGDATA_BYTES, 0)).hexdigest()


def samples_offset(raf):
    cfa, size = struct.unpack_from('>II', raf, 0x64)
    return cfa + size - WIDTH * HEIGHT * 2


def scene_with_hot_pixels(camera, guide):
    from fujimod.scenes import default_scene_raf
    raf = default_scene_raf().read_bytes()
    start = samples_offset(raf)
    samples = np.frombuffer(raf, dtype='<u2', count=WIDTH * HEIGHT, offset=start).reshape(HEIGHT, WIDTH)
    sensor = np.empty((SENSOR_ROWS, WIDTH), dtype='<u2')
    sensor[RAF_TOP:RAF_TOP + HEIGHT] = samples
    sensor[:RAF_TOP] = samples[RAF_TOP:0:-1][:RAF_TOP]                      # mirrored edge rows
    sensor[RAF_TOP + HEIGHT:] = samples[-2:-2 - (SENSOR_ROWS - RAF_TOP - HEIGHT):-1]
    for x, y in HOT:
        sensor[RAF_TOP + y, x] = HOT_VALUE
    raw = sensor.tobytes()
    with guide.fixture('The default scene as a RAW sensor raster with 13 single-sample hot pixels'):
        selection = camera.board.set_scene_raw16(WIDTH, SENSOR_ROWS, raw)
        preview = reference_image(default_scene_raf())
        live_image = camera.board.set_live_rgb(preview.width, preview.height, preview.tobytes())
        guide.report['hot_scene'] = dict(pixels=HOT, value=HOT_VALUE, sha256=sha256(raw).hexdigest(),
                                        **selection, live_image=live_image)


def raw_capture(camera, guide):
    manual_focus(camera, guide)
    quality = stock_setting_row('ui_shooting_menu_node', 'UI_SETP_QUALITY',
                                firmware=camera.catalog.firmware_id)
    with guide.step(t'Choose {quality.path()}'):
        camera.select_menu_item(quality)
    camera.open_menu_item(quality)
    with guide.step('Choose FINE+RAW'):
        select_choice(camera, 2)
    camera.press('menu')
    camera.return_to_shooting()
    assert input_setting(camera, 'quality') == 1


def choose(camera, guide, index):
    hide_sd_card(guide)
    item = ref(menu=ITEM)
    with guide.step(t'Choose {item.path()}'):
        camera.select_menu_item(item)
    camera.open_menu_item(item)
    with guide.step(f'Choose {LABELS[index]}'):
        select_choice(camera, index)
    camera.press('menu')
    camera.return_to_shooting()
    assert camera.word('pixel_map_enabled') == index


def raf_samples(camera, photo):
    path = photo['path'][:-4] + '.RAF'
    payload = camera.card_file(path)
    assert payload.startswith(b'FUJIFILMCCD-RAW '), path
    start = samples_offset(payload)
    return path, np.frombuffer(payload, dtype='<u2', count=WIDTH * HEIGHT, offset=start).reshape(HEIGHT, WIDTH)


def neighbor_median(samples, x, y):
    values = [int(samples[y + dy, x + dx]) for dx in (-6, 0, 6) for dy in (-6, 0, 6)
              if (dx or dy) and 0 <= x + dx < WIDTH and 0 <= y + dy < HEIGHT]
    return float(np.median(values))


def outliers(samples):
    return {(x, y): int(samples[y, x]) - neighbor_median(samples, x, y) for x, y in HOT}


def shoot(camera, guide, label, shots=2):
    """shots photos; returns the last one's RAF samples and counters before the first."""
    counters = state(camera)
    for number in range(1, shots + 1):
        before = cfgdata_digest(camera)
        with guide.step(f'Take FINE+RAW photo {number} with PIXEL MAPPING {label}'):
            photo = camera.take_photo()
            show_sd_card(camera, guide, photo=photo)
        start, saved = guide.report['capture_starts'][-1], guide.report['photos'][-1]
        guide.report.setdefault('shot_timing', {}).setdefault(label, []).append(dict(
            instructions=saved['instructions'] - start['instructions'],
            virtual_ticks=saved['virtual_ticks'] - start['virtual_ticks']))
        assert cfgdata_digest(camera) == before, 'cfgdata changed during the capture'
        guide.report.setdefault('cfgdata_sha256', {}).setdefault(label, []).append(before)
    path, samples = raf_samples(camera, photo)
    return photo, path, samples, counters, state(camera)


def modeled_repair(camera, samples, after):
    """The declared repair law over the RAF raster with the published lists."""
    out = samples.astype(np.uint16).copy()
    flat = out.reshape(-1).view(np.uint8)
    for strip, (symbol, origin) in enumerate((('defect_strip1', 0), ('defect_strip2', SEAM * 2))):
        count = after['last_count'][strip]
        data = bytes(camera.board.read_memory(camera.symbols[symbol] & 0x3fffffff, (count * 34 + 7) // 8, 0))
        records = sparse_records(data, count)
        patches = sparse_repair(lambda offset, size: bytes(flat[origin + offset:origin + offset + size]),
                                records, pitch=WIDTH, rows=HEIGHT)
        for offset, value in patches.items():
            out.reshape(-1)[(origin + offset) // 2] = value
    return out


@card_files(CARD)
@still_capture_inputs
@walkthrough('Prepare the hot-pixel scene and FINE+RAW captures')
def hot_pixels_ready(camera, guide):
    scene_with_hot_pixels(camera, guide)
    raw_capture(camera, guide)


@walkthrough('Repair listed hot pixels with PIXEL MAPPING on', role='hero', feature='pixel_map',
             hero=ref(menu=ITEM), start_from=hot_pixels_ready)
def hot_pixels_on(camera, guide):
    choose(camera, guide, 1)

    def verify_on(camera, guide):
        camera.prepare_still_capture()
        with guide.step('Wait for the card list'):
            camera.wait_until(lambda: state(camera)['state'] == READY, 'HOTPIX.TXT published', seconds=10)
            loaded = state(camera)
            assert loaded['status'] == 0 and loaded['seam'] == SEAM, loaded
            assert loaded['report']['unique'] == len(HOT), loaded
        photo, path, samples, before, after = shoot(camera, guide, 'ON')
        guide.report['on_state'] = after
        assert [a - b for a, b in zip(after['passes'], before['passes'])] == [2, 2], (before, after)
        assert after['last_result'] == (1, 1), after
        expected = (sum(x <= SEAM + 13 for x, _ in HOT), sum(x >= SEAM + 2 for x, _ in HOT))
        assert tuple(after['last_count']) == expected, after
        assert tuple(after['last_list']) == (camera.symbols['defect_strip1'] | 0x40000000,
                                             camera.symbols['defect_strip2'] | 0x40000000), after
        assert after['last_address'][1] - after['last_address'][0] == SEAM * 2, after
        assert after['last_stride'][0] == after['last_stride'][1] == WIDTH, after
        unrepaired = outliers(samples)
        assert all(value > 1000 for value in unrepaired.values()), unrepaired     # identity unit
        repaired = modeled_repair(camera, samples, after)
        changed = np.argwhere(repaired != samples)
        assert sorted((int(x), int(y)) for y, x in changed) == sorted(HOT), changed
        residual = outliers(repaired)
        guide.report['on'] = dict(raf=path, native_unit='identity (declared)',
                                  unrepaired_outliers={f'{x},{y}': v for (x, y), v in unrepaired.items()},
                                  modeled_residual={f'{x},{y}': v for (x, y), v in residual.items()})
        assert all(abs(value) < 300 for value in residual.values()), residual
    camera.verify_option(ITEM, 1, verify_on)


@walkthrough('Keep hot pixels with PIXEL MAPPING off', start_from=hot_pixels_on)
def hot_pixels_off(camera, guide):
    choose(camera, guide, 0)

    def verify_off(camera, guide):
        photo, path, samples, before, after = shoot(camera, guide, 'OFF')
        found = outliers(samples)
        guide.report['off'] = dict(raf=path, outliers={f'{x},{y}': v for (x, y), v in found.items()})
        assert all(value > 1000 for value in found.values()), found
        assert after['passes'] == before['passes'], (before, after)
        assert after['stock_passes'][0] > before['stock_passes'][0], 'the factory pass did not run'
    camera.verify_option(ITEM, 0, verify_off)


FAILED = 3                                  # pixel_map.c PM_FAILED
BAD_HOTPIX = b'# a hand-edited list with a typo\n600 400\n601 four hundred and one\n'


def shoot_without_list(camera, guide, label):
    """ON with no usable list: the stock passes run, the second never does,
    the photo saves and the camera returns to shooting."""
    camera.prepare_still_capture()
    before = cfgdata_digest(camera)
    counters = state(camera)
    with guide.step(f'Take a photo with PIXEL MAPPING ON and {label}'):
        photo = camera.take_photo()
        show_sd_card(camera, guide, photo=photo)
    after = state(camera)
    assert photo['path'].upper().endswith('.JPG'), photo
    assert after['passes'] == counters['passes'], (counters, after)
    assert after['stock_passes'][0] > counters['stock_passes'][0], 'the factory pass did not run'
    assert cfgdata_digest(camera) == before, 'cfgdata changed during the capture'
    guide.report['state'] = after
    return after


@still_capture_inputs
@walkthrough('Take normal photos with PIXEL MAPPING on and no HOTPIX.TXT')
def no_list(camera, guide):
    manual_focus(camera, guide)
    choose(camera, guide, 1)

    def verify_no_file(camera, guide):
        with guide.step('Wait for the card read'):
            camera.wait_until(lambda: state(camera)['state'] == READY, 'missing HOTPIX.TXT read', seconds=10)
            loaded = state(camera)
            assert loaded['report']['status'] == 1, loaded                               # EMPTY: nothing published
        after = shoot_without_list(camera, guide, 'no HOTPIX.TXT')
        assert after['skipped'] > 0, after                                            # no list ready: skipped
    camera.verify_option(ITEM, 1, verify_no_file)


@card_files({'FUJIMOD/HOTPIX.TXT': BAD_HOTPIX})
@still_capture_inputs
@walkthrough('Take normal photos with PIXEL MAPPING on and a malformed HOTPIX.TXT')
def malformed_list(camera, guide):
    manual_focus(camera, guide)
    choose(camera, guide, 1)

    def verify_malformed(camera, guide):
        with guide.step('Wait for the card read'):
            camera.wait_until(lambda: state(camera)['state'] == FAILED, 'malformed HOTPIX.TXT rejected', seconds=10)
            loaded = state(camera)
            assert loaded['status'] == -1 and loaded['report']['error_line'] == 3, loaded   # PIXEL_MAP_SYNTAX
        after = shoot_without_list(camera, guide, 'a malformed HOTPIX.TXT')
        assert after['skipped'] > 0, after                                            # list not ready: skipped
    camera.verify_option(ITEM, 1, verify_malformed)
