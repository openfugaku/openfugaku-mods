"""jpeg-max on the graph board (lib/encoder/xpp/ultrafine/README.md), one boot (fixture `jpeg_camera`,
conftest.py), run in order:

1. a FINE still: stock tables (not all ones), the hook changes nothing and traces nothing;
2. ULTRAFINE chosen in the I.Q. popup (FINE underneath, MENU/OK), then a still: its JPEG has
   all-ones tables, exactly one prepared request was changed (the saved still's first
   attempt), and the stored quality is still FINE;
3. a stock FINE+RAW still as the control for RAW+JPEG on the emulator: its still development
   needs the still tone unit programmed, which the graph board's model does not show for every
   RAW+JPEG capture; when the control fails that way, the ULTRAFINE+RAW case is an expected
   failure of the emulator, not of the mod;
4. ULTRAFINE+RAW, then a still: the saved JPEG again has all-ones tables; the trace shows
   which kind-1 requests ran (a RAF preview encode must not be changed).

Each still writes the hook's trace (trace-*.json) and the JPEG to the test folder.
"""
import io
import json
import sys
from pathlib import Path

import pytest

from decomp.mods.lib.menu.xpp.tests.xt20_camera import available
from decomp.mods.lib.menu.xpp.tests.xt20_menu import NODE, cursor, leave_menu, step, tap
from decomp.mods.lib.menu.xpp.tests.test_setup_list import TAB_BAR, go_to

from decomp.mods.jpeg_max.inspect_jpeg import is_all_ones, quantization_tables  # noqa: E402

pytestmark = pytest.mark.skipif(available() is not None, reason='needs xt20-211 and Arm GNU 13.2.Rel1')

BANK = 0x114c36c                 # settings bank 0
QUALITY_BYTE = 0x11d             # UI_SETP_QUALITY's bank byte
FINE, FINE_RAW, ULTRA, ULTRA_RAW = 0, 2, 6, 7
IMAGE_TAB, IMAGE_LIST, QUALITY_ROW, RECMENU_QUALITY = 0, 0xea38e4, 1, 0xec1c60
TRACE = 16
FIELDS = ('kind', 'attempts', 'index', 'width', 'height', 'scale', 'option', 'mode_changed', 'channel', 'tag')


def word(camera, name, index=0):
    return camera.word(camera.symbols[name] + 4 * index)


def stored(camera):
    return bytes(camera.board.read_physical(BANK + QUALITY_BYTE, 1))[0]


def trace(camera, since):
    count = word(camera, 'jpeg_max_trace_count')
    entries = []
    for n in range(max(since, count - TRACE), count):
        base = camera.symbols['jpeg_max_trace'] + 4 * len(FIELDS) * (n % TRACE)
        entries.append({f: camera.word(base + 4 * i) for i, f in enumerate(FIELDS)})
    return count, entries


def still(camera, name):
    from PIL import Image
    since = word(camera, 'jpeg_max_trace_count')
    encodes = word(camera, 'jpeg_max_encodes')
    data = camera.shoot()
    (camera.root / f'{name}.jpg').write_bytes(data)
    _, entries = trace(camera, since)
    (camera.root / f'trace-{name}.json').write_text(json.dumps(entries, indent=1))
    with Image.open(io.BytesIO(data)) as image:
        tables = quantization_tables(image)
    return tables, entries, word(camera, 'jpeg_max_encodes') - encodes


def choose(camera, row):
    step(camera, 'EXE_M')
    step(camera, 'LEFT')
    go_to(camera, TAB_BAR, IMAGE_TAB)
    step(camera, 'RIGHT')
    go_to(camera, IMAGE_LIST, QUALITY_ROW)
    step(camera, 'RIGHT')
    assert camera.word(NODE) == RECMENU_QUALITY
    rows = camera.word(NODE + 0x10)
    for _ in range(2 * rows):                  # DOWN wraps; a tap can be lost while drawing
        if cursor(camera) == row:
            break
        tap(camera, 'DOWN')
    assert cursor(camera) == row, (cursor(camera), rows)
    tap(camera, 'EXE_M')
    camera.run(100_000_000)
    leave_menu(camera)


