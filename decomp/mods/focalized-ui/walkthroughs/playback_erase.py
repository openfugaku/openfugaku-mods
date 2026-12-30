"""The delete button in playback opens stock's ERASE choices under FocalUI.

FocalUI has no ERASE screen of its own, so while it is closed it lets stock
open its playback ERASE table (root 0x3d, UI_SETP_PLAY_ERASE_MENU: FRAME,
SELECTED FRAMES, ALL FRAMES). DISP/BACK closes it with the photo kept."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_capability

PLAYBACK_ERASE = 0x3d  # UI_SETP_PLAY_ERASE_MENU's root table


def _erase_table(camera):
    from tools.walkthroughs.target import stock_menus, stock_setting_ids
    firmware = camera.catalog.firmware_id
    menus = stock_menus(firmware)
    pointer = menus.roots[PLAYBACK_ERASE]
    assert menus.nodes[pointer]['setting'] == stock_setting_ids(firmware)['UI_SETP_PLAY_ERASE_MENU']
    return pointer, len(menus.nodes[pointer]['rows'])


def _contact(camera, control, pressed):
    camera.set_input(control, 'pressed' if pressed else 'released', edge=pressed)


@needs_capability('key:DELETE')
@walkthrough("Press the delete button in playback for stock's ERASE choices",
             role='test', feature='focalized_ui')
def delete_button(camera, guide):
    from tools.bringup.applicability import controls, delete_control
    from .confirmations import _jpeg_paths
    delete = delete_control(controls(camera.catalog.data['body_id']))
    erase, rows = _erase_table(camera)
    camera.set_focus_mode('mf')
    with guide.step('Press the shutter to take a photo'):
        photo = camera.take_photo()
    with guide.step('Press playback to view the photo'):
        camera.enter_playback(photo)
    files = _jpeg_paths(camera)
    assert len(files) == 1, files
    with guide.step('Press the delete button'):
        with guide.action():
            _contact(camera, delete, True)
            camera.wait_until(lambda: camera.menu_is_open() and camera.menu()['pointer'] == erase,
                              "stock's ERASE choices", seconds=5, track_frames=False)
            _contact(camera, delete, False)
        camera.wait_until(lambda: camera.render_probe()['ui_idle'], 'ERASE choices idle',
                          seconds=5, track_frames=False)
        menu = camera.menu()
        assert menu['pointer'] == erase and menu['cursor'] == 0, menu
        assert len(menu['visible_indices']) == rows, menu
        assert camera.focalized_ui_menu.closed(camera.board)
    with guide.step('Press DISP/BACK to keep the photo'):
        with guide.action():
            _contact(camera, 'disp_back_button', True)
            camera.wait_until(lambda: not camera.menu_is_open() or camera.menu()['pointer'] != erase,
                              'ERASE choices closed', seconds=5, track_frames=False)
            _contact(camera, 'disp_back_button', False)
        camera.wait_until(lambda: camera.render_probe()['ui_mode'] == camera.catalog.modes['play']
                          and camera.render_probe()['ui_idle'], 'the playback display', seconds=5,
                          track_frames=False)
        assert camera.focalized_ui_menu.closed(camera.board)
        assert _jpeg_paths(camera) == files
    guide.report['erase_table'] = hex(erase)
