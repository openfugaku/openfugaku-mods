"""Physical shutter sequence shared by native walkthroughs and rehearsals."""
from contextlib import nullcontext
from .capture_start import CaptureStart, capture_start_timeout_scope

TICKS_PER_SECOND = 12_000_000


def physical_shutter(board, stage, word, wait_until, capture, *, hold_seconds=None, hold_until=None, after_half=None, input_observer=None, completed_capture=None, capture_diagnostic=None):
    """Drive the shutter's stages and observe a fresh stock capture action.

    ``stage(name)`` selects ``'half_press'``, ``'full_press'`` or
    ``'released'`` and returns once stock scanner debounce has accepted it.
    ``capture`` is the body's located frame-object layout (``CaptureStart``).
    ``hold_until`` keeps S2 held until it returns true, as a burst that must
    reach a frame count at the body's own rate.
    """
    if hold_seconds is not None and (not isinstance(hold_seconds, (int, float)) or not 0 < hold_seconds <= 15):
        raise ValueError('Shutter hold_seconds must be positive and at most 15')
    stage('half_press')
    released = False
    try:
        if after_half is not None:
            after_half()
        capture_started = CaptureStart(word, capture, diagnostic=capture_diagnostic)
        full_press_tick = board.virtual_ticks
        with input_observer(capture_started) if input_observer else nullcontext():
            applied = stage('full_press')
            if type(applied) is int:
                full_press_tick = applied
            def acquired():
                return capture_started() or (completed_capture() if completed_capture else None)
            with capture_start_timeout_scope(capture_started):
                if hold_seconds is None:
                    started = wait_until(acquired, 'stock capture start or completed acquisition', seconds=15)
                else:
                    release_tick = full_press_tick + round(hold_seconds*TICKS_PER_SECOND)
                    started = None
                    def started_or_due():
                        nonlocal started
                        started = acquired()
                        return started or board.virtual_ticks >= release_tick
                    wait_until(started_or_due, 'stock capture start or declared shutter release',
                        seconds=hold_seconds+1, until_tick=release_tick)
                    wait_until(lambda: board.virtual_ticks >= release_tick,
                        'declared full shutter hold', seconds=hold_seconds+1, until_tick=release_tick)
                    stage('released')
                    released = True
                    if not started:
                        started = wait_until(acquired, 'stock capture start or completed acquisition', seconds=15)
        if hold_until is not None:
            wait_until(hold_until, 'burst frames under full shutter hold', seconds=15)
    finally:
        if not released:
            stage('released')
    return started


def contact_stages(controls, wait_until, identifier='shutter_button'):
    """``stage`` for ``physical_shutter`` over host contacts and scanner checks."""
    def stage(name):
        if name == 'released':
            controls.release(identifier)
            wait_until(lambda: controls.scanner_observed(identifier, None), 'S1 release')
        else:
            level = name.removesuffix('_press')
            controls.press(identifier, stage=level)
            wait_until(lambda: controls.scanner_observed(identifier, level),
                       {'half': 'S1 debounce', 'full': 'S2 debounce'}[level])
    return stage
