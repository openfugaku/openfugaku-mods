"""X-S10 3.11: I.Q. > FUJIMOD > BACK UP INTERNAL DATA in the Focal menu: BACK UP starts the backup and CANCEL
stops it. The row says how far it is.

lib/fujimod-page puts the FUJIMOD page on the I.Q. list, and BACK UP INTERNAL DATA is a page on it; the Focal page
lists both as groups, and BACK UP and CANCEL as the rows of the second. Both rows are commands: MENU/OK runs the
row's activate in place, with no picker. The guide reads the mod's job state (`FM_InternalBackup_status`,
internal-data-backup/xpp/backup.h). Once started, the job is listing or copying the 64 MiB serial NOR window in
128 KiB blocks to /BACKUP on the SD card; CANCEL ends it as canceled. A whole backup is not run here.

The 128 KiB block is a spare-memory lease (internal-data-backup/xpp/block_lease.c): stock malloc cannot spare it while
the menu is open (the job then ended at once with FM_BACKUP_MEMORY). The guide reads the allocator's own table
(`reserved`, lib/memory/xp4/spare_memory.c): the lease is there while the job runs, and not before or after it.

The first row's text is the job's (`FM_state`, internal-data-backup/xpp/menu.c). The page draws from its copy of the
rows and reads them again when the job says the text changed (`xpp_menu_labels_changed`, focalized-ui/xt3_root.c)."""
import re
import struct
from pathlib import Path

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xs10_311 import focal_nav as nav
from emulator.viewer.xt3_511.static_symbols import local_symbols

# enum FM_InternalBackupState and the canceled result (backup.h).
IDLE, LISTING, READING, WRITING, DONE, FAILED, STAGED = range(7)
RUNNING = (LISTING, READING, WRITING, STAGED)
CANCELED = -125
STATUS = struct.Struct('<IIIiI')      # state, blocks, crc32, error, poisoned
BLOCK_BYTES = 128 * 1024
ROW_TEXT = (110, 66, 640, 104)           # the first row's text on the 720x480 screen
LEASES = ('spare_memory.c', 'reserved')     # the allocator's table: start, end, cached


def _status(camera):
    state, blocks, _, error, poisoned = STATUS.unpack(
        camera.read(camera.mod_address('FM_InternalBackup_status'), STATUS.size))
    return dict(state=state, blocks=blocks, error=error, poisoned=poisoned)


def _blocks(camera):
    """The spare-memory leases of the block's size, as (start, end)."""
    table = local_symbols(Path(camera.inventory.build) / 'mods.elf', {LEASES})[LEASES]
    return [(start, end) for start, end, _ in struct.iter_unpack('<III', camera.read(*table))
            if end - start == BLOCK_BYTES]


def _percent(camera):
    """The percentage the first row shows, or None."""
    shown = re.fullmatch(r'BACKING UP (\d\d)%', nav.window(camera)[0][0])
    return int(shown[1]) if shown else None


def _run(camera, guide, label, done, description):
    with guide.step(f'Choose FUJIMOD > BACK UP INTERNAL DATA > {label}'):
        nav.goto_row(camera, label)
    with guide.step(description):
        camera.press('menu_ok', until=lambda: done(_status(camera)), description=description)


@walkthrough('BACK UP INTERNAL DATA starts and CANCEL stops it on the X-S10', role='test')
def backup_and_cancel(camera, guide):
    before = _status(camera)
    assert before['state'] in (IDLE, DONE, FAILED) and not before['poisoned'], before
    assert not _blocks(camera), _blocks(camera)
    nav.open_page(camera)
    if nav.state(camera).tab:
        nav.rail_to(camera, 0)              # I.Q. is the first tab
    nav.enter_group(camera, 'FUJIMOD')
    nav.enter_group(camera, 'BACK UP INTERNAL DATA')
    _run(camera, guide, 'BACK UP', lambda s: s['state'] in RUNNING, 'The backup starts')
    with guide.step('The running backup leases its block from spare memory'):
        leased, ranges = _blocks(camera), [int(value, 0) for value in camera.target['spare_memory_ranges']]
        assert len(leased) == 1 and _status(camera)['state'] in RUNNING, (leased, _status(camera))
        assert any(start <= leased[0][0] and leased[0][1] <= end for start, end in zip(ranges[::2], ranges[1::2]))
    with guide.step('The row counts up without a key press'):
        first, drawn = _percent(camera), camera.pixels(ROW_TEXT)
        assert first is not None, nav.window(camera)
        camera.wait_until(lambda: (_percent(camera) or 0) > first and camera.pixels(ROW_TEXT) != drawn,
                          'the row to show a later percentage', seconds=60)
    _run(camera, guide, 'CANCEL', lambda s: s['state'] not in RUNNING, 'CANCEL stops the backup')
    with guide.step('The backup ended as canceled'):
        camera.wait_until(lambda: _status(camera)['state'] == FAILED and not _blocks(camera),
                          'the job to end and give its block back', seconds=30)
        status = _status(camera)
        assert status['error'] == CANCELED and not status['poisoned'], status
        camera.wait_until(lambda: nav.window(camera)[0][0] == 'The backup was canceled.',
                          'the row to say the backup was canceled', seconds=30)
    nav.leave_group(camera)
    nav.leave_group(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0
