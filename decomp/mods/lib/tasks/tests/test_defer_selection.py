"""The EXR II priority defer is linked exactly where still passes run at the record dispatcher's priority.

Still passes run on X70 1.10 before resize (lib/still-passes `exr2/capture`, FM_StillApplyBeforeResize) on the
capture worker, which shares main_ui's priority, so without the defer main_ui's channel-1 message pool runs out (-62).
A body without that capture path runs its passes at compression (`x70_still_begin`) on a worker already below
main_ui: the defer would only slow its passes, so it wires `tasks/exr2/fixed-priority`."""
from pathlib import Path

from decomp.tools import mod_library_dependencies

MODS = Path(__file__).resolve().parents[3]
DEFER = 'tasks/exr2/priority'


def _targets():
    names = {path.stem for path in (MODS / 'targets').glob('*.json')}
    names |= {path.stem for path in (MODS / 'targets').glob('*/device-*/*.json')}
    return sorted(names)


def _defers(target):
    wiring = mod_library_dependencies.wiring_for_target(MODS, target)
    return any(DEFER in deps for deps in wiring.libs.values())


def _early_capture(target):
    wiring = mod_library_dependencies.wiring_for_target(MODS, target)
    return 'still-passes/exr2/capture' in wiring.libs.get('still-passes', ())


def test_only_bodies_with_the_early_capture_path_defer():
    defers = {target for target in _targets() if _defers(target)}
    early = {target for target in _targets() if _early_capture(target)}
    assert 'x70-110' in early, 'X70 runs its still passes before resize'
    assert defers <= early, f'{sorted(defers - early)} link the priority defer but run their passes at compression'
    assert early <= defers, f'{sorted(early - defers)} run passes at main_ui priority without the defer'
