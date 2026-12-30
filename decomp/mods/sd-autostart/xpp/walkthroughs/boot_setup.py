"""X-Processor Pro: SET UP > FUJIMOD SET-UP > BOOT SETUP in Focalized UI.

AUTOMATIC checks FFBOOT.BIN against the SD card's FFAUTO.BIN, backs up the whole internal flash
to the SD card, then patches internal flash block 0 with the SD autostart stub (setup_xpp.c).
MANUAL restores the stock branch and leaves the stub. The guide checks block 0 in the emulated
NOR after each change, and that nothing was written before the backup finished."""
from tools.walkthroughs.card_json import card_json
import struct
import zlib

from fujimod.walkthroughs import ref, walkthrough

from decomp.mods.focalized_ui.walkthroughs import xpp_menu
from decomp.mods.focalized_ui.walkthroughs.hero import _page_title
from tools.emulator.prepare.card import CardFiles, files_for_restart
from tools.focalized_ui.drawn_text import drawn_texts
from toolchains import arm_gnu
from tools import firmware_registry as registry
from tools.sd_boot import xpp_audit_run, xpp_sd_autostart, xpp_sd_boot_v2_loader
from tools.walkthroughs.applicability import needs_linked

# FM_InternalBackup_status (internal-data-backup/xpp/backup.h): state, blocks, crc32, error,
# then the file name at +20. State 4 is done.
BACKUP_DONE = 4
INTERNAL_STORAGE_BYTES = 64 * 1024 * 1024   # FM_INTERNAL_STORAGE_BYTES of the X-T20 and X-T2
BLOCK0 = 0x20000
# The backup reads 512 blocks of 128 KiB and writes them to the SD card.
JOB_SECONDS = 600
# BOOT SETUP's questions (lib/fujimod-setup-page/body/SetupBoot.c), each opening on CANCEL.
AUTOMATIC_QUESTION, MANUAL_QUESTION = 'BACK UP, THEN INSTALL?', 'RESTORE STOCK BOOT?'


def _page(camera, description, predicate):
    return xpp_menu._page(camera, description, predicate)


def _move_to(camera, guide, label, key='down'):
    """Press `key` (DOWN or UP) until focus lands on `label` on the page on top."""
    page = camera.focalized_ui_menu.snapshot(camera.board)
    for _ in range(page.item_count + 1):
        if page.text(page.focused_label) == label:
            return page
        before = page.focused
        with guide.step(f'Press {key.upper()} toward {label}'):
            camera.press(key, navigation=True, capture=False)
            page = _page(camera, f'focus past row {before}', lambda p, before=before: p.focused != before)
    raise AssertionError(f'{label} is not a focusable row of {_page_title(page)}')


def _open_row(camera, guide, label, title):
    _move_to(camera, guide, label)
    with guide.step(f'Press MENU/OK to open {title}'):
        camera.press('ok', navigation=True, capture=False)
        return _page(camera, title, lambda p: _page_title(p) == title)


def _shown(camera, text):
    """A drawn text that is `text` or starts with it (BACKING UP shows its percentage)."""
    return any(drawn.startswith(text) for drawn in drawn_texts(camera.board, camera.symbols))


def _boot_summary(camera, value):
    """FUJIMOD SET-UP is on top and reads `value` beside BOOT SETUP."""
    page = camera.focalized_ui_menu.snapshot(camera.board)
    if page is None or _page_title(page) != 'FUJIMOD SET-UP':
        return False
    texts = drawn_texts(camera.board, camera.symbols)
    return 'BOOT SETUP' in texts and value in texts


def _ask(camera, guide, label, question, key='down'):
    _move_to(camera, guide, label, key)
    with guide.step(f'Press MENU/OK on {label}: {question}'):
        camera.press('ok', navigation=True, capture=False)
        camera.wait_until(lambda: _shown(camera, question), question, seconds=10)


def _accept(camera):
    """Move from CANCEL to OK, then press MENU/OK."""
    camera.press('up', navigation=True, capture=False)
    camera.press('ok', navigation=True, capture=False)


def _image_crcs(camera):
    """SdAutostart_image's whole-block CRC32s (sd_autostart.h): stock, patched, uninstalled."""
    words = struct.unpack('<4I', bytes(camera.board.read_memory(camera.symbols['SdAutostart_image'], 16, 0)))
    assert words[0] == BLOCK0, words
    return dict(stock=words[1], patched=words[2], uninstalled=words[3])


def _block0(camera, stock):
    """Block 0 as the emulated NOR holds it: the registered stock bytes under the flash overlay."""
    block = bytearray(stock)
    overlay = xpp_audit_run.flash_overlay(card_json(camera.board.native.device_states('xpp-flash')))
    for granule, data in overlay.items():
        data = bytes.fromhex(data)
        address = int(granule) * len(data)
        if address < BLOCK0:
            block[address:address + len(data)] = data
    return bytes(block)


def _block0_state(camera, stock, crcs):
    crc = zlib.crc32(_block0(camera, stock))
    return next((name for name, value in crcs.items() if value == crc), f'unrecognized {crc:08x}')


def _backup_status(camera):
    address = camera.symbols['FM_InternalBackup_status']
    status = struct.unpack('<5I', bytes(camera.board.read_memory(address, 20, 0)))
    name = bytes(camera.board.read_memory(address + 20, 13, 0)).split(b'\0')[0].decode('ascii')
    return status, name


