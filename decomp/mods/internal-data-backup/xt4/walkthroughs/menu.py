"""X-T4 2.12: I.Q. > FUJIMOD > BACK UP INTERNAL DATA in the Focal menu: BACK UP starts the backup and CANCEL stops it. The
row says how far it is.

The page, the rows and the job are the X-S10 3.11's (its guide: internal-data-backup/xs10/walkthroughs/menu.py). Only the
128 KiB block differs: here it is x70_malloc's (internal-data-backup/xpp/block_heap.c), from the mods' reservation in the
stock graphics pool, so there is no spare-memory lease to look at. A whole backup runs in the sd-autostart guide."""
from importlib import import_module

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt4_212 import focal_nav as nav

shared = import_module('decomp.mods.internal-data-backup.xs10.walkthroughs.menu')
ROW_TEXT = (138, 83, 800, 130)           # the first row's text on the 900x600 screen


@walkthrough('BACK UP INTERNAL DATA starts and CANCEL stops it on the X-T4', role='test')
def backup_and_cancel(camera, guide):
    before = shared._status(camera)
    assert before['state'] in (shared.IDLE, shared.DONE, shared.FAILED) and not before['poisoned'], before
    nav.open_page(camera)
    if nav.state(camera).tab:
        nav.rail_to(camera, 0)              # I.Q. is the first tab
    nav.enter_group(camera, 'FUJIMOD')
    nav.enter_group(camera, 'BACK UP INTERNAL DATA')
    shared._run(camera, guide, 'BACK UP', lambda s: s['state'] in shared.RUNNING, 'The backup starts')
    with guide.step('The row counts up without a key press'):
        first, drawn = shared._percent(camera), camera.pixels(ROW_TEXT)
        assert first is not None, nav.window(camera)
        camera.wait_until(lambda: (shared._percent(camera) or 0) > first and camera.pixels(ROW_TEXT) != drawn,
                          'the row to show a later percentage', seconds=60)
    shared._run(camera, guide, 'CANCEL', lambda s: s['state'] not in shared.RUNNING, 'CANCEL stops the backup')
    with guide.step('The backup ended as canceled'):
        status = shared._status(camera)
        assert status['state'] == shared.FAILED and status['error'] == shared.CANCELED, status
        assert not status['poisoned'], status
        camera.wait_until(lambda: nav.window(camera)[0][0] == 'The backup was canceled.',
                          'the row to say the backup was canceled', seconds=30)
    nav.leave_group(camera)
    nav.leave_group(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0
