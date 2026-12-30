"""Stock IMAGE DISP. choices must reach REC's active input snapshot."""
from decomp.mods.lib.resources.stock_choice_inputs import display_levels
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs import stock_settings
from tools.walkthroughs.navigation import select_value
from .hero import _page_text, _published_snapshot, _setting_value, sectioned_menu

SCREEN_SETUP = ref(menu='ui_setup_menu_node', key=0x79)
IMAGE_DISP = ref(menu=0x58, key=0, via=SCREEN_SETUP)
EVF_BRIGHTNESS = ref(menu=0x58, key=5, via=SCREEN_SETUP)
# (option key, REC view mode, caption as stock names it) in the order the
# report took them: 0.5 SEC, then 1.5 SEC.
DISP_VALUES = ((2, 0x97, '0.5 SEC'), (3, 0x97, '1.5 SEC'),
               (0, 0x98, 'CONTINUOUS'), (5, 0x82, 'OFF'))



@sectioned_menu
@walkthrough('SCREEN SET-UP > IMAGE DISP. keeps the FUJIMOD menu on SCREEN SET-UP')
def screen_setup_values(camera, guide):
    """MENU/OK keeps the menu on SCREEN SET-UP with the new value shown."""
    camera.set_focus_mode('mf')
    with guide.step('Press MENU to open the FUJIMOD menu'):
        camera.press('menu', navigation=True, capture=False)
        camera.wait_until(lambda: camera.focalized_ui_menu.open(camera.board), 'FUJIMOD menu', seconds=10,
                          track_frames=False)
        # The report's trip starts on the shooting menu, then moves to SET-UP.
        assert _page_text(_published_snapshot(camera).title) == 'SHOOTING MENU'
    for key, mode, label in DISP_VALUES:
        with guide.step(t'Choose {IMAGE_DISP.path()}'):
            camera.select_menu_item(IMAGE_DISP)
        camera.open_menu_item(IMAGE_DISP)
        setting = camera.menu()['setting_id']
        with guide.step(f'Choose {label}'):
            select_value(camera, key)
        camera.press('menu')
        with guide.step(f'{label} kept on SCREEN SET-UP'):
            assert camera.focalized_ui_menu.open(camera.board), 'Focalized UI left the display'
            page = _published_snapshot(camera)
            assert not page.closed, 'the menu closed'
            assert not page.popup_open and not page.editor_open, (page.popup_open, page.editor_open)
            title, row, value = (_page_text(page.title), _page_text(page.focused_label),
                                 _page_text(page.focused_value))
            assert title == 'SCREEN SET-UP', ('open page', title)
            assert row == 'IMAGE DISP.', ('focused row', row)
            # The row truncates a long caption to its column; it always starts
            # with the chosen option's own caption.
            assert value and label.startswith(value), ('shown value', value, label)
            assert camera.menu()['selected_item']['current_value'] == key, 'chosen option'
            assert _setting_value(camera, setting) == key, 'saved value'
            assert stock_settings.value(camera, 'view_mode') == mode, 'REC mode'


@walkthrough('Apply every IMAGE DISP. choice')
def image_display(camera, guide):
    screen = ref(menu='ui_setup_menu_node', key=0x79)
    item = ref(menu=0x58, key=0, via=screen)
    for key, mode, label in ((0, 0x98, 'CONTINUOUS'),
                             (3, 0x97, '1.5 SEC'),
                             (2, 0x97, '0.5 SEC'),
                             (5, 0x82, 'OFF')):
        with guide.step(t'Choose {item.path()}'):
            camera.select_menu_item(item)
        camera.open_menu_item(item)
        setting = camera.menu()['setting_id']
        with guide.step(f'Choose {label}'):
            select_value(camera, key)
        camera.press('menu')
        assert camera.menu()['selected_item']['current_value'] == key
        camera.return_to_shooting()
        with guide.step(f'{label} applied'):
            assert stock_settings.value(camera, 'view_mode') == mode
            assert _setting_value(camera, setting) == key


@walkthrough('SCREEN SET-UP > EVF BRIGHTNESS opens the EVF adjustment screen')
def evf_brightness(camera, guide):
    """Exercise the direct slider or return from the stock EVF screen with BACK."""
    camera.set_focus_mode('mf')
    shooting_page = camera.render_probe()['current_page']
    camera.select_menu_item(IMAGE_DISP)
    if EVF_BRIGHTNESS.key not in [row['value'] for row in camera.menu()['raw_items']]:
        # A body without a viewfinder (X70) has no such row.
        with guide.step('SCREEN SET-UP lists no EVF BRIGHTNESS'):
            assert _page_text(_published_snapshot(camera).title) == 'SCREEN SET-UP'
        return
    if 'EVF_CONTROL' in display_levels(camera.catalog.firmware_id):
        from .live_sliders import _brightness_slider
        return _brightness_slider(camera, guide, EVF_BRIGHTNESS.key,
                                  'UI_SETP_EVF_BRIGHTNESS', 'UI_SETP_LCD_BRIGHTNESS', shooting_page)
    with guide.step('Choose EVF BRIGHTNESS in SCREEN SET-UP'):
        camera.select_menu_item(EVF_BRIGHTNESS)
        assert _page_text(_published_snapshot(camera).focused_label) == 'EVF BRIGHTNESS'
    camera.press('ok', navigation=True, capture=False)
    camera.wait_until(lambda: camera.word('session_error') != 0
                      or not camera.focalized_ui_display.owns_display(camera.board),
                      "stock's EVF BRIGHTNESS screen", seconds=15, track_frames=False)
    with guide.step("Stock shows its EVF BRIGHTNESS screen"):
        assert camera.word('session_error') == 0, hex(camera.word('session_error'))
        assert not camera.menu_is_open(), 'stock kept its menu list'
    camera.press('back', navigation=True, capture=False)
    camera.wait_until(lambda: camera.word('session_error') != 0
                      or camera.focalized_ui_display.owns_display(camera.board)
                      and camera.focalized_ui_menu.open(camera.board)
                      and camera.menu()['selected_item']['value'] == EVF_BRIGHTNESS.key,
                      'FUJIMOD SCREEN SET-UP after BACK', seconds=15, track_frames=False)
    with guide.step('BACK returns to FUJIMOD SCREEN SET-UP on EVF BRIGHTNESS'):
        assert camera.word('session_error') == 0, hex(camera.word('session_error'))
        snapshot = _published_snapshot(camera)
        assert _page_text(snapshot.title) == 'SCREEN SET-UP'
        assert _page_text(snapshot.focused_label) == 'EVF BRIGHTNESS'
