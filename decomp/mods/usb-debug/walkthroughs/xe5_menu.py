"""USB DEBUGGING in the FUJIMOD menu on X-Processor 5: the running configuration byte, RAM only."""
import json
from pathlib import Path

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.xe5_choices import CaptureChoices


@needs_built('lib-menu-projection/xp5')
@walkthrough('USB DEBUGGING in the FUJIMOD menu', role='test')
def xp5_usb_debugging(camera, guide):
    menu = CaptureChoices(camera, guide)
    target = Path(__file__).parents[3] / f'mods/targets/{camera.inventory.manifest["target"]}.json'
    pointer = int(json.loads(target.read_text())['config_blob_pointer'], 0)

    def configuration():
        blob = int.from_bytes(camera.board.read_memory(pointer, 8, 0), 'little')
        return camera.board.read_memory(blob + 0xf7, 1, 0)[0]

    assert configuration() == 0
    menu.open('MOD SETTINGS')
    row = menu.first_row('usb-debug')
    for index in (1, 0):
        menu.choose(row, 'USB DEBUGGING', ('OFF', 'ON'), index)
        assert configuration() == index
    camera.return_to_shooting()
