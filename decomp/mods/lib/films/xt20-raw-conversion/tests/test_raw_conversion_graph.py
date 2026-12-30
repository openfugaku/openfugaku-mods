"""Native X-T20 RAW capture, film picker, and JPEG development on the exact board."""
from contextlib import nullcontext
from hashlib import sha256
import json
import os
from pathlib import Path
import re
import struct

import pytest

from decomp.tools import mod_ninja_xpp
from emulator.viewer.xpp.playback_raw import commit_film, open_film_picker
from emulator.viewer.xpp.walkthrough import XppCamera
from tools.sd_boot.xpp_mods import base_image, load_target, stock_image
from tools.walkthroughs.inventory import Inventory
from tools.walkthroughs.stock.inventory import StockInventory


MODS = Path(__file__).resolve().parents[4]
FIRMWARE = 'xt20-211'
RUN_GRAPH = os.getenv('FUJIMOD_XT20_GRAPH_TEST') == '1'
REQUEST = mod_ninja_xpp.Request((MODS / 'hide-films', MODS / 'card-films'),
                                target=FIRMWARE, region='located-0')
PROVIA, VELVIA, ETERNA, CARD = 0, 1, 0x20, 0x27
CARD_FILES = {'FUJIMOD/FILMS/205RED.JSN': json.dumps({
    'name': 'Red boost', 'base': 'provia',
    'matrix': [1600, -87, 78, -72, 1155, -59, 76, -275, 1223],
}).encode()}
CAPTURE_TIME = re.compile(rb'[0-9]{4}:[0-9]{2}:[0-9]{2} [0-9]{2}:[0-9]{2}:[0-9]{2}\x00')


class Recording:
    """Retain the native helper's execution receipts."""

    def __init__(self):
        self.report = {}

    def action(self):
        return nullcontext()

    def input(self, *_):
        pass

    def frame(self, *_):
        pass


def shoot(camera):
    camera.guide = Recording()
    settings = camera.catalog.data['native_menu']['settings']
    camera.change_stock_setting(468, PROVIA, **settings['468'], allow_current=True)
    raw = camera.take_raw_photo()
    assert raw['dimensions'] == raw['jpeg']['dimensions'] == (6000, 4000)
    return raw


def develop(camera, raw, key):
    result = camera.develop_raw_photo(raw=raw, film_key=key)
    assert result['path'] != raw['jpeg']['path']
    assert result['dimensions'] == (6000, 4000)
    assert any(row['mode'] == camera.catalog.modes['play'] and row['width'] == 6000
               and row['height'] == 4000 for row in result['compression_requests'])
    return camera.photo_store.get(result['path'])


def shoot_reference(camera, key, selected_film):
    route = camera.catalog.data['native_menu']['settings']['468']
    state = camera._open_menu_root(route['root_kind'], acknowledge_press=True)
    for row in route['row_keys']:
        state = camera._enter_row(state, row, acknowledge_press=True)
    assert state['table']['table_id'] == route['table_id']
    camera._move_menu_cursor(picker_rows(state).index(key), acknowledge_press=True)
    camera._press_menu_key('menu_ok')
    camera.close_stock_menu()
    assert camera.word(selected_film) == key
    photo = camera.take_raw_photo()['jpeg']
    assert photo['dimensions'] == (6000, 4000)
    return camera.photo_store.get(photo['path']).box48x32()


def normalized_jpeg(payload):
    # Exclude only complete EXIF DateTime strings stored in the EXIF APP1 segment.
    offset = payload.index(b'Exif\x00\x00', 0, 128)
    assert payload[offset - 4:offset - 2] == b'\xff\xe1'
    end = offset - 2 + int.from_bytes(payload[offset - 2:offset], 'big')
    exif = CAPTURE_TIME.sub(bytes(20), payload[offset:end])
    return payload[:offset] + exif + payload[end:]


def watch_picker(camera, manifest):
    objects = {}
    for mod in manifest['audit']['mods']:
        for row in mod['stock_reads']:
            if row['data'] in {'fm_raw_film_rows', 'fm_raw_film_records'}:
                objects[row['data']] = tuple(int(row[field], 16) for field in ('data_start', 'data_end'))
    assert set(objects) == {'fm_raw_film_rows', 'fm_raw_film_records'}
    regions = [(int(row['address'], 16), int(row['address'], 16) + row['size'])
               for row in manifest['regions']]
    camera.board.native.memory_watch_begin(sorted(objects.values()), limit=200_000, exclude_pcs=regions)
    return objects


