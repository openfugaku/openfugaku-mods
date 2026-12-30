"""X-T3 5.11: CUSTOM SETTINGS BKT in the Focal menu: each slot of its page and the BKT SELECT choice."""
import struct

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import focal_nav as nav

CHOICES = ['---', *(f'C{number}' for number in range(1, 8))]


def _open_bkt_setting(camera):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_titles(camera).index('SHOOTING SETTING'))
    for page in ('DRIVE SETTING', 'BKT SETTING'):
        nav.enter_group(camera, page)


def _walk_slot(camera, guide, slot, item, label):
    held = lambda: list(struct.unpack('<2B', camera.read(camera.symbols['FM_customSettingsBkt'], 2)))
    _open_bkt_setting(camera)
    nav.enter_group(camera, 'CUSTOM SETTINGS BKT')
    nav.goto_row(camera, 'CUSTOM 1')
    assert dict(nav.window(camera))['CUSTOM 1'] == 'CURRENT', nav.window(camera)
    assert held() == [0, 0], held()
    nav.open_picker(camera, label)
    assert nav.picker_item(camera) == item, (label, nav.picker_item(camera))
    nav.apply_choice(camera, 0)
    assert nav.walk_picker(camera, guide, label, lambda: held()[slot]) == CHOICES
    assert held() == [0, 0], held()
    nav.close_page(camera)
    assert camera.focal_health().error == 0


@walkthrough('Choose the custom setting of the second bracket frame on the X-T3', role='test')
def second_frame(camera, guide):
    _walk_slot(camera, guide, 0, 'csbkt_slot2_item', 'CUSTOM 2')


@walkthrough('Choose the custom setting of the third bracket frame on the X-T3', role='test')
def third_frame(camera, guide):
    _walk_slot(camera, guide, 1, 'csbkt_slot3_item', 'CUSTOM 3')


@walkthrough('Choose CUSTOM SETTINGS BKT in BKT SELECT on the X-T3', role='test')
def select(camera, guide):
    """Stock holds FILM SIMULATION BKT under both rows, so the row's text is what tells them apart."""
    _open_bkt_setting(camera)
    for choice in ('CUSTOM SETTINGS BKT', 'FILM SIMULATION BKT', 'CUSTOM SETTINGS BKT'):
        with guide.step(f'Choose BKT SELECT > {choice}'):
            nav.set_row(camera, 'BKT SELECT', choice)
    nav.close_page(camera)
    assert camera.focal_health().error == 0
