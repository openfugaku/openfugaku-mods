"""X-S10 3.11: BOOT SETUP > AUTOMATIC on the release's own SD card, the release's smoke guide of this mod
(tools/walkthroughs/release-smoke.json).

`menu/boot_setup` waits for the whole backup, installs and removes the patch, which takes too long for a smoke run. This
guide takes the SD card out as soon as the backup shows a percentage: the SD card has passed the installer's check, and
no byte of the flash changes without a finished backup."""
from importlib import import_module

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xs10_311 import focal_nav as nav
from tools.emulator.prepare.xp4_rom_start import is_flash_loader_card

full = import_module('decomp.mods.sd-autostart.xs10.walkthroughs.menu')
INSTRUCTIONS = full.shared.INSTRUCTIONS


@walkthrough('BOOT SETUP on the X-S10: an SD card taken out during the backup changes nothing', role='test')
def interrupted_backup(camera, guide):
    assert is_flash_loader_card(camera.card.card), 'the release SD card is a flash-loader card'
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, full.shared.SET_UP))
    nav.enter_group(camera, 'FUJIMOD SET-UP')
    nav.goto_row(camera, 'BOOT SETUP')
    flash = bytes(camera.board.nor_medium())
    watch = full._Backup(camera, flash)
    full._automatic(camera)
    with camera.probing(watch):
        with guide.step('Choose BOOT SETUP > AUTOMATIC', 'The camera checks the SD card, then backs up internal storage.'):
            full._apply(camera)
            camera.wait_until(lambda: watch.percents and watch.percents[-1] >= 1, 'the backup to show 1%',
                              instruction_limit=2 * INSTRUCTIONS)
        with guide.step('Take the SD card out during the backup',
                        'The camera says that the backup did not finish and that nothing was changed.'):
            camera.board.set_gpio_input(*full.CARD_CONTACT, True)
            camera.wait_until(lambda: watch.lines[-1] == full.NO_BACKUP, 'the refusal',
                              instruction_limit=6 * INSTRUCTIONS)
        with guide.step('Wait a few seconds', 'The page comes back by itself and BOOT SETUP reads MANUAL.'):
            full._page_back(camera, 'MANUAL')
    assert watch.running and not watch.ended, 'the backup was to run and not to finish'
    assert not watch.changed_early and bytes(camera.board.nor_medium()) == flash, 'the flash changed without a backup'
    values = {name: nav.mod_int(camera, 'SdAutostart_' + name) for name in ('result', 'before', 'after', 'busy')}
    assert values == dict(result=full.ERROR_BACKUP, before=full.STOCK, after=full.STOCK, busy=0), values
    camera.board.set_gpio_input(*full.CARD_CONTACT, False)
    nav.leave_group(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0
