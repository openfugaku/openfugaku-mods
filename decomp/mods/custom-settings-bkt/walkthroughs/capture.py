"""One shutter press develops the live setting and each filled bracket slot."""
import json
import struct

from decomp.mods.recipes.import_recipe import file_document
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.drive import choose_focal_drive, drive_setting_id, focal_drive_picker, open_drive_menu
from tools.walkthroughs.target import stock_setting_ids
from tools.walkthroughs.fixtures import card_files, settings_loaded, still_capture_inputs
from tools.walkthroughs.films.catalog import catalog
from tools.walkthroughs.films.choices import expected_recipe
from tools.walkthroughs.films.photo import assert_still_photo_pixels
from tools.walkthroughs.films.selection import selected_film

PROBE = 'FM_customSettingsBkt_probe'
SETTINGS_FILE = 'FM_customSettingsBkt_settings'
SETTINGS = 'FUJIMOD/SETTINGS.JSN'
# The stock DRIVE root's FILM SIMULATION BKT key, and the drive mode
# (ui_input_settings +0x10 on the X70) it applies.
FILM_BRACKET_KEY = 6
DRIVE_MODE = 0x10
FILM_BRACKET_MODE = 5


def document(index, name, film, **values):
    body = file_document({'v': 1, 'name': name, 'author': 'Walkthrough fixture',
            'film_simulation': film, 'iso': 200, 'dynamic_range': 'dr100',
            'white_balance': 'auto', 'white_balance_red': 0, 'white_balance_blue': 0,
            'highlight': 0, 'shadow': 0, 'color': 0, 'sharpness': 0,
            'high_iso_nr': 0, **values})
    return json.dumps(body, separators=(',', ':')).encode('ascii')


CARD = card_files({
    'FUJIMOD/CSETTING/CS00000.JSN': document(0, 'Current Provia', 'Provia'),
    'FUJIMOD/CSETTING/CS00001.JSN': document(1, 'Slot one Velvia', 'Velvia'),
    'FUJIMOD/CSETTING/CS00002.JSN': document(2, 'Slot two Astia', 'Astia'),
    SETTINGS: json.dumps({
        'custom_settings_bkt': {'slot1': 'CS00001.JSN', 'slot2': 'CS00002.JSN'},
        'recipes': {'current': 'CS00000.JSN', 'auto_update': False, 'stock_imported': True},
        'recipe_marks': {'hidden': ''}}).encode('ascii'),
})


def open_drive(camera):
    camera.return_to_shooting()
    open_drive_menu(camera)


def select_drive_row(camera, setting):
    row_count = 9 + camera.word('x70_drive_mode_count')
    seen = []
    for _ in range(row_count):
        current = camera.menu()['setting_id']
        seen.append(current)
        if current == setting:
            return
        camera.press('down')
    raise AssertionError(('DRIVE row was not reachable', setting, seen))


def choose_custom_bracket(camera, guide):
    if focal_drive_picker(camera):
        category = camera.word('FM_customSettingsBkt_driveKey')
        with guide.step('Choose CUSTOM SETTINGS BKT'):
            choose_focal_drive(camera, (category << 16) | 1,
                               lambda: camera.word('FM_customSettingsBkt_drive') == 1,
                               'CUSTOM SETTINGS BKT accepted and DRIVE closed')
    else:
        open_drive(camera)
        with guide.step('Choose CUSTOM SETTINGS BKT'):
            select_drive_row(camera, camera.word('FM_customSettingsBkt_driveSetting'))
        camera.press('menu')
    camera.return_to_shooting()
    with guide.step('CUSTOM SETTINGS BKT is active'):
        activations = camera.word('FM_customSettingsBkt_driveActivations')
        storage = camera.word('FM_customSettingsBkt_slotStorage')
        assert activations > 0 and camera.word('FM_customSettingsBkt_drive') == 1, (
            activations, camera.menu())
        assert storage, storage


def choose_stock_image(camera, guide):
    with guide.step('A stock drive mode releases the slot snapshots'):
        from emulator.testbed.guest_calls import guest_call
        action = guest_call(camera.board,
                            camera.symbols['qfn_stock_action_for_setting'], drive_setting_id(camera.catalog.firmware_id))
        assert action
        assert guest_call(camera.board, camera.symbols['action_allowed'],
                          action, 0) == 1
        assert guest_call(camera.board, camera.symbols['action_apply'],
                          action, 0) == 1
        camera.return_to_shooting()
        camera.wait_until(lambda: camera.word('FM_customSettingsBkt_drive') == 0,
                          'stock drive mode', seconds=10)
        assert camera.word('FM_customSettingsBkt_drive') == 0, camera.word(
            'FM_customSettingsBkt_driveActivations')
        assert camera.word('FM_customSettingsBkt_slotStorage') == 0
        assert camera.word('FM_customSettingsBkt_prefetched') == 0


def choose_film_bracket(camera, guide):
    if focal_drive_picker(camera):
        with guide.step('Choose FILM SIMULATION BKT'):
            choose_focal_drive(camera, FILM_BRACKET_KEY,
                               lambda: camera.word(camera.symbols['ui_input_settings']
                                                   + DRIVE_MODE) == FILM_BRACKET_MODE,
                               'FILM SIMULATION BKT accepted and DRIVE closed')
    else:
        open_drive(camera)
        with guide.step('Choose FILM SIMULATION BKT'):
            select_drive_row(camera, stock_setting_ids(camera.catalog.firmware_id)['UI_SETP_FSIM_BKT'])
            camera.press('right', navigation=True)
            camera.press('menu')
    camera.return_to_shooting()


def probe(camera):
    return struct.unpack('<4I', bytes(camera.board.read_memory(camera.symbols[PROBE], 16, 0)))


@CARD
@still_capture_inputs
@walkthrough('Develop the live setting and the filled bracket slots')
def frames(camera, guide):
    settings_loaded(camera, SETTINGS_FILE)
    camera.prepare_still_capture()
    camera.wait_until(lambda: struct.unpack('<2i', bytes(camera.board.read_memory(
        camera.symbols['recipes_status'], 8, 0)))[1] == 1, 'custom setting catalog', seconds=60)
    choose_custom_bracket(camera, guide)
    choose_stock_image(camera, guide)
    choose_film_bracket(camera, guide)
    choose_custom_bracket(camera, guide)
    camera.wait_until(
        lambda: camera.word(camera.symbols['FM_customSettingsBkt_prefetched']) == 2,
        'slot recipes resident', seconds=30)
    with guide.step('The live film is CURRENT SETTINGS'):
        assert selected_film(camera) == 0
    with guide.step('One shutter press develops three custom settings'):
        capture = camera.take_photo(expected_count=3, hold_seconds=3)
        photos = capture['photos']
        assert len(photos) == 3, 'CURRENT plus two slots must produce three JPEGs'
        values = probe(camera)
        camera.guide.report['custom_settings_bkt_probe'] = dict(settings=values[0],
                                                               inputs=values[1], requested=values[2])
    icons = catalog(camera).films
    for number, (film_name, value) in enumerate((('Provia', 0), ('Velvia', 3), ('Astia', 1))):
        film = next(film for film in icons if film.value == value)
        index = next(i for i, candidate in enumerate(icons) if candidate.value == value)
        with guide.step(f'Frame {number + 1} is {film_name}'):
            assert_still_photo_pixels(camera, photos[number], expected_recipe(camera, index),
                                      start_index=number, selected=film.value)