def test_graph_fine_still_is_stock(jpeg_camera):
    camera = jpeg_camera
    assert word(camera, 'jpeg_max_status') == 0
    assert stored(camera) == FINE
    tables, entries, changed = still(camera, 'fine')
    assert not is_all_ones(tables), tables
    assert entries == [] and changed == 0


def test_graph_ultrafine_still_has_all_ones_tables(jpeg_camera):
    camera = jpeg_camera
    choose(camera, 5)
    assert (word(camera, 'jpeg_max_enabled'), word(camera, 'jpeg_max_value')) == (1, ULTRA)
    assert stored(camera) == FINE
    from decomp.mods.jpeg_max.tests.xpp.output_witness import OutputWitness
    with OutputWitness(camera, camera.root / 'ultrafine-encoder-entries.json') as witness:
        tables, entries, changed = still(camera, 'ultrafine')
    assert is_all_ones(tables), tables
    assert changed == 1, entries
    assert sum(e['mode_changed'] >> 8 for e in entries) == 1
    primary, = [e for e in entries if e['mode_changed'] >> 8]
    channel = primary['channel']
    destination = camera.word(channel + 0x18)
    capacity = camera.word(channel + 0x1c)
    reserved = word(camera, 'jpeg_output_reserved')
    base = word(camera, 'jpeg_output_base')
    assert reserved == 33786368
    assert base <= destination < base + reserved <= 0xc0000000
    assert capacity == (reserved - (destination - base) - 64) & ~7
    assert camera.word(channel + 0x20) == capacity
    assert camera.word(channel + 0x24) <= capacity
    # Ownership is observed at encoder entry, before stock can release it.
    programmed, = [e for e in witness.events if e['kind'] == 1 and e['tag'] == 4]
    assert programmed['channel'] == channel
    assert programmed['destination'] == destination
    assert programmed['capacity'] == programmed['bound'] == capacity
    owners = [r for r in programmed['owners'] if r['base'] == base]
    assert len(owners) == 1
    assert owners[0]['frame'] == word(camera, 'jpeg_output_owner')
    assert owners[0]['size'] == reserved
    (camera.root / 'ultrafine-output-bound.json').write_text(json.dumps(dict(
        base=base, reserved=reserved, destination=destination, capacity=capacity,
        produced=camera.word(channel + 0x24), owners=owners), indent=2))
    assert stored(camera) == FINE


RAW_STILL_GAP = 'Still development before the still tone unit was programmed'


def test_graph_fine_raw_still_control(jpeg_camera):
    from fujimod._native.emulator import NativeError
    camera = jpeg_camera
    choose(camera, FINE_RAW)
    assert word(camera, 'jpeg_max_enabled') == 0 and stored(camera) == FINE_RAW
    try:
        tables, entries, changed = still(camera, 'fine-raw')
    except NativeError as error:
        if RAW_STILL_GAP not in str(error):
            raise
        camera.raw_gap = str(error)
        pytest.xfail(f'graph board: {error}')
    assert not is_all_ones(tables) and entries == [] and changed == 0


def test_graph_ultrafine_raw_changes_only_the_saved_jpeg(jpeg_camera):
    camera = jpeg_camera
    if getattr(camera, 'raw_gap', None):
        pytest.xfail(f'graph board, stock FINE+RAW control: {camera.raw_gap}')
    choose(camera, 6)
    assert (word(camera, 'jpeg_max_enabled'), word(camera, 'jpeg_max_value')) == (1, ULTRA_RAW)
    assert stored(camera) == FINE_RAW
    tables, entries, changed = still(camera, 'ultrafine-raw')
    assert is_all_ones(tables), tables
    assert changed == 1, entries               # a RAF preview encode stays stock
    assert stored(camera) == FINE_RAW
