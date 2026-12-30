"""Walkthrough progress reporting around the shared passive wait primitive."""
from contextlib import contextmanager
from contextvars import ContextVar

from fujimod.emulator.waits import WaitStops, wait_until as native_wait_until


_continuation_stop_scope: ContextVar[tuple[object, str] | None] = ContextVar(
    'walkthrough_continuation_stop_scope', default=None)


@contextmanager
def profile_continuation_stops_for(camera, *, description):
    """Profile stops for one wait description on one camera during this scope."""
    if not isinstance(description, str) or not description:
        raise ValueError('A nonempty wait description is required')
    token = _continuation_stop_scope.set((camera, description))
    try:
        yield
    finally:
        _continuation_stop_scope.reset(token)


def wait_until(camera, predicate, description, *, instruction_limit=1 << 63,
               deadline=None, until_tick=None, track_frames=True,
               max_run_instructions=None, ignored_devices=(), sample_recording=True):
    def observe_frames():
        # Cold first-start input has no recording/frame barrier yet. Track
        # display dependencies only while a guide can consume that evidence.
        if getattr(camera, 'guide', None) is not None:
            from tools.walkthroughs.display import observe_memory_frames
            observe_memory_frames(camera)
    def progress():
        camera.check(dict(failure=camera.board.failure,
                          execution_error=camera.session.execution_error))
        if getattr(camera, '_scene_requested', False):
            camera._start_scene_if_ready()
        if sample_recording:
            camera._sample_recording()
    def observed():
        # Keep display-wait witnesses alive during debounce and library waits.
        # Their native reads join the predicate's dependency set. A frame
        # predicate that owns these observations selects track_frames=False.
        if track_frames:
            observe_frames()
        return predicate()
    scope = _continuation_stop_scope.get()
    profile_stops = scope is not None and scope[0] is camera and scope[1] == description
    return native_wait_until(camera.board, observed, description,
        instruction_limit=instruction_limit, deadline=deadline, until_tick=until_tick,
        max_run_instructions=max_run_instructions, ignored_devices=ignored_devices,
        after_run=progress, stops=WaitStops() if profile_stops else None,
        profile_stops=profile_stops)


def wait_focalized_ui_started(camera):
    """Wait until Focalized UI's session has registered after power-on, before
    a step presses MENU/OK or the movie button. Returns at once on a build
    without Focalized UI."""
    if 'Focalized_startup' in camera.symbols:
        camera.wait_until(lambda: not camera.word('Focalized_startup'),
                          'Focalized UI started', seconds=20, track_frames=False)
