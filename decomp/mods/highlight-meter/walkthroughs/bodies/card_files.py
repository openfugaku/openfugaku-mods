"""X-S10 3.11: leaving the shooting screen writes no file of Fujimod's to the SD card.

The camera leaves REC for PLAY, for the menu and on its way to power-off. Up to 2026-12-26 a release then wrote
highlight-meter's diagnostic counters to FUJIMOD/HLMETER.TXT each time they had changed; now only a debug build does
(xpp/xp4_diag.c). The guide compares every file of FUJIMOD/, whatever mod it belongs to, before and after two rounds
of PLAY and back and the Focal menu and back. (The emulated card starts without the folder.) It
changes no setting, so SETTINGS.JSN stays as it is too."""
import json
from importlib import import_module

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xs10_311 import focal_nav as nav

handoff = import_module('decomp.mods.focalized-ui.xs10.walkthroughs._handoff')

SETTLED = 3                             # seconds: the mod looks at the UI mode once a second


def _files(camera):
    """The path and contents of every file in the card's FUJIMOD folder."""
    found = {}

    def walk(entries):
        for entry in entries:
            if entry['kind'] == 'directory':
                walk(entry.get('children') or ())
            elif entry['path'].upper().startswith('/FUJIMOD/'):
                found[entry['path'].upper()] = camera.card_file(entry['path'].lstrip('/'))
    walk(json.loads(camera.board.card_medium(0).tree()))
    return found


@walkthrough('Leaving the shooting screen writes nothing to the FUJIMOD folder of the card on the X-S10', role='test')
def nothing_written(camera, guide):
    record = camera.catalog.modes['record']
    handoff.run(camera, SETTLED)
    before = _files(camera)
    for turn in ('first', 'second'):
        with guide.step(f'PLAY, the {turn} time'):
            camera.press('play', until=lambda: camera.mode() != record, description='the shooting screen to close')
            handoff.run(camera, SETTLED)
        camera.press('play', until=lambda: camera.mode() == record, description='the shooting screen')
        handoff.run(camera, SETTLED)
        nav.open_page(camera)
        handoff.run(camera, SETTLED)
        nav.close_page(camera)
        handoff.run(camera, SETTLED)
        after = _files(camera)
        assert after == before, sorted(path for path in after if after[path] != before.get(path))
    assert camera.focal_health().error == 0
