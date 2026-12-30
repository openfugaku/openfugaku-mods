"""The two bracket slots are filenames in FUJIMOD/SETTINGS.JSN. A slot that
no longer names a visible custom setting is cleared back to empty."""
import json
import struct

from decomp.mods.recipes.import_recipe import file_document
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files, settings_loaded

SETTINGS = 'FUJIMOD/SETTINGS.JSN'
STATE = 'FM_customSettingsBkt_state'
SETTINGS_FILE = 'FM_customSettingsBkt_settings'
INDEX = 28
GENERATION = 36
READY = 40


def document(index, name):
    return json.dumps(file_document({
        'v': 1, 'name': name, 'author': 'Walkthrough fixture',
        'film_simulation': 'Provia', 'iso': 200, 'dynamic_range': 'dr100',
        'white_balance': 'auto', 'white_balance_red': 0, 'white_balance_blue': 0,
        'highlight': 0, 'shadow': 0, 'color': 0, 'sharpness': 0,
        'high_iso_nr': 0}), separators=(',', ':')).encode('ascii')


CARD = card_files({
    'FUJIMOD/CSETTING/CS00000.JSN': document(0, 'First slot'),
    'FUJIMOD/CSETTING/CS00001.JSN': document(1, 'Hidden setting'),
    'FUJIMOD/CSETTING/CS00002.JSN': document(2, 'Third file'),
    SETTINGS: json.dumps({
        'custom_settings_bkt': {'slot1': 'CS00000.JSN',
                                'slot2': 'CS00001.JSN'},
        'recipe_marks': {'hidden': 'CS00001.JSN'}}).encode('ascii'),
})


def state(camera):
    address = camera.symbols[STATE]
    raw = bytes(camera.board.read_memory(address, 44, 0))
    files = [raw[slot * 13:slot * 13 + 13].split(b'\0', 1)[0].decode('ascii')
             for slot in range(2)]
    indices = [int.from_bytes(raw[INDEX + slot * 4:INDEX + slot * 4 + 4], 'little', signed=True)
               for slot in range(2)]
    return dict(files=files, indices=indices,
                generation=int.from_bytes(raw[GENERATION:GENERATION + 4], 'little'),
                ready=int.from_bytes(raw[READY:READY + 4], 'little', signed=True))


@CARD
@walkthrough('Keep visible bracket references and clear the others')
def slots(camera, guide):
    settings_loaded(camera, SETTINGS_FILE)
    with guide.step('Open the menu once so the overlay and card boot complete'):
        camera.press('menu')
        camera.wait_until(camera.menu_is_open, 'menu after power on', seconds=15)
        camera.press('back')
        camera.return_to_shooting()
        camera.wait_until(lambda: struct.unpack('<2i', bytes(camera.board.read_memory(
            camera.symbols['recipes_status'], 8, 0)))[1] == 1, 'custom setting catalog', seconds=60)
    with guide.step('The settings file has read the bracket slots'):
        camera.wait_until(lambda: state(camera)['ready'] == 1,
                          'bracket slots resolved', seconds=10)
        current = state(camera)
        assert current['files'][0] == 'CS00000.JSN', current
        assert current['indices'][0] >= 0, current
        assert current['files'][1] == '', current
        assert current['indices'][1] == -1, current
        assert current['generation'] > 0, current
    with guide.step('The cleared slots are queued for the card'):
        camera.wait_until(lambda: camera.word(camera.symbols[SETTINGS_FILE] + 48) == 1,
                          'cleared slots queued for the card', seconds=10)
