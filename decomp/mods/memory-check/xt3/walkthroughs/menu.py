"""X-T3 5.11: SET UP > DEVTOOLS > MEMORY CHECK in the Focal menu. The check runs through the keypad; its report
appears on the SD card, the data and bulk tails report no changed page, and a test pattern written into the control range
(the harness, not the mod) shows as changed pages in the next report."""
import re

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import focal_nav as nav

SET_UP = 5
REPORT = 'FUJIMOD/MEMCHECK.TXT'
INSTRUCTIONS = 1_500_000_000
PAGE = 4096
RANGES = ('DATA TAIL', 'BULK TAIL', 'CONTROL')
LINE = re.compile(r'(?P<name>[A-Z ]+) 0x(?P<start>[0-9a-f]{8})\.\.0x(?P<end>[0-9a-f]{8}) (?P<pages>\d+) PAGES (?P<changed>\d+) CHANGED')
PAGE_LINE = re.compile(r'0x(?P<address>[0-9a-f]{8}) (?P<kind>WAS ZERO, NOW NON-ZERO|CONTENT CHANGED)')


def _report(camera):
    """The report on the SD card as {range: (start, end, pages, changed, {address: kind})} plus the header lines."""
    text = camera.card_file(REPORT).decode('ascii')
    lines = text.splitlines()
    ranges, current = {}, None
    for line in lines:
        match = LINE.fullmatch(line)
        if match:
            current = match['name']
            ranges[current] = (int(match['start'], 16), int(match['end'], 16), int(match['pages']), int(match['changed']), {})
            continue
        match = PAGE_LINE.fullmatch(line)
        if match:
            ranges[current][4][int(match['address'], 16)] = match['kind']
    return lines, ranges


def _run_check(camera, guide, runs):
    """OK on MEMORY CHECK, then RUN; waits for the report to be written."""
    nav.open_picker(camera, 'MEMORY CHECK')
    assert nav.picker_choices(camera)[1:] == ['RUN']
    with guide.step('Choose MEMORY CHECK > RUN'):
        nav.apply_choice(camera, 1)
    try:
        camera.wait_until(lambda: nav.mod_int(camera, 'MemoryCheck_runs') == runs and
                          nav.mod_int(camera, 'MemoryCheck_reportStatus') in (2, 3), 'the report to be written',
                          instruction_limit=INSTRUCTIONS)
    except TimeoutError:
        job = camera.mod_address('MemoryCheck_reportJob')
        raise AssertionError(('no report', {name: nav.mod_int(camera, name) for name in (
            'MemoryCheck_bootScanned', 'MemoryCheck_runs', 'MemoryCheck_reportStatus', 'MemoryCheck_changed')},
            'job state/op/status/step/handle', [camera.u32(job + 4 * i) for i in range(5)], nav.state(camera).apply_count))
    job = camera.mod_address('MemoryCheck_reportJob')
    assert nav.mod_int(camera, 'MemoryCheck_reportStatus') == 2, (
        'report not written', 'job state/op/status', [camera.u32(job + 4 * i) for i in range(3)])


@walkthrough('Run MEMORY CHECK on the X-T3', role='test')
def memory_check(camera, guide):
    assert nav.mod_int(camera, 'MemoryCheck_bootScanned') == 1
    nav.open_page(camera)
    nav.rail_to(camera, SET_UP)
    nav.enter_group(camera, 'DEVTOOLS')
    nav.goto_row(camera, 'MEMORY CHECK')
    assert nav.focused(camera) == ('MEMORY CHECK', 'NOT RUN'), nav.focused(camera)

    _run_check(camera, guide, 1)
    assert nav.focused(camera) == ('MEMORY CHECK', 'OK'), nav.focused(camera)
    lines, ranges = _report(camera)
    assert lines[0] == 'MEMCHECK xt3-511', lines[0]
    assert re.fullmatch(r'BOOT SCAN \d+ MS', lines[1]) and re.fullmatch(r'CHECK \d+ MS', lines[2]), lines[:3]
    assert list(ranges) == list(RANGES), list(ranges)
    for name in ('DATA TAIL', 'BULK TAIL'):
        assert ranges[name][2] > 0 and ranges[name][3] == 0, (name, ranges[name])
    assert lines[-1] == 'TOTAL 0 PAGES CHANGED', lines[-1]
    assert nav.mod_int(camera, 'MemoryCheck_changed') == 0
    first_control = set(ranges['CONTROL'][4])
    first_check = int(lines[2].split()[1])

    # The harness writes a test pattern into a control page the first report did not list; stock's own pages stay
    # as they were once the check has run.
    start, end, pages, _, _ = ranges['CONTROL']
    page = next(start + index * PAGE for index in range(pages) if start + index * PAGE not in first_control)
    saved = camera.read(page, 16)
    pattern = bytes(range(0xa0, 0xb0))
    assert pattern != saved
    camera.board.write_memory(page, pattern)
    try:
        _run_check(camera, guide, 2)
    finally:
        camera.board.write_memory(page, saved)
    lines, ranges = _report(camera)
    assert ranges['CONTROL'][3] >= len(first_control) + 1 and page in ranges['CONTROL'][4], (hex(page), ranges['CONTROL'])
    assert nav.mod_int(camera, 'MemoryCheck_controlChanged') == ranges['CONTROL'][3]
    assert all(ranges[name][3] == 0 for name in RANGES[:2]) and lines[-1] == 'TOTAL 0 PAGES CHANGED', lines
    assert int(lines[2].split()[1]) > first_check, (lines[2], first_check)  # the report was written again, over the first
    assert nav.focused(camera) == ('MEMORY CHECK', 'OK'), nav.focused(camera)
    nav.leave_group(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0

