"""X-S10 3.11: the release's Bug report flow (tools/walkthroughs/release-heroes.json): BUG REPORT SHORTCUT turned OFF,
where the DRIVE button is stock's own key, then ON, where holding it opens a report. The guide carries the shared
flow's name (../../walkthroughs/hero.py)."""
from fujimod.walkthroughs import walkthrough

from tools.walkthroughs.heroes import scenario

from . import report


@walkthrough('A bug report on the X-S10', role='test', feature='bug_reports')
def bug_report(camera, guide):
    report.shortcut_row(camera, guide)
    button, back = report.keys(camera)
    with scenario(guide, 'enabled-shortcut-opens-report'):
        with guide.step('Hold the DRIVE button: the bug report shows'):
            report.hold_opens_report(camera, button)
        with guide.step('Press DISP/BACK to close the bug report'):
            report.tap(camera, back)
            camera.wait_until(lambda: not report.visible(camera), 'the bug report to close', seconds=3)
