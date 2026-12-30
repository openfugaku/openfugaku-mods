"""A bound Q button opens its setting's native picker and applies a value."""
import json

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files
from .controls import ACTIONS, choose, picker_readback, saved_action

ISO_INDEX = next(index for index, action in enumerate(ACTIONS, 1) if action['id'] == 'iso')
ISO = ACTIONS[ISO_INDEX - 1]


@card_files({'FUJIMOD/SETTINGS.JSN': json.dumps({'controls': {'dial': {
    'version': 3, 'quick_menu_button': {'action': 'stock'}}}}).encode('ascii')})
@walkthrough('Open ISO with Q and apply a value', role='test', feature='unlocked_controls')
def open_picker(camera, guide):
    row = 'bindings_row_quick_menu_button'
    choose(camera, guide, row, ISO_INDEX, 'Choose ISO')

    def verify(camera, guide):
        camera.return_to_shooting()
        camera.wait_until(lambda: saved_action(camera, 'iso'), 'native Q binding save', seconds=10)
        picker_readback(camera, guide, ISO)

    camera.verify_option(row, ISO_INDEX, verify)
