"""Record the shared value catalog once, in independent bounded segments."""
import json

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files
from decomp.mods.lib.bindings.gen_catalog import stock_actions
from tools.walkthroughs import saved_settings


ACTION = max(stock_actions('x70-110'), key=lambda action: len(action['values']))
BATCH_SIZE = 4


def _batch(first, stop):
    values = ACTION['values']
    # Every segment starts beside its first choice, so its first native
    # selection changes the preboot value too. Segments can run independently.
    settings = {'controls': {'dial': {'version': 3, 'exposure_compensation_dial': {
        'action': ACTION['id'], 'positions': [values[(first + 1) % len(values)]['name']]}}}}
    files = {'FUJIMOD/SETTINGS.JSN': json.dumps(settings).encode('ascii')}

    @card_files(files)
    @walkthrough(f'Save shared binding values {first + 1}–{stop}')
    def choices(camera, guide):
        row = 'bindings_position_0'
        capacity = camera.inventory.items[camera.symbols[row]]['choice_count']
        assert len(values) == capacity, 'Largest stock catalog differs from the compiled value capacity'
        for index in range(first, stop):
            value = values[index]
            camera.open_menu_item('bindings_row_exposure_compensation_dial')
            camera.open_menu_item(row)
            menu = camera.menu()
            direction = 'up' if index < menu['selected_item']['value'] else 'down'
            with guide.step('Choose ' + value['name']):
                camera.until(direction, lambda menu: menu['selected_item']['value'] == index,
                             len(menu['raw_items']))
            camera.press('menu')

            def verify(camera, guide):
                # Settings writes run in idle REC, after leaving SET-UP.
                camera.return_to_shooting()
                def saved():
                    try:
                        binding = (saved_settings.saved(camera) or {})['controls']['dial']['exposure_compensation_dial']
                        return (binding['action'] == ACTION['id'] and binding['positions'][0] == value['name'])
                    except KeyError:
                        return False
                camera.wait_until(saved, 'native binding value save', seconds=10)
                with guide.step('Saved ' + value['name']):
                    assert saved()

            camera.verify_option(row, index, verify)
        camera.return_to_shooting()
    choices.walkthrough_factory = True
    return choices


for _first in range(0, len(ACTION['values']), BATCH_SIZE):
    _stop = min(_first + BATCH_SIZE, len(ACTION['values']))
    _guide = _batch(_first, _stop)
    globals()[f'values_{_first + 1:04d}_{_stop:04d}'] = _guide
del _guide
