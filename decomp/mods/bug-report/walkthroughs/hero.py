"""BUG REPORT SHORTCUT card preview: the long press, then the report QR screen."""
from fujimod.walkthroughs import ref, walkthrough
from .report import (complete_report_captures, dismiss, long_press, shortcut, shortcut_name, wait,
                     saved_shortcut)
from tools.walkthroughs.framing.outcomes import select_choice
from tools.walkthroughs.applicability import needs
from tools.walkthroughs.heroes import scenario


# The X-T20 opens a report from its BUG REPORT row and links no shortcut.
@needs(ref(menu='bug_report_shortcut_item'))
@walkthrough('A bug report', role='hero', feature='bug_reports', hero=shortcut)
def bug_report(camera, guide):
    shortcut_rows = [item for item in camera.inventory.items.values()
                     if item['mod'] == 'bug-report' and item['label_text'] == 'BUG REPORT SHORTCUT']
    if len(shortcut_rows) != 1:
        raise RuntimeError('BUG REPORT SHORTCUT has no unique compiled menu record')
    shortcut_item = shortcut_rows[0]['name']
    for index, label in ((0, 'OFF'), (1, 'ON')):
        with guide.step(t'Choose {shortcut.path()}'):
            camera.select_menu_item(shortcut)
        camera.open_menu_item(shortcut)
        with guide.step('Choose ' + label):
            select_choice(camera, index)
        camera.press('menu')

        def verify_shortcut(camera, guide):
            camera.return_to_shooting()
            camera.wait_for_menu_session_cleanup()
            wait(camera, lambda: saved_shortcut(camera, bool(index)), 10)
            with guide.step('Saved BUG REPORT SHORTCUT ' + label):
                assert camera.word('report_enabled') == index
                assert saved_shortcut(camera, bool(index))
            if index == 0:
                assert camera.word('report_phase') == 0

        camera.verify_option(shortcut_item, index, verify_shortcut)
    with guide.step('Shooting view', hold=1.2):
        assert camera.word('report_enabled') == 1
    with scenario(guide, 'enabled-shortcut-opens-report'), complete_report_captures(camera):
        with guide.step(f'Hold the {shortcut_name(camera)}', hold=3.5, still=True):
            with guide.action():
                long_press(camera)
                wait(camera, lambda: camera.word('report_phase') in (4, 5), 30)
                assert camera.word('report_phase') == 4, hex(camera.word('report_error'))
                wait(camera, lambda: camera.word('report_visible') == 1, 30)
        with guide.step('Press DISP/BACK', hold=1.2):
            with guide.action():
                dismiss(camera)
