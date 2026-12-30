"""The X-S10 3.11 CUSTOM SETTINGS BKT rows of the Focal page's SHOOTING SETTING tab, for this mod's guides."""
from emulator.viewer.xs10_311 import focal_nav as nav
from tools.walkthroughs import saved_settings

IMAGE_QUALITY, SHOOTING = 'IMAGE QUALITY SETTING', 'SHOOTING SETTING'
CHOICE, FRAME2, FRAME3 = 'CUSTOM SETTINGS BKT', 'CUSTOM BKT FRAME 2', 'CUSTOM BKT FRAME 3'
OPTIONS = {CHOICE: ('OFF', 'ON'), FRAME2: ('---', 'C1', 'C2', 'C3', 'C4'), FRAME3: ('---', 'C1', 'C2', 'C3', 'C4')}
# struct FM_CustomSettingsBkt (xpp/custom_settings_bkt.h): the two frames' slots, grouped_filenames, on.
STATE = {FRAME2: 0, FRAME3: 1, CHOICE: 3}


def held(camera, label):
    """The mod's own state of a row, which is the row's choice index."""
    return camera.read(camera.mod_address('FM_customSettingsBkt') + STATE[label], 1)[0]


def saved(camera):
    """(on, slot2, slot3) as SETTINGS.JSN keeps them; None before the first save and while one is in progress."""
    from fujimod._native.emulator import NativeError
    try:
        section = saved_settings.section(camera, 'custom_settings_bkt', {})
    except NativeError as error:
        if str(error) == 'Card path not found':     # before the first save
            return None
        raise
    return None if section is None else (section.get('on'), section.get('slot2'), section.get('slot3'))


def open_tab(camera, title):
    nav.open_page(camera)
    tab = nav.tab_index(camera, title)
    if nav.state(camera).tab != tab:
        nav.rail_to(camera, tab)


def close(camera):
    nav.close_page(camera)
    assert camera.focal_health().error == 0, camera.focal_health()
    record = camera.catalog.modes['record']
    camera.wait_until(lambda: not camera.menu_open() and camera.mode() == record and camera._drawn(),
                      'a drawn REC screen after the Focal page', seconds=5)


def choose(camera, guide, choices):
    """The rows of `choices` ({caption: choice index}) in the menu's order, then back to the shooting screen."""
    open_tab(camera, SHOOTING)
    for label, index in choices.items():
        with guide.step(f'SHOOTING SETTING > {label}: choose {OPTIONS[label][index]}'):
            nav.open_picker(camera, label)
            nav.apply_choice(camera, index)
        nav.wait_row_shows(camera, label, OPTIONS[label][index])
        assert held(camera, label) == index, (label, held(camera, label))
    close(camera)
