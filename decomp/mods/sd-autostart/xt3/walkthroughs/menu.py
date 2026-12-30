"""X-T3 5.11: SET UP > FUJIMOD SET-UP > BOOT SETUP in the X100VI look (BOOT SETUP is a row of the shared FUJIMOD
SET-UP page; the STOCK look's FUJIMOD SET-UP holds MENU STYLE alone). AUTOMATIC installs the SD autostart patch,
MANUAL removes it. Each change shows one notice, INSTALLING or REMOVING AUTOSTART over DO NOT TURN OFF THE CAMERA,
that the page clears by itself once the flash work is done. MENU STYLE > STOCK then returns to the STOCK look."""
from fujimod.walkthroughs import walkthrough

from decomp.mods.focalized_ui.xt3.walkthroughs.x100vi_menu import (STOCK, X100VI, _observed, _open_picker, _press,
                                                                   _settled, _text, _tree_up)
from decomp.mods.focalized_ui.xt3.walkthroughs.x100vi_setup import BOOT_LIMIT, _focus
from emulator.viewer.xt3_511 import focal_nav as nav
from tools.focalized_ui.observation import DIALOG_NONE, DIALOG_NOTICE

SET_UP = 5
CHOICES = ('MANUAL', 'AUTOMATIC')   # xt3_fujimod_setup.c xt3_boot_choices
PATCHED, UNINSTALLED = 2, 3         # SdAutostart_after
MESSAGES = {'AUTOMATIC': 'INSTALLING AUTOSTART', 'MANUAL': 'REMOVING AUTOSTART'}


def _move(camera, want):
    while _observed(camera).option_index != want:
        before = _observed(camera).option_index
        _press(camera, 'down' if want > before else 'up',
               lambda before=before: _observed(camera).option_index != before, 'the option')


def _choose(camera, guide, target):
    """Apply `target` on BOOT SETUP and watch its notice come and go."""
    runs = nav.mod_int(camera, 'SdAutostart_runs')
    _focus(camera, 'BOOT SETUP')
    picker = _open_picker(camera, 'BOOT SETUP')
    assert picker.option_count == len(CHOICES), picker.option_count
    _move(camera, CHOICES.index(target))
    seen = []

    def notice():
        # The change can finish soon after: keep the notice from the read that saw it.
        observed = _observed(camera)
        if observed.modal_dialog == DIALOG_NOTICE:
            seen.append((_text(observed.modal_title), _text(observed.modal_text)))
        return bool(seen)
    with guide.step(f'Choose BOOT SETUP > {target}', 'The message stays until the camera is done.'):
        camera.press('menu_ok', until=notice, description=f'the {target} notice')
        title, lines = seen[0]
        assert title == 'BOOT SETUP' and MESSAGES[target] in lines and 'DO NOT TURN OFF THE CAMERA' in lines, (
            title, lines)
        camera.wait_until(lambda: _observed(camera).modal_dialog == DIALOG_NONE,
                          f'the {target} notice to clear by itself', instruction_limit=BOOT_LIMIT)
        _settled(camera, f'BOOT SETUP {target}')
    done = PATCHED if target == 'AUTOMATIC' else UNINSTALLED
    camera.wait_until(lambda: nav.mod_int(camera, 'SdAutostart_after') == done
                      and nav.mod_int(camera, 'SdAutostart_runs') == runs + 1
                      and nav.mod_int(camera, 'SdAutostart_phase') == 0, f'the {target} work',
                      instruction_limit=BOOT_LIMIT)
    assert nav.mod_int(camera, 'SdAutostart_result') == 0 and nav.mod_int(camera, 'SdAutostart_busy') == 0
    assert nav.mod_int(camera, 'SdAutostart_installedState') == (1 if target == 'AUTOMATIC' else 0)


@walkthrough('Install and remove SD autostart from BOOT SETUP on the X-T3', role='test')
def boot_setup(camera, guide):
    assert nav.local_int(camera, 'xt3_style') == STOCK
    # STOCK look: SET UP > FUJIMOD SET-UP > MENU STYLE > X100VI opens the X100VI look's FUJIMOD SET-UP.
    nav.open_page(camera)
    nav.rail_to(camera, SET_UP)
    nav.enter_group(camera, 'FUJIMOD SET-UP')
    nav.open_picker(camera, 'MENU STYLE')
    nav.move_choice(camera, X100VI)
    camera.press('menu_ok', until=lambda: _tree_up(camera), description='the X100VI menu')
    _settled(camera, 'the X100VI menu')

    # The installed state is read 5 s after power-on (-1 before).
    camera.wait_until(lambda: nav.mod_int(camera, 'SdAutostart_installedState') >= 0, 'the installed state',
                      instruction_limit=BOOT_LIMIT)
    original = CHOICES[nav.mod_int(camera, 'SdAutostart_installedState')]
    other = CHOICES[1 - CHOICES.index(original)]
    _choose(camera, guide, other)
    _choose(camera, guide, original)

    # MENU STYLE > STOCK, on this page, returns to the STOCK look.
    _focus(camera, 'MENU STYLE')
    _open_picker(camera, 'MENU STYLE')
    _move(camera, STOCK)
    camera.press('menu_ok', until=lambda: nav.local_int(camera, 'xt3_style') == STOCK,
                 description='MENU STYLE STOCK')
    camera.wait_until(lambda: nav.local_int(camera, 'xt3_tree') == 0 and nav.page_open(camera), 'the STOCK menu')
    _settled(camera, 'the STOCK menu')
    nav.close_page(camera)
    assert camera.focal_health().error == 0
