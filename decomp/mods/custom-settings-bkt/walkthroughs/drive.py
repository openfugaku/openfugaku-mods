"""CUSTOM SETTINGS BKT is its own DRIVE row, after FILM SIMULATION BKT."""
import json

import numpy as np
from PIL import Image

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.drive import drive_menu_id, drive_sidebar_centred, open_drive_menu
from tools.walkthroughs.target import stock_menus
from tools.walkthroughs.fixtures import card_files, settings_loaded, still_capture_inputs

def stock_keys(firmware_id):
    """Stock DRIVE's category keys in row order, from the body's decoded stock menu."""
    menus = stock_menus(firmware_id)
    return [row['key'] for row in menus.nodes[menus.pointer(drive_menu_id(firmware_id))]['rows']]


def sidebar_top(firmware_id, count):
    """Where the sidebar's first row starts. A target with drive_sidebar_centred
    centres the rows on stock's nine (80..400, 40 px apart); otherwise they
    start at the top."""
    if drive_sidebar_centred(firmware_id):
        return max(0, (80 + 400 - 40 * (count - 1)) // 2)
    return 0


SETTINGS_FILE = 'FM_customSettingsBkt_settings'
SETTINGS = 'FUJIMOD/SETTINGS.JSN'

CARD = card_files({
    SETTINGS: json.dumps({
        'custom_settings_bkt': {},
        'recipes': {'auto_update': False, 'stock_imported': True},
        'recipe_marks': {'hidden': ''}}).encode('ascii'),
})


def rows(camera):
    count = camera.word(camera.symbols['x70_drive_mode_count']) + 9
    base = camera.symbols['x70_drive_children']
    return count, [camera.word(base + 8 * index) for index in range(count)]


def sidebar_medians(guide, step, count, top=0):
    """Check each icon cell in one DRIVE screenshot for ink."""
    with Image.open(guide.output / step['screenshot']) as image:
        pixels = np.asarray(image.convert('L')).astype(int)
    medians = []
    masks = []
    for index in range(count):
        row = top + 40 * index
        area = pixels[row:row + 40, 8:56]
        median = float(np.median(area))
        mask = np.abs(area - median) > 60
        ys, xs = np.nonzero(mask)
        assert len(ys) >= 300, (index, len(ys))
        assert int(xs.max()) - int(xs.min()) >= 20, (index, xs.min(), xs.max())
        assert int(ys.max()) - int(ys.min()) >= 15, (index, ys.min(), ys.max())
        medians.append(median)
        masks.append(mask.tobytes())
    assert len(set(masks)) == count, 'the sidebar rows do not draw distinct icons'
    return medians


def sidebar_edges(guide, step, count, top=0):
    """The highlight band background in each icon cell, clear of the artwork."""
    with Image.open(guide.output / step['screenshot']) as image:
        pixels = np.asarray(image.convert('L')).astype(int)
    return [float(pixels[top + 40 * index + 4:top + 40 * index + 36, 0:8].mean() +
                  pixels[top + 40 * index + 4:top + 40 * index + 36, 52:60].mean()) / 2
                  for index in range(count)]


def assert_sidebar(guide, count, selected_index, top=0):
    """All rows have icons, and the selection moved from row 0 to the custom row."""
    selected = sidebar_medians(guide, guide.report['steps'][-1], count, top)
    baseline = sidebar_medians(guide, guide.report['steps'][-2], count, top)
    selected_edges = sidebar_edges(guide, guide.report['steps'][-1], count, top)
    baseline_edges = sidebar_edges(guide, guide.report['steps'][-2], count, top)
    assert baseline_edges[0] > 150 and baseline_edges[selected_index] < 80, baseline_edges
    assert selected_edges[selected_index] > 150 and selected_edges[0] < 80, selected_edges
    for index in range(count):
        if index not in (0, selected_index):
            assert abs(selected[index] - baseline[index]) <= 25, (
                index, baseline[index], selected[index])
    if selected_index:
        assert selected_edges[selected_index - 1] < 80, selected_edges
    if selected_index + 1 < count:
        assert selected_edges[selected_index + 1] < 80, selected_edges


@CARD
@still_capture_inputs
@walkthrough('Open CUSTOM SETTINGS BKT in DRIVE')
def row(camera, guide):
    settings_loaded(camera, SETTINGS_FILE)
    camera.prepare_still_capture()
    with guide.step('The shooting menu leaves CUSTOM SETTINGS BKT to DRIVE'):
        camera.return_to_shooting()
        camera.shooting_menu()
        menu = camera.menu()
        visible = [row for row, status in zip(menu['raw_items'], menu['item_statuses'])
                   if status < 3]
        if menu['owner'] == 'focalized-ui':
            items = {camera.symbols[name] for name in ('custom_settings_bkt_item',
                                                     'custom_settings_bkt_drive_item')}
            assert items.isdisjoint(row['menu_item'] for row in visible), menu
        else:
            assert {0x1b0, 0x1b1}.isdisjoint(row['value'] for row in visible), menu
        camera.return_to_shooting()
    target = camera.word('FM_customSettingsBkt_driveSetting')
    key = camera.word('FM_customSettingsBkt_driveKey')
    status = camera.word('FM_customSettingsBkt_driveStatus')
    modes = camera.word(camera.symbols['x70_drive_mode_count'])
    scanner = camera.symbols.get('recipe_qr_scan_item')
    software_symbol = camera.symbols.get('software_nd_item')
    # One DRIVE row each for this mod, SOFTWARE ND and the QR scanner when built.
    expected_modes = 1 + (software_symbol is not None) + bool(scanner)
    assert status == 0 and target and key and modes == expected_modes, (
        status, target, key, modes, expected_modes)
    with guide.step('Open DRIVE'):
        camera.return_to_shooting()
        open_drive_menu(camera)
    with guide.step('CUSTOM SETTINGS BKT is selected after FILM SIMULATION BKT'):
        count, keys = rows(camera)
        assert count == 9 + modes, (count, keys, modes)
        assert keys.index(key) == keys.index(6) + 1, (count, keys, key)
        stock = stock_keys(camera.catalog.firmware_id)
        assert [row for row in keys if row in stock] == stock, (count, keys)
        leaf_base = camera.symbols['x70_drive_children']
        if software_symbol is not None:
            software = camera.inventory.items[software_symbol]
            assert any(camera.word(camera.word(leaf_base + 8 * index + 4) + 8) ==
                       camera.setting_id(software) for index in range(count)), (count, keys)
        if scanner:
            scanner_setting = camera.setting_id(camera.inventory.items[scanner])
            assert any(camera.word(camera.word(leaf_base + 8 * index + 4) + 8) ==
                       scanner_setting for index in range(count)), (count, keys)
        cursor = camera.symbols['menu_cursor']
        film_setting = camera.word(camera.word(leaf_base + 8 * keys.index(6) + 4) + 8)
        for _ in range(count + 1):
            camera.press('up')
        seen = []
        for _ in range(count):
            menu = camera.menu()
            seen.append((menu['setting_id'], camera.word(cursor), camera.word(cursor + 8)))
            if menu['setting_id'] == target:
                break
            camera.press('down')
        assert menu['setting_id'] == target, seen
        assert seen[-2][0] == film_setting, (seen, film_setting)
        # The capture during the last key pulse can still hold the previous
        # row's frame. Let the camera run on until DRIVE has repainted the
        # sidebar and detail for this cursor position.
        camera.advance(100_000_000)
        camera.wait_until(lambda: camera.render_probe()['ui_idle'],
                          'DRIVE redraw after selecting CUSTOM SETTINGS BKT', seconds=10)
    with guide.step('Every sidebar row has an icon and CUSTOM SETTINGS BKT is highlighted'):
        assert_sidebar(guide, count, keys.index(key), sidebar_top(camera.catalog.firmware_id, count))
    with guide.step('The detail names CUSTOM SETTINGS BKT'):
        label = camera.word('FM_customSettingsBkt_driveLabel')
        text = bytes(camera.board.read_memory(label, 24, 0))
        assert text.split(b'\0', 1)[0] == b'CUSTOM SETTINGS BKT', text
        assert camera.word('FM_customSettingsBkt_driveIcon'), 'missing DRIVE icon'
    camera.press('back')
