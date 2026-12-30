"""X-T3 5.11 emulator coverage of SELECT SLOT (STILL) applied through the Focal page in REC.

Stock hands a new still slot to reccont (rec_init) and to the media task (message 0x110d) only when
its menu returns to REC; reccont's next recount picks the slot it uses from that preference (its SD
card must be present), reports it (REC_OUTPUT + 0x530) and the UI writes it back into property 0x37.
The Focal page stays in REC, so it hands the slot over itself (targets/xt3-511.json
rec_still_slot_prefer, media_slot_select_post). One cold boot of a production SD card with fujimod
and focalized-ui: SET UP > SAVE DATA SET-UP > SELECT SLOT (STILL) is set to the other slot through
the keypad. The emulator holds one SD card, in slot 1, so this checks the hand-over and the
agreement afterwards: reccont's recount reads the new preference, and after more than a second of
REC the property, reccont's current and reported slot agree, with the slot chosen when its SD card
is present, and REC still runs. Reccont entries are observed at instruction points, never driven.
"""
import tempfile
from pathlib import Path

import pytest
from fujimod.emulator.registers import R0, R1

from decomp.mods.focalized_ui.tests.test_xt3_root_native import OUT, close_page, menu_state, open_page, root_probe, without_glyph
from decomp.mods.focalized_ui.tests.xt3_mod_rows_support import SET_UP, enter_group, rail_to, row_index

# Static addresses of targets/xt3-511.json rec_still_slot_prefer and media_slot_select_post evidence.
REC_OUTPUT_SLOT = 0x16f4848      # REC_OUTPUT 0x16f4318 + 0x530: the slot reccont reports
RECCONT_CURRENT = 0x180e12d      # reccont's current slot
RECCONT_PREFERRED = 0x180e12e    # reccont's preferred still slot
MEDIA_SLOT = 0x16a6b68           # the media task's slot (0x110d)
CARD_STATE = 0x180e130           # reccont's per-slot SD card state (2: usable, 0x1153290)
SLOT_PREFER = 0x1153828          # rec_still_slot_prefer
SLOT_PICK = 0x11546bc            # reccont's slot pick (r1 1: the still slot)
SLOT_REPORT = 0x1d21ba0          # the UI's write-back of REC_OUTPUT + 0x530 into 0x37
SELECT_SLOT_STILL = 0x37
HOLD_INSTRUCTIONS = 1_500_000_000  # more than a second of REC at the declared clock
CPU_SECONDS = 2400

pytestmark = [pytest.mark.slow, pytest.mark.focalized_ui_cpu_seconds(CPU_SECONDS),
              pytest.mark.timeout(CPU_SECONDS)]


@pytest.fixture(scope='module')
def camera():
    from emulator.viewer.camera_catalog import CameraCatalog
    from emulator.viewer.xt3_511.card import CardBuild
    from tools.sd_boot import xp4_mods
    OUT.mkdir(parents=True, exist_ok=True)
    work = tempfile.mkdtemp(prefix='xt3-select-slot-', dir=OUT)
    mods, card = Path(work) / 'mods', Path(work) / 'card'
    xp4_mods.request_build('xt3-511', ['fujimod', 'focalized-ui'], mods)
    xp4_mods.compose_sd_card('xt3-511', mods, card, packing='packed', variant='production', sd_card_read='rom')
    catalog = CameraCatalog.load('xt3-511')
    inventory = CardBuild.load(card, mods, firmware_id=catalog.data['firmware_id'],
                               firmware_sha256=catalog.data['firmware_sha256'])
    return catalog.implementation('camera')(inventory, Path(work) / 'run', catalog=catalog)


def slot_bytes(camera):
    return dict(rec_output=camera.read(REC_OUTPUT_SLOT, 1)[0], current=camera.read(RECCONT_CURRENT, 1)[0],
                preferred=camera.read(RECCONT_PREFERRED, 1)[0], media=camera.u32(MEDIA_SLOT))


def goto_select_slot(camera):
    """Focus the SELECT SLOT row for still images of the list the page shows."""
    for _ in range(menu_state(camera)['rows'] + 1):
        state = menu_state(camera)
        label = without_glyph(state['labels'][row_index(state)])
        if 'SELECT SLOT' in label and 'MOVIE' not in label:
            print('rows', state['labels'], state['values'], state['opens'])
            return state
        camera.press('down', until=lambda before=state['row']: menu_state(camera)['row'] != before,
                     description='the SELECT SLOT row')
    raise AssertionError('no SELECT SLOT (STILL) row')


