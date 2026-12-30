"""DFL startup regression with both native HIGH PERFORMANCE choices.

The walkthrough adapter supports retained-media cold boots. It has no
qualified high-performance sleep/wake recipe; these are cold boots, not a
claim of suspend/resume coverage. The native unit tests separately exercise
reconciliation after a stale stock profile write without another file load.
"""
from fujimod.walkthroughs import ref, walkthrough

from ._focal import (remember_zoom, FOCAL_LENGTH, applied, card_choice, choose, power_cycle,
                     saved, wait_saved)
from .shooting_menu import read_menu

# X70 1.10: SET-UP > POWER MANAGEMENT (root row 0x7a), submenu 0x59
# row 3, setting 0x160. Stock choice codes: 2 ON, 1 OFF.
HIGH_PERFORMANCE = ref(menu=0x59, key=3, via=ref(menu='ui_setup_menu_node', key=0x7a))
# Read the retained profile, not ui_input_settings.performance, which stock
# clears in REC. Profile image byte of UI_SETP_PERFORMANCE (0x160 -> byte 0xb2).
PROFILE_PERFORMANCE = 0xb2
# uicom_map_setting_code(0x160, command, 0, 1) maps menu codes through
# 0x00a71e64: ON (row 2) -> HIGH (2), OFF (row 1) -> OFF (0).
# ECO (1) is a different profile mode, not the OFF menu command.
PERFORMANCE_COMMAND = {True: 2, False: 1}
PERFORMANCE_PROFILE = {True: 2, False: 0}


def performance_state(camera):
    return camera.board.read_memory(
        camera.symbols['g_00c9bef0'] + PROFILE_PERFORMANCE, 1)[0]


def performance(camera, guide, on):
    camera.return_to_shooting()
    with guide.step(t'Choose {HIGH_PERFORMANCE.path()}'):
        camera.select_menu_item(HIGH_PERFORMANCE)
    camera.open_menu_item(HIGH_PERFORMANCE)
    with guide.step('Choose ON' if on else 'Choose OFF'):
        camera.until('up' if on else 'down',
                     lambda menu: menu['selected_item']['value'] == PERFORMANCE_COMMAND[on], 4)
    camera.press('menu')
    camera.return_to_shooting()
    assert performance_state(camera) == PERFORMANCE_PROFILE[on], performance_state(camera)


@remember_zoom
@walkthrough('Keep 35mm across repeated starts with HIGH PERFORMANCE on and off')
def high_performance(camera, guide):
    for on in (True, False):
        performance(camera, guide, on)
        # The initial 28mm default does not request a save. Move away first
        # so both the first boot and later iterations exercise real writes.
        choose(camera, guide, FOCAL_LENGTH, 2, '50mm')
        wait_saved(camera, 2)
        choose(camera, guide, FOCAL_LENGTH, 0, '28mm')
        wait_saved(camera, 0)
        choose(camera, guide, FOCAL_LENGTH, 1, '35mm')
        wait_saved(camera, 1)
        for restart in range(2):
            power_cycle(camera, guide, 1)
            # Check before opening the menu, which itself runs reconciliation.
            with guide.step(f'View 35mm after restart {restart + 1} with HIGH PERFORMANCE '
                            + ('ON' if on else 'OFF')):
                assert performance_state(camera) == PERFORMANCE_PROFILE[on], performance_state(camera)
                assert applied(camera, 1)
                assert saved(camera) == 1
                assert card_choice(camera) == '35mm'
            read_menu(camera, guide, 1, 'Read DIGITAL FOCAL LENGTH showing 35mm')
