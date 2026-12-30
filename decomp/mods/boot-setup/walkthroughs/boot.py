"""The stock-drawn FUJIMOD boot setup on cameras using the boot-setup mod."""
from fujimod.walkthroughs import ref, walkthrough

from emulator.testbed.guest_calls import guest_call
from emulator.viewer.dialog_memory import owned_confirmation
from tools.walkthroughs.applicability import needs_linked

BOOT_SETUP = ref(menu='boot_setup_row')
AUTOMATIC = ref(menu='boot_setup_automatic')


def _shown_value(camera, name):
    """Read the value resource the stock renderer uses for this visible row."""
    item = camera.inventory.items[camera.symbols[name]]
    menu = camera.menu()
    assert menu['owner'] == 'stock' and camera.menu_active()
    assert camera._nodes()[item['parent_item']] == menu['pointer']
    row = next(row for row in menu['raw_items'] if row['value'] == item['key'])
    assert row['index'] in menu['visible_indices']
    label = camera.menu_row(row['index'])['label']
    resource = guest_call(camera.board, camera.symbols['x70_menu_cards_value_resource'],
                          menu['menu_id'], camera.setting_id(item), row['value'], 0) & 0xffffffff
    assert resource, (label, menu['menu_id'])
    pointer = guest_call(camera.board, camera.symbols['x70_resource_caption'], resource, 1) & 0xffffffff
    assert pointer
    value = camera.board.read_memory(pointer, 64).split(b'\0', 1)[0].decode('utf-8')
    return label, value


@needs_linked('boot_setup_row')
@walkthrough('Install automatic boot from the FUJIMOD page')
def boot_setup(camera, guide):
    state = guest_call(camera.board, camera.symbols['FM_Setup_state']) & 0xffffffff
    assert state
    backup = state + camera.inventory.constant('fm_setup_state_backup_offset')
    boot = state + camera.inventory.constant('fm_setup_state_boot_offset')
    with guide.step(t'Choose {BOOT_SETUP.path()}'):
        camera.select_menu_item(BOOT_SETUP)
        camera.wait_until(lambda: camera.word(boot) == 0, 'BOOT SETUP is MANUAL',
                          seconds=20, track_frames=False)
        label, before = _shown_value(camera, 'boot_setup_row')
        assert (label, before) == ('BOOT SETUP', 'MANUAL'), (label, before)
    camera.open_menu_item(BOOT_SETUP)
    with guide.step(t'Choose {AUTOMATIC}'):
        camera.select_menu_item(AUTOMATIC)
    camera.press('ok', capture=False)
    with guide.step('Confirm AUTOMATIC'):
        selected = camera.wait_until(lambda: (choice + 1) if
                                     (choice := owned_confirmation(camera)) is not None else None,
                                     'BOOT SETUP confirmation')
        if selected == 2:
            camera.press('down', capture=False)
        camera.wait_until(lambda: owned_confirmation(camera) == 0, 'OK selected')
    camera.press('ok', capture=False)
    with guide.step('AUTOMATIC is current'):
        camera.wait_until(lambda: camera.word(backup) == 2 and camera.word(boot) == 1,
                          'bootloader backup and install', seconds=120, track_frames=False)
        assert _shown_value(camera, 'boot_setup_automatic') == ('AUTOMATIC', 'CURRENT')
        installed = guest_call(camera.board, camera.symbols['FM_NandBootloader_installed'],
                               timeout_instructions=60_000_000) & 0xffffffff
        assert installed == 1
    with guide.step('FUJIMOD shows AUTOMATIC'):
        camera.press('back', capture=False)
        label, after = _shown_value(camera, 'boot_setup_row')
        assert (label, after) == ('BOOT SETUP', 'AUTOMATIC'), (label, after)
    guide.report['boot_setup'] = dict(before=dict(page='FUJIMOD', setting=label, value=before),
                                     after=dict(page='FUJIMOD', setting=label, value=after),
                                     flash_installed=True)
