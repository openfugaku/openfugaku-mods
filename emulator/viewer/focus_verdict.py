"""Hold S1 until the stock autofocus publishes its verdict for this press (EXR II).

The verdict is stock's own: `observation.focus_result` locates the shared S1
record (valid flag, completion class, focus target) and the UI's AF warning and
result words, `observation.lens.af_result` the commit that writes the record
(tools/bringup/locators/focus_verdict.py). The record and the UI words keep the
previous press's values, so only a commit entered during this press counts. The
commit's argument says what it publishes: read at its entry, before it stores,
the record alone could still show the previous verdict.

A phase-detect hand-off first commits an interim fallback class; the contrast
scan's end commits the final one. Everything here observes: execution is
advanced only by waiting with S1 held.
"""
from contextlib import contextmanager

from fujimod.emulator import registers

from tools.walkthroughs.stock.native import read
from .shutter import TICKS_PER_SECOND
from .probe_table import ProbeTable

# The lens reached its target 0.12 s after the final commit on the X70
# emulator, and the UI words rest at a good result until the UI has the
# verdict: keep S1 held this long, then read the verdict again.
SETTLE_SECONDS = 0.25
# Stock code runs from RAM through its cached and uncached mappings.
ALIASES = 0, 0x40000000


@contextmanager
def _entries_observed(camera, entry, callback):
    """Call `callback(cpu)` at each entry of a stock routine."""
    observers = camera.__dict__.setdefault('_observation_probes', ProbeTable())
    points = [entry + alias for alias in ALIASES]

    def refresh():
        for core in (0, 1):
            camera.board.native.instruction_points(core, sorted(camera._probes))

    for point in points:
        camera._probes.setdefault(point, [])
        observers.setdefault(point, []).append(callback)
    try:
        refresh()
        yield
    finally:
        for point in points:
            observers[point].remove(callback)
            if not observers[point]:
                del observers[point]
                if not camera._probes[point]:
                    del camera._probes[point]
        refresh()


def hold_until_focused(camera):
    """Press S1, hold it until this press's verdict is in focus, release it, and
    report the verdict. Raises AssertionError when the timeout ends the hold first."""
    observation = camera.catalog.data['observation']
    focus, af = observation['focus_result'], observation['lens']['af_result']
    packet = af['packet']
    commits = []

    def committed(cpu):
        result = cpu.reg_read(registers.R0)
        valid, kind = (int.from_bytes(cpu.mem_read(result + packet[name], 4), 'little')
                       for name in ('valid', 'completion_class'))
        commits.append(dict(seconds=camera._seconds(), valid=valid, completion_class=kind))

    def state():
        return dict(valid=read(camera, focus['valid']), completion_class=read(camera, focus),
                    ui_warning=read(camera, focus['ui']['warning']), ui_result=read(camera, focus['ui']['result']))

    def focused():
        # Read every word first: the wait resumes on stores to what this read.
        now = state()
        return bool(commits and commits[-1]['valid'] == now['valid'] == 1
                    and commits[-1]['completion_class'] == now['completion_class']
                    and now['completion_class'] in focus['focused']
                    and now['ui_warning'] == 0 and now['ui_result'] == 1)

    def hold(seconds, predicate, description):
        until = camera.board.virtual_ticks + round(seconds * TICKS_PER_SECOND)
        camera.wait_until(lambda: predicate() or camera.board.virtual_ticks >= until, description,
                          seconds=seconds + 1, until_tick=until)

    stage = camera._shutter_stages()
    with _entries_observed(camera, af['evaluation_entry'], committed):
        try:
            stage('half_press')
            # The probe was armed before the contact closed; a commit from
            # before the recorded press is not this press's.
            pressed = camera.guide.report['inputs'][camera.input_index]['seconds']
            commits[:] = [commit for commit in commits if commit['seconds'] >= pressed]
            hold(af['timeout_seconds'], focused, 'stock autofocus verdict')
            if acquired := focused():
                hold(SETTLE_SECONDS, lambda: False, 'lens settled with S1 held')
                acquired = focused()
            verdict = dict(focused=acquired, **state(), target=int.from_bytes(
                camera.board.read_memory(focus['target']['address'], focus['target']['width'], 0),
                'little', signed=focus['target']['signed']), commits=commits, input_index=camera.input_index)
        finally:
            stage('released')
    camera.guide.report.setdefault('focus_result', []).append(verdict)
    if not acquired:
        last = commits[-1] if commits else None
        raise AssertionError('Stock AF did not acquire focus: ' + (
            f'last commit valid={last["valid"]} class={last["completion_class"]}, record valid={verdict["valid"]} '
            f'class={verdict["completion_class"]}, UI warning={verdict["ui_warning"]} result={verdict["ui_result"]}'
            if last else 'no result was committed during the press'))
    return verdict