def assert_reads(camera, manifest, objects):
    image = camera.board.native.memory_watch_state()
    camera.board.native.memory_watch_end()
    assert not image['violation'], image['violation']
    observed = {(name, row['pc']) for row in image['records'] if row['source'] == 'cpu-read'
                for name, (low, high) in objects.items() if low <= row['address'] < high}
    declared = {(read['data'], int(read['reader_address'], 16)) for mod in manifest['audit']['mods']
                for read in mod['stock_reads'] if read['data'] in objects}
    assert {name for name, _ in observed} == set(objects)
    missing = sorted((name, hex(pc)) for name, pc in observed - declared)
    if missing:
        pytest.fail('Undeclared picker reads\n' + '\n'.join(f'{name} {pc}' for name, pc in missing),
                    pytrace=False)


def picker_rows(state):
    return [row['value'] for row in state['table']['rows']]


def assert_film_response(rec, play):
    # Compare shadow lift and blue-bar color shifts for ETERNA, and the
    # SD card matrix's red-channel response across the neutral ramp.
    eterna = (
        ('deep shadows', slice(26, 31), slice(4, 8), slice(None)),
        ('shadows', slice(26, 31), slice(8, 12), slice(None)),
        ('blue bar red', slice(2, 6), slice(37, 41), 0),
        ('blue bar green', slice(2, 6), slice(37, 41), 1),
    )
    card = tuple((f'gray ramp red at {x}', slice(26, 31), slice(x, x + 4), 0)
                 for x in (8, 20, 32))
    for index, patches in ((1, eterna), (2, card)):
        for label, y, x, channel in patches:
            rec_delta, play_delta = (
                float(images[index][y, x, channel].mean() - images[0][y, x, channel].mean())
                for images in (rec, play)
            )
            assert abs(rec_delta) > 5, (label, rec_delta)
            assert 0.5 <= play_delta / rec_delta <= 2, (label, rec_delta, play_delta)


def hide_films(camera):
    # Navigate the native SET UP tab directly. Its unrelated tab siblings
    # include a stock table with repeated keys and are outside this route.
    setup = 51
    state = camera._open_menu_root(setup, acknowledge_press=True)
    screen = int(load_target(FIRMWARE)['symbols']['setup_show_table'], 16)
    row = next(row for row in state['table']['rows'] if row['child'] == screen)
    state = camera._enter_row(state, row['value'], acknowledge_press=True)
    page = camera.mod_menu.row_key(camera._item('hide_films_item'))
    state = camera._enter_row(state, page, acknowledge_press=True)
    for name in ('hide_film_row_1', 'hide_film_row_builtin_0'):
        key = camera.mod_menu.row_key(camera._item(name))
        camera._move_menu_cursor(picker_rows(state).index(key), acknowledge_press=True)
        camera._press_menu_key('menu_ok')
    key = camera.mod_menu.row_key(camera._item('hide_films_card_row'))
    camera._enter_row(state, key, acknowledge_press=True)
    camera._move_menu_cursor(1, acknowledge_press=True)
    camera._press_menu_key('menu_ok')
    camera.close_stock_menu()


def test_raw_conversion_binding_matches_stock():
    symbols = {name: int(value, 16) for name, value in load_target(FIRMWARE)['symbols'].items()}
    image = stock_image(FIRMWARE)
    for name, expected in {
        'raw_film_layout_call': 0xebfffb12,
        'raw_film_apply_call': 0xeb01be98,
        'raw_conversion_init_call': 0xeb01bf84,
        'raw_still_slot_return': 0xebfffc83,
    }.items():
        offset = symbols[name] - (4 if name == 'raw_still_slot_return' else 0)
        assert struct.unpack_from('<I', image, offset) == (expected,)
    # Original FilmMode reader and the writer's registered MakerNote rules.
    assert struct.unpack_from('<I', image, 0x165a710) == (0xe5d0342c,)
    rules = image[0xec9ec0:0xec9ec0 + 166 * 32]
    assert sha256(rules).hexdigest() == 'eba4309caa28159984a04ab9c9aeb1c0ddb93ca1a4805e75c0df0469e9cdcb1b'
    assert all(tag != 0x1f05 for tag, _ in struct.iter_unpack('<H30s', rules))
    for name, size, digest in (
        ('raw_film_table', 28, 'b6189983d7d293112f5d71c3df2707bd3c628b06fab73ce5b32e11cc9bb9b2ee'),
        ('raw_film_rows', 128, 'cc2a93979630efce16b9ded7049239bb2d3f210e4bc09286e5fb3c9d22f81a5c'),
        ('raw_film_records', 720, '0854daad15f0435738494cd404c5e7d82aaef96ed527508c67b82c0ba900bba2'),
    ):
        offset = symbols[name]
        assert sha256(image[offset:offset + size]).hexdigest() == digest


