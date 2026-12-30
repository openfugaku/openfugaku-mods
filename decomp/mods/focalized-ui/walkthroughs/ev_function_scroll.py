"""Measure response frames while moving through the EV dial function list."""
from fujimod.walkthroughs import walkthrough
from decomp.mods.controls.walkthroughs._menu import function_path
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.menu_labels import open_row
from emulator.firmwares.x70_110.display_timing import DISPLAY_FRAME_TICKS
from tools.focalized_ui.frame_telemetry import FRAME_CLOCK_ERROR, HEADER, PHASES, RECORD, decode_record, delta
from .control_pages import _popup_open
from .hero import _press_focalized_ui, _published_snapshot


def _written(camera):
    return HEADER.unpack(camera.board.read_memory(camera.symbols['Focalized_frameTelemetry'], HEADER.size))[4]


def _records_after(camera, before):
    header = HEADER.unpack(camera.board.read_memory(camera.symbols['Focalized_frameTelemetry'], HEADER.size))
    capacity, written = header[1], header[4]
    records = []
    for sequence in range(max(before + 1, written - capacity + 1, 1), written + 1):
        address = camera.symbols['Focalized_frameRecords'] + (sequence - 1) % capacity * RECORD.size
        record = decode_record(camera.board.read_memory(address, RECORD.size))
        if record['sequence'] == sequence:
            records.append(record)
    return records


@needs_linked('Focalized_frameTelemetry')
@walkthrough('Measure EV dial function-list scroll frames', role='test')
def scroll(camera, guide):
    open_row(camera, *function_path(camera, 'bindings_row_exposure_compensation_dial'))
    camera.wait_until(lambda: _popup_open(camera), 'EV dial function list', seconds=15, track_frames=False)
    with guide.step('View the EV dial function list'):
        assert _published_snapshot(camera).popup_open
    # The list opens with a push of its page. Measure its scroll from the
    # resting list: one move takes the focus off the opening row first, so no
    # measured frame shares the output queue with the opening frames.
    camera.wait_until(lambda: not camera.word(camera.symbols['FM_FocalHost_animationRunning']),
                      'the list at rest', seconds=15, track_frames=False)
    focused = _published_snapshot(camera).popup_focused
    _press_focalized_ui(camera, 'down', 'EV dial function list first move',
                        predicate=lambda p: p.popup_focused != focused)
    results = []
    for step in range(8):
        before = _written(camera)
        before_input = camera.word(camera.symbols['Focalized_inputTelemetry'])
        focused = _published_snapshot(camera).popup_focused
        page = _press_focalized_ui(camera, 'down', 'EV dial function list scroll',
                                   predicate=lambda p: p.popup_focused != focused)
        assert page.popup_focused != focused
        found = {}
        def recorded():
            for record in _records_after(camera, before):
                valid = record['valid']
                input_advance = delta(before_input, record['input_sequence'])
                if (0 < input_advance < 0x80000000 and
                    all(valid & (1 << PHASES.index(phase))
                        for phase in ('input', 'export_done', 'present'))):
                    assert not record['flags'] & FRAME_CLOCK_ERROR, record
                    found['record'] = record
                    return True
            return False
        camera.wait_until(recorded, 'EV function scroll frame telemetry', seconds=15, track_frames=False)
        record = found['record']
        stamps = {phase: record['stamps'][PHASES.index(phase)] for phase in PHASES}
        stamped = {phase: bool(record['valid'] & (1 << PHASES.index(phase))) for phase in PHASES}

        def span(first, last):
            """Time between two stamps the frame recorded; nothing across a gap."""
            if not (stamped[first] and stamped[last]):
                return 0
            return delta(stamps[first], stamps[last])

        # The frame's own work: layout, then drawing from the start of its
        # build. A draw can start at a later output boundary, behind an
        # animation frame already in flight; that wait is not work. A scroll
        # can show a frame that lays out and builds nothing of its own, and
        # records neither stamp: that is no work either.
        work_ms = (span('input', 'layout_end') + span('build_start', 'export_done')) / 3000
        # A frame ready between boundaries is shown at the next one: its wait
        # stays within one measured output interval.
        output_wait_ms = delta(stamps['export_done'], stamps['present']) / 3000
        interval_ms = record['output_callback_interval'] / 3000
        phase_ms = {phase: round(delta(record['stamps'][0], record['stamps'][index]) / 3000, 3)
                    for index, phase in enumerate(PHASES) if record['valid'] & (1 << index)}
        print(f'EV function scroll {step + 1}: work={work_ms:.3f} ms, output_wait={output_wait_ms:.3f} ms '
              f'of {interval_ms:.3f} ms, '
              f'missed_vblanks={record["missed_vblanks"]}, '
              f'input_sequence={record["input_sequence"]}, flags={record["flags"]:#x}, '
              f'glyph_bytes={record["glyph_bytes"]}, texture_bytes={record["texture_bytes"]}, '
              f'draw_calls={record["draw_calls"]}, layer_passes={record["layer_passes"]}, '
              f'table_slots={record["table_slots"]}, held_frames={record["held_frames"]}, '
              f'phases={phase_ms}', flush=True)
        assert interval_ms, record
        results.append((work_ms, output_wait_ms, interval_ms))
    budget_ms = DISPLAY_FRAME_TICKS / 12000 * 0.75
    assert all(work <= budget_ms and wait <= interval for work, wait, interval in results), (budget_ms, results)
