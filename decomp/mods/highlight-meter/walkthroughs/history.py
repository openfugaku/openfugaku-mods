"""HIGHLIGHT meters live view from stock's own zone history.

Stock averages its 16x16 zones over the history rows its cursor and count name.
The mod keeps the unclipped zones of the same rows, so in a scene without
clipped zones its averaged grid equals stock's, on every body."""
import struct

from fujimod.walkthroughs import walkthrough

from .live_preview import edge_scene, metering_addresses
from .photometry import LABELS, choose, ready
from emulator.viewer.probe_table import ProbeTable

JOB_LUMA = 0x48  # s54u_scene_job.luma
REPORT_PRIMARY = 0x18  # s54u_scene_report.primary
JOB_FLAGS = {3: 0x100}  # x70_metering.h
REPORTS = 16


def reports(camera, locals_):
    """One row per AE report, read as stock's report adjustment starts."""
    from fujimod.emulator import registers
    rows = []

    def read(address, form):
        return struct.unpack(form, bytes(camera.board.read_memory(address, struct.calcsize(form), 0)))

    def adjust(cpu):
        job, report = cpu.reg_read(registers.R0), cpu.reg_read(registers.R2)
        _, captured, _, result = read(camera.symbols['highlight_meter_observation'], '<3Ii')
        rows.append(dict(mode=read(locals_['live_mode'], '<I')[0], captured=captured, result=result,
                         published=read(report + REPORT_PRIMARY, '<h')[0],
                         stock=read(read(job + JOB_LUMA, '<I')[0], '<256h'),
                         grid=read(locals_['live_grid'], '<256h')))
    probes = camera.__dict__.setdefault('_observation_probes', ProbeTable())
    address = camera.symbols['s54u_adjust_scene_report'] & ~0x40000000
    # Reports arrive between inputs, where only observation probes run.
    for alias in (0, 0x40000000):
        camera._probes.setdefault(address + alias, [])
        probes.setdefault(address + alias, []).append(adjust)
    for core in (0, 1):
        camera.board.native.instruction_points(core, sorted(camera._probes))
    return rows


@walkthrough('HIGHLIGHT meters every live view report', start_from=ready, role='test', feature='highlight_metering')
def live_history(camera, guide):
    locals_ = metering_addresses(camera)
    # No clipped zone, and bright enough to stay visible in HIGHLIGHT.
    edge_scene(camera, None)
    rows = reports(camera, locals_)
    for value in (0, 3):
        choose(camera, guide, value)
        # The rows of the modes before have left stock's averaging window.
        del rows[:]
        camera.wait_until(lambda: len(rows) >= 2 * REPORTS, f'{LABELS[value]} AE reports', seconds=15)
        seen = rows[-REPORTS:]
        guide.report.setdefault('metering_history', {})[LABELS[value]] = [
            {key: row[key] for key in ('mode', 'captured', 'result', 'published')} for row in seen]
        if value not in JOB_FLAGS:
            with guide.step(f'{LABELS[value]} keeps the stock meter'):
                assert not any(row['mode'] or row['captured'] for row in seen), seen[-1]
            continue
        with guide.step(f'{LABELS[value]} meters every report from the averaged zones'):
            for row in seen:
                assert row['mode'] == JOB_FLAGS[value] and row['captured'] == 1, (row['mode'], row['captured'])
                assert row['grid'] == row['stock'], max(abs(a - b) for a, b in zip(row['grid'], row['stock']))
                assert row['published'] == row['result'], (row['published'], row['result'])