def _prepare_sd_card(camera, guide):
    """The owner's SD boot v2 card for automatic boot: the v2 loader's ffsys.bin and ffboot.bin
    and the FFAUTO.BIN that names that ffboot.bin. The emulator still starts from the build's
    composed image; BOOT SETUP checks and backs up from the files on the SD card."""
    firmware = camera.inventory.manifest['target']
    with guide.fixture('An SD boot v2 card with the loader and FFAUTO.BIN'):
        startup, _ = xpp_sd_boot_v2_loader.build(firmware, toolchain=arm_gnu.bin_directory(registry.ROOT),
                                                 root=camera.output / 'sd-boot-v2-loader')
        startup = dict(startup)
        facts = xpp_sd_autostart.load_facts(firmware)
        startup[xpp_sd_autostart.MANIFEST_NAME] = xpp_sd_autostart.sd_card_manifest(startup['ffboot.bin'], facts)
        files, _ = files_for_restart(camera.board, startup.items())
        sd = next(node['model'] for node in camera._board_source[0].devices['nodes'] if node['name'] == 'sd')
        CardFiles.for_board(camera.board).format(sd['format'], files)
        camera.restart_with_sd_card(description='Cold start with the SD boot v2 loader and FFAUTO.BIN')
    return startup


@needs_linked('xpp_autostart_automatic', 'FM_XppFocal_root')
@walkthrough('Install and remove SD autostart from BOOT SETUP', role='test')
def boot_setup(camera, guide):
    stock = xpp_sd_autostart.stock_block(xpp_sd_autostart.load_facts(camera.inventory.manifest['target']))
    _prepare_sd_card(camera, guide)
    crcs = _image_crcs(camera)
    assert _block0_state(camera, stock, crcs) == 'stock'
    graph = camera.menu_graph
    setup = graph.nodes[graph.roots['roles']['setup']]
    with guide.step('Choose SET UP'):
        # The menu may open grouped or in stock's tabs: the route to SET UP's first row takes either.
        camera.select_menu_item(ref(menu=setup['node_index'], key=graph.table(setup['address'])['rows'][0]['value']))
    _open_row(camera, guide, 'FUJIMOD SET-UP', 'FUJIMOD SET-UP')
    camera.wait_until(lambda: _boot_summary(camera, 'MANUAL'), 'BOOT SETUP reads MANUAL', seconds=20)
    _open_row(camera, guide, 'CHANGE', 'CHANGE')
    assert _block0_state(camera, stock, crcs) == 'stock'

    _ask(camera, guide, 'AUTOMATIC', AUTOMATIC_QUESTION)
    with guide.step('Press MENU/OK on CANCEL: nothing is written'):
        camera.press('ok', navigation=True, capture=False)
        camera.wait_until(lambda: not _shown(camera, AUTOMATIC_QUESTION), 'the question gone', seconds=10)
    assert _backup_status(camera)[0][0] == 0 and _block0_state(camera, stock, crcs) == 'stock'

    seen, early = set(), []

    def installed():
        """Each sampled step: the status texts shown so far, and block 0 stock until the backup is done."""
        texts = drawn_texts(camera.board, camera.symbols)
        seen.update(text for text in texts if text.startswith(('Backing up: ', 'DO NOT TURN OFF')))
        status, _ = _backup_status(camera)
        state = _block0_state(camera, stock, crcs)
        if status[0] != BACKUP_DONE and state != 'stock':
            early.append((status, state))
        return state == 'patched' and not any(text.startswith('DO NOT TURN OFF') for text in texts)
    _ask(camera, guide, 'AUTOMATIC', AUTOMATIC_QUESTION)
    with guide.step('Choose OK: the camera backs up internal data, then installs the bootloader'):
        _accept(camera)
        camera.wait_until(installed, 'the backup, then the block 0 patch', seconds=JOB_SECONDS)
    assert not early, f'block 0 changed before the backup finished: {early[:2]}'
    assert any(text.startswith('Backing up: ') for text in seen), seen
    assert 'DO NOT TURN OFF THE CAMERA' in seen, seen
    status, name = _backup_status(camera)
    assert status[0] == BACKUP_DONE and status[1] == INTERNAL_STORAGE_BYTES // (128 * 1024) and status[3] == 0, status
    with guide.step(f'The SD card holds BACKUP/{name}, the whole internal flash before the patch'):
        backup = CardFiles.for_board(camera.board).read('/BACKUP/' + name)
        assert len(backup) == INTERNAL_STORAGE_BYTES and zlib.crc32(backup) == status[2]
        assert backup[:BLOCK0] == stock
    assert _block0_state(camera, stock, crcs) == 'patched'

    with guide.step('Press DISP/BACK: FUJIMOD SET-UP reads AUTOMATIC'):
        camera.press('back', navigation=True, capture=False)
        camera.wait_until(lambda: _boot_summary(camera, 'AUTOMATIC'), 'BOOT SETUP reads AUTOMATIC', seconds=20)
    _open_row(camera, guide, 'CHANGE', 'CHANGE')
    _ask(camera, guide, 'MANUAL', MANUAL_QUESTION, 'up')
    with guide.step('Choose OK: the stock branch is back'):
        _accept(camera)
        camera.wait_until(lambda: _block0_state(camera, stock, crcs) == 'uninstalled', 'the stock branch', seconds=60)
    guide.report['boot_setup'] = dict(backup=name, backup_crc32=f'{status[2]:08x}',
                                      block0=['stock', 'patched', 'uninstalled'])
    for title in ('FUJIMOD SET-UP', 'SET UP'):
        with guide.step(f'Press DISP/BACK to {title}'):
            camera.press('back', navigation=True, capture=False)
            _page(camera, title, lambda p, title=title: _page_title(p) == title)
    xpp_menu._close(camera, guide)