def apply_choice(camera, index):
    """Open the focused SELECT SLOT picker, apply choice `index` and return the page state."""
    camera.press('menu_ok', until=lambda: menu_state(camera)['picker'] == 1, description='the slot picker')
    state = menu_state(camera)
    assert state['property'] == SELECT_SLOT_STILL and state['choices'] == 2, state
    while menu_state(camera)['choice'] != index:
        before = menu_state(camera)['choice']
        camera.press('down', until=lambda before=before: menu_state(camera)['choice'] != before,
                     description='the next slot')
    count = menu_state(camera)['apply_count']
    key = menu_state(camera)['choice_key']
    camera.press('menu_ok', until=lambda: menu_state(camera)['picker'] == 0, description='the slot to apply')
    state = menu_state(camera)
    assert state['apply_count'] == count + 1 and state['apply_refused'] == 0, state
    return key


class SlotWatch:
    """The hand-over and reccont's recount in order: (event, value) at each entry."""

    def __init__(self, camera):
        self.camera, self.events = camera, []
        board = camera.board
        board.instruction_observer = self._hit
        for core in range(len(board.cpus)):
            board.instruction_points(core, [SLOT_PREFER, SLOT_PICK, SLOT_REPORT])

    def _hit(self, cpu, _core, pc):
        read = self.camera.read
        if pc == SLOT_PREFER:
            self.events.append(('prefer', cpu.reg_read(R0)))
        elif pc == SLOT_PICK and cpu.reg_read(R1) == 1:
            self.events.append(('pick', read(RECCONT_PREFERRED, 1)[0]))
        elif pc == SLOT_REPORT:
            self.events.append(('report', read(REC_OUTPUT_SLOT, 1)[0]))
        return None


def hold(camera):
    end = camera.board.instructions + HOLD_INSTRUCTIONS
    camera.wait_until(lambda: camera.board.instructions >= end, 'a second of REC',
                      instruction_limit=HOLD_INSTRUCTIONS + 100_000_000)


def test_xt3_select_slot_still(camera):
    assert root_probe(camera)['registered'] == 1 and root_probe(camera)['error'] == 0
    record = camera.catalog.modes['record']
    watch = SlotWatch(camera)
    print('boot', slot_bytes(camera), 'cards', list(camera.read(CARD_STATE, 2)))
    open_page(camera)
    rail_to(camera, SET_UP)
    enter_group(camera, 'SAVE DATA SET-UP')
    goto_select_slot(camera)
    camera.press('menu_ok', until=lambda: menu_state(camera)['picker'] == 1, description='the slot picker')
    original = menu_state(camera)['choice']
    camera.press('back', until=lambda: menu_state(camera)['picker'] == 0, description='the picker to cancel')
    index = 1 - original
    del watch.events[:]
    key = apply_choice(camera, index)
    hold(camera)
    slots, cards = slot_bytes(camera), list(camera.read(CARD_STATE, 2))
    # The picker reads the property afresh when it opens.
    camera.press('menu_ok', until=lambda: menu_state(camera)['picker'] == 1, description='the slot picker')
    state = menu_state(camera)
    camera.press('back', until=lambda: menu_state(camera)['picker'] == 0, description='the picker to cancel')
    print('applied', index, hex(key), 'value', hex(state['value']), slots, 'cards', cards, watch.events)
    # The hand-over reached reccont before its recount, and the recount read it.
    prefer = watch.events.index(('prefer', index))
    assert ('pick', index) in watch.events[prefer:], watch.events
    assert slots['media'] == index, slots
    # Afterwards the property is reccont's slot, the one chosen when its SD card is usable.
    held = slots['current'] if cards[index] != 2 else index
    assert slots['current'] == slots['rec_output'] == held, (slots, cards)
    assert state['value'] == (key if held == index else state['choice_key']), state
    assert state['choice'] == held, (state, slots)
    assert camera.mode() == record, camera.state()
    # REC keeps running after the page closes.
    close_page(camera)
    hold(camera)
    assert camera.mode() == record and camera.menu_open() == 0, camera.state()
    print('closed', slot_bytes(camera), camera.state())
    assert root_probe(camera)['error'] == 0
