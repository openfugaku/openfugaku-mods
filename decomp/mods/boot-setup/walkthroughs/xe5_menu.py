"""BOOT SETUP in the FUJIMOD menu on X-Processor 5: choosing AUTOMATIC only selects it, and CONFIRM BOOT SETUP asks for it."""
from fujimod.walkthroughs import walkthrough

from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.xe5_choices import CaptureChoices

MANUAL, AUTOMATIC = 0, 1


@needs_built('lib-menu-projection/xp5')
@walkthrough('BOOT SETUP in the FUJIMOD menu', role='test')
def xp5_boot_setup(camera, guide):
    menu = CaptureChoices(camera, guide)
    assert camera.word('boot_setup_confirmations') == 0
    menu.open('MOD SETTINGS')
    row = menu.first_row('boot-setup')
    menu.choose(row, 'BOOT SETUP', ('MANUAL', 'AUTOMATIC'), AUTOMATIC)
    # Selecting does not switch: nothing asked for the boot yet.
    assert camera.word('boot_setup_confirmations') == 0
    menu.choose(row + 1, 'CONFIRM BOOT SETUP', ('RUN',), 0)
    camera.wait_until(lambda: camera.word('boot_setup_confirmations') == 1, 'CONFIRM BOOT SETUP to ask for the boot')
    assert camera.word('boot_setup_requested') == AUTOMATIC
    camera.return_to_shooting()
