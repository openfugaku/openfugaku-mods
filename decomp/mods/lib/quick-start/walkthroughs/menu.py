"""QUICK START in SET-UP > POWER MANAGEMENT: shown after the stock rows,
loaded from SETTINGS.JSN at boot, saved when changed, and OFF powers off.

A power cycle with QUICK START on would sleep instead (sleep.py), and the
emulator cannot wake from that sleep, so the boot load is shown with a card
that already holds 10 minutes (what the camera finds after a power cycle), and
the save by reading the card back. Switching to OFF then power cycles for real:
the cycle itself requires the supply hold released (a full power-off), and the
row reads OFF after the cold boot.
"""

from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.framing.outcomes import apply_menu_choice
from tools.walkthroughs.menu_labels import open_value, select_reference
from tools.walkthroughs.applicability import needs
from tools.walkthroughs import saved_settings

ITEM = 'quick_start_item'
OFF, TEN, TWENTY_THREE = 0, 1, 2
SECONDS = {OFF: 0, TEN: 600, TWENTY_THREE: 1428}
MINUTES = {OFF: 0, TEN: 10, TWENTY_THREE: 23}   # SETTINGS.JSN menu.quick_start
SETTINGS = b'{"menu":{"quick_start":10}}'


def _saved(camera):
    document = saved_settings.saved(camera)
    if not isinstance(document, dict):
        return None
    return document.get('menu', {}).get('quick_start', 0)


def _seconds(camera):
    return camera.word(camera.symbols['x70_quick_start_seconds'])


def _read(camera, guide, index, label):
    row = ref(menu=ITEM)
    with guide.step(t'Open {row.path()}'):
        focused = select_reference(camera, row)
    open_value(camera, row, row=focused)
    with guide.step(f'QUICK START reads {label}'):
        assert camera.menu()['selected_item']['value'] == index
    camera.press('menu')


# Two guides, each inside the 60 CPU-second walkthrough limit on a loaded VM.
@needs(ref(menu=ITEM))
@card_files({'FUJIMOD/SETTINGS.JSN': SETTINGS})
@walkthrough('QUICK START: 10 MIN loaded at boot, 23 MIN saved when chosen', role='hero',
             hero=ref(menu=ITEM))
def persistence(camera, guide):
    camera.wait_until(lambda: _seconds(camera) == SECONDS[TEN], 'QUICK START loaded from the card', seconds=15)
    _read(camera, guide, TEN, '10 MIN from SETTINGS.JSN')
    apply_menu_choice(camera, guide, ITEM, TWENTY_THREE, '23 MIN')

    def verify(camera, guide):
        camera.return_to_shooting()
        camera.wait_until(lambda: _saved(camera) == MINUTES[TWENTY_THREE], 'QUICK START 23 MIN saved', seconds=10)
        with guide.step('Back in live view, QUICK START 23 MIN is saved on the card'):
            assert _seconds(camera) == SECONDS[TWENTY_THREE]
    camera.verify_option(ITEM, TWENTY_THREE, verify)


@needs(ref(menu=ITEM))
@card_files({'FUJIMOD/SETTINGS.JSN': b'{"menu":{"quick_start":23}}'})
@walkthrough('QUICK START: OFF saved, POWER OFF powers off fully, OFF after the cold boot')
def off_power_cycle(camera, guide):
    camera.wait_until(lambda: _seconds(camera) == SECONDS[TWENTY_THREE], 'QUICK START loaded from the card',
                      seconds=15)
    apply_menu_choice(camera, guide, ITEM, OFF, 'OFF')
    camera.return_to_shooting()
    camera.wait_until(lambda: _saved(camera) == MINUTES[OFF], 'QUICK START OFF saved', seconds=10)
    assert _seconds(camera) == 0
    with guide.fixture('Turn POWER off (QUICK START OFF: full power-off), then cold boot with the same card'):
        camera.power_cycle()
    camera.wait_until(lambda: _saved(camera) is not None, 'SETTINGS.JSN readable after boot', seconds=15)
    _read(camera, guide, OFF, 'OFF after the power cycle')
    assert _seconds(camera) == 0 and _saved(camera) == MINUTES[OFF]