@pytest.mark.skipif(not RUN_GRAPH, reason='set FUJIMOD_XT20_GRAPH_TEST=1 for graph-board execution')
@pytest.mark.ninja_build(REQUEST)
@pytest.mark.timeout(900, method='thread')
@pytest.mark.slow
def test_playback_raw_conversion_uses_the_native_film_picker(tmp_path):
    inventory = Inventory(mod_ninja_xpp.build(REQUEST))
    camera = XppCamera(inventory, tmp_path, catalog=inventory.camera_catalog, card_files=CARD_FILES)
    try:
        symbols = {name: int(value, 16) for name, value in inventory.manifest['symbols'].items()}
        assert camera.card_file(next(iter(CARD_FILES))) == next(iter(CARD_FILES.values()))
        raw = shoot(camera)
        try:
            camera.wait_until(lambda: camera.word(symbols['film_card_count']) >= 1,
                              'the loaded SD card film', seconds=20, instruction_limit=2_000_000_000)
        except TimeoutError:
            loader = struct.unpack('<12i', camera.board.read_memory(symbols['FM_filmFiles'], 48, 0))
            target = load_target(FIRMWARE)['symbols']
            state = {name: camera.board.read_memory(int(target[name], 16), 1, 0)[0]
                     for name in ('ui_mode', 'ui_capture_state', 'ui_capture_block',
                                  'raw_backup_flag', 'menu_open')}
            raise AssertionError(f'Card film loader state: {loader}, {state}') from None
        assert camera.word(symbols['film_card_count']) == 1
        rec_stats = [camera.photo_store.get(raw['jpeg']['path']).box48x32()]
        saved = camera.checkpoint()
        camera.enter_playback(raw['jpeg'])
        state = open_film_picker(camera)
        assert state['selected']['value'] == PROVIA
        assert picker_rows(state)[-8:] == list(range(ETERNA, CARD + 1))
        for key in range(ETERNA, CARD + 1):
            state = commit_film(camera, state, key)
        camera.guide = None
        camera.resume(saved, tmp_path)

        stats = []
        for key in (PROVIA, ETERNA, CARD):
            camera.guide = Recording()
            watched = watch_picker(camera, inventory.manifest) if key == CARD else None
            image = develop(camera, raw, key)
            if key == PROVIA:
                mod_jpeg = image.payload
            if watched:
                assert_reads(camera, inventory.manifest, watched)
            stats.append(image.box48x32())
            camera.guide = None
            camera.resume(saved, tmp_path)

        for key in (ETERNA, CARD):
            camera.guide = Recording()
            rec_stats.append(shoot_reference(camera, key, symbols['film_choice_key']))
            camera.guide = None
            camera.resume(saved, tmp_path)

        # The ordinary REC JPEG route supplies an independent sign and scale
        # reference for each film, using the same scene and settings.
        assert_film_response(rec_stats, stats)

        camera.guide = Recording()
        hide_films(camera)
        camera.enter_playback(raw['jpeg'])
        state = open_film_picker(camera)
        assert state['selected']['value'] == PROVIA
        assert not {VELVIA, ETERNA, CARD} & set(picker_rows(state))
        assert set(range(ETERNA + 1, CARD)) <= set(picker_rows(state))
    finally:
        camera.board.close()

    stock = StockInventory(FIRMWARE)
    base = XppCamera(stock, tmp_path, catalog=stock.camera_catalog, ffboot=base_image(FIRMWARE)[0].data)
    try:
        stock_jpeg = develop(base, shoot(base), PROVIA).payload
    finally:
        base.board.close()
    assert normalized_jpeg(mod_jpeg) == normalized_jpeg(stock_jpeg)


