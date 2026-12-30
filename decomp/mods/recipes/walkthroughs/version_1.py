"""Recipe files Fujimod 0.3.1 and older saved (schema version 1) load, and loading leaves them alone."""
import json
from pathlib import Path

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files

from ._helpers import current_file, open_q, shooting_film, status, wait_card
from .recall_repeat import KELVINS, RECALL, live

FILES = Path(__file__).resolve().parents[1] / 'tests/upgrade/version1'
KODACHROME, CHRIS_CLASSIC = 'KODAC000.JSN', 'CHRISCLS.JSN'
CARD = {f'FUJIMOD/CSETTING/{name}': (FILES / name).read_bytes() for name in (KODACHROME, CHRIS_CLASSIC)}
SETTINGS = {'recipes': {'c1': CHRIS_CLASSIC, 'c2': KODACHROME, 'auto_update': False}}
# Slot, file, film simulation and the live settings each file asks for.
LOADS = (
    (1, KODACHROME, 13, {'white_balance': 'daylight', 'sharpness': 0}),
    (0, CHRIS_CLASSIC, 15, {'white_balance': 'kelvin', 'color_temperature': KELVINS.index(6300), 'sharpness': 0}),
)


@card_files({**CARD, 'FUJIMOD/SETTINGS.JSN': json.dumps(SETTINGS).encode('ascii')})
@walkthrough('Custom settings saved by Fujimod 0.3.1 and older load')
def version_1_files_load(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=len(CARD))
    for slot, file, film, wanted in LOADS:
        open_q(camera, guide)
        with guide.step(f'Choose C{slot + 1}'):
            for _ in range(8):
                if camera.q_preview(RECALL) == slot:
                    break
                camera.dial(1)
            assert camera.q_preview(RECALL) == slot
        camera.half_press_shutter()
        camera.return_to_shooting()
        wait_card(camera)
        with guide.step(f'C{slot + 1} is CURRENT and its settings are in effect'):
            assert status(camera)['current'] == slot
            assert current_file(camera) == file
            assert shooting_film(camera) == film
            assert live(camera) == wanted, (file, live(camera))
    with guide.step('The files on the SD card are unchanged'):
        for name, data in CARD.items():
            assert bytes(camera.card_file(name)) == data, name
