"""CUSTOM SETTING BKT on the X-T20: CUSTOM 1 is the current settings, and CUSTOM 2 and CUSTOM 3 take any
of the body's C1 to C7 or none."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.settings_save import wait_loaded
from tools.walkthroughs.value_items import every_value

CHOICES = ((0, '---'), *((slot, f'C{slot}') for slot in range(1, 8)))


def _slots(camera):
    return tuple(camera.board.read_memory(camera.symbols['FM_customSettingsBkt'], 2, 0))


def _slot(camera, guide, slot):
    """Every choice of one frame's row, ending on the empty one; the other frame keeps its own."""
    camera.set_focus_mode('mf')
    wait_loaded(camera)
    assert _slots(camera) == (0, 0), _slots(camera)
    expected = lambda index: (index, 0) if slot == 2 else (0, index)
    every_value(camera, guide, f'csbkt_slot{slot}_item', f'CUSTOM {slot}', (*CHOICES[1:], CHOICES[0]),
                applied=lambda index: _slots(camera) == expected(index),
                section='custom_settings_bkt',
                saved=lambda document, index: document.get(f'slot{slot}') == index)


@walkthrough('Choose every custom setting for CUSTOM 2')
def custom_2(camera, guide):
    _slot(camera, guide, 2)


@walkthrough('Choose every custom setting for CUSTOM 3')
def custom_3(camera, guide):
    _slot(camera, guide, 3)
