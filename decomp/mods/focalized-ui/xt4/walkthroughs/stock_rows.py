"""X-T4 2.12: rows of the Focal menu that stock runs itself, opened with MENU/OK and left with BACK.

FOCAL_XT3_MENU_STOCK_LISTS names their settings; the X-S10 3.11's guides (xs10/walkthroughs/stock_actions.py,
interval_timer.py) tell what went wrong with each as a Focal page. EDIT/SAVE CUSTOM SETTING is the X-T4's own shape:
CUSTOM 1 to 7, each opening one page of commands (save, name, reset). AREA SETTING is stock's world map: its 38 areas
have no readable name on a Focal page. MULTI EXPOSURE's ON opens the exposure modes, and its row shows the mode while it
is ON, as stock's row does (its reader's case at 0x039d4cb4). No command is run here."""
import struct

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt4_212 import focal_nav as nav

# (tab, groups, row, the setting of stock's list). INTERVAL TIMER SHOOTING opens on its hour's column.
ROWS = (('SHOOTING SETTING', (), 'INTERVAL TIMER SHOOTING', 0x3c6),
        ('SHOOTING SETTING', (), 'MULTI EXPOSURE', 0x4e7),
        ('SET UP', ('USER SETTING',), 'SENSOR CLEANING', 0x264),
        ('SET UP', ('USER SETTING',), 'AREA SETTING', 0x116),
        ('SET UP', ('CONNECTION SETTING', 'NETWORK SETTING'), 'WIRELESS IP ADDRESS SETTING', 0x1bb),
        ('IMAGE QUALITY SETTING', (), 'EDIT/SAVE CUSTOM SETTING', 0x0c9))

MULTI_EXPOSURE, EXPOSURE_MODE = 0x4e7, 0x5ba     # UI_SETP_MULTI_EXPO, UI_SETP_MULTI_EXPO_SETTING


def _to_row(camera, tab, groups, row):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, tab))
    for group in groups:
        nav.enter_group(camera, group)
    shown = [label for label in nav.row_labels(camera) if label.endswith(row)]
    assert len(shown) == 1, (row, nav.row_labels(camera))
    nav.goto_row(camera, shown[0])


def _stock_setting(camera):
    """The setting of stock's open menu table (header: u16 index, u8 kind, u8 flags, u16 property), or None."""
    table = camera.u32(camera.catalog.data['observation']['menu_node'])
    return struct.unpack('<H', camera.read(table + 4, 2))[0] if table else None


def _handed_over(camera):
    return not nav.page_open(camera) and not nav.local_int(camera, 'handoff_active')


def _leave(camera):
    for _ in range(6):
        if not camera.menu_open():
            break
        camera.press('back', until=False, description='BACK')
    camera.wait_until(lambda: not camera.menu_open(), "stock's menu to close")
    assert camera.focal_health().error == 0, camera.focal_health()


@walkthrough("Open stock's own lists from the Focal menu on the X-T4", role='test')
def stock_lists(camera, guide):
    for tab, groups, row, setting in ROWS:
        _to_row(camera, tab, groups, row)
        with guide.step(f"MENU/OK on {row}: stock's list"):
            camera.press('menu_ok', until=lambda: _handed_over(camera) and camera.menu_open()
                         and _stock_setting(camera) == setting, description=f"stock's {row}")
        _leave(camera)


def _open_multi_exposure(camera):
    _to_row(camera, 'SHOOTING SETTING', (), 'MULTI EXPOSURE')
    camera.press('menu_ok', until=lambda: _handed_over(camera) and camera.menu_open()
                 and _stock_setting(camera) == MULTI_EXPOSURE, description="stock's MULTI EXPOSURE")


def _multi_exposure_row(camera):
    _to_row(camera, 'SHOOTING SETTING', (), 'MULTI EXPOSURE')
    return nav.focused(camera)[1]


@walkthrough('MULTI EXPOSURE shows its exposure mode in the Focal menu on the X-T4', role='test')
def multi_exposure_mode(camera, guide):
    assert _multi_exposure_row(camera) == 'OFF', nav.focused(camera)
    nav.close_page(camera)
    _open_multi_exposure(camera)
    camera.press('up', until=False, description='ON')
    camera.press('menu_ok', until=lambda: _stock_setting(camera) == EXPOSURE_MODE, description='the exposure modes')
    camera.press('down', until=False, description='AVERAGE')
    camera.press('menu_ok', until=lambda: _stock_setting(camera) != EXPOSURE_MODE, description='AVERAGE')
    _leave(camera)
    shown = _multi_exposure_row(camera)
    with guide.step('MULTI EXPOSURE at ON: its row shows AVERAGE'):
        assert shown == 'AVERAGE', shown
    nav.close_page(camera)
    _open_multi_exposure(camera)
    camera.press('down', until=False, description='OFF')
    camera.press('menu_ok', until=False, description='OFF')
    _leave(camera)
    shown = _multi_exposure_row(camera)
    with guide.step('MULTI EXPOSURE at OFF: its row shows OFF'):
        assert shown == 'OFF', shown
    nav.close_page(camera)
    assert camera.focal_health().error == 0
