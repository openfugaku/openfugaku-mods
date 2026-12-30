"""Stock full-shutter acceptance observed from guest RAM."""

from contextlib import contextmanager
from contextvars import ContextVar

RAM_APERTURE = 0x20000000

_timeout_observer = ContextVar('capture_start_timeout_observer', default=None)


@contextmanager
def capture_start_timeout_scope(observer):
    """Expose one active shutter observer to a native wait's timeout receipt."""
    token = _timeout_observer.set(observer)
    try:
        yield
    finally:
        _timeout_observer.reset(token)


def timeout_diagnostic():
    """Return the active bounded diagnostic, if this wait is watching shutter."""
    observer = _timeout_observer.get()
    return None if observer is None else observer.timeout_diagnostic()


class CaptureStart:
    """Observe a new stock S2 action, without promoting it to photo success.

    The stock memory-message router records the S2 count/shade notification as
    an action bit of the current frame object. ``layout`` is the body's located
    frame pointer, identity/token field offsets, action bitset offset and the
    started action bit. Reused objects must clear the old marker.
    """
    def __init__(self, word, layout, diagnostic=None):
        self.word = word
        self.diagnostic = diagnostic
        self.observed = None
        self.layout = dict(layout)
        self.before = self.snapshot()
        self.cleared = not self.before['started']
        self.completed_cleared = not self.before.get('completed', False)

    def snapshot(self):
        layout, word = self.layout, self.word
        pointer = word(layout['frame_pointer'])
        if not pointer:
            return dict(pointer=0, identifier=0, token=0, started=False)
        physical = pointer & 0x3fffffff if pointer >> 30 == 1 else pointer
        end = max(layout['identifier'], layout['token'], layout['actions']) + 4
        if pointer & 3 or not 0 < physical or physical + end > RAM_APERTURE:
            raise ValueError('Capture frame object is outside aligned modeled RAM')
        started = layout['started']
        actions = word(pointer + layout['actions'] + (started >> 5) * 4)
        result = dict(pointer=pointer, identifier=word(pointer + layout['identifier']),
                      token=word(pointer + layout['token']), started=bool(actions >> (started & 31) & 1))
        if 'completed' in layout:
            bit = layout['completed']
            result['completed'] = bool(word(pointer + layout['actions'] + (bit >> 5)*4) >> (bit & 31) & 1)
        return result

    def __call__(self):
        if self.observed is not None:
            return self.observed
        current = self.snapshot()
        self.cleared |= not current['started']
        changed = any(current[key] != self.before[key] for key in ('pointer', 'identifier', 'token'))
        self.completed_cleared |= not current.get('completed', False)
        # Short bracket acquisitions can finish during scanner acceptance.
        # Their new stock S2 completion is also evidence that S2 began. A
        # retained completion from the preceding frame never qualifies.
        fresh_completion = current.get('completed', False) and (self.completed_cleared or changed)
        if current['started'] and (self.cleared or changed) or fresh_completion:
            self.observed = current
        return self.observed

    def timeout_diagnostic(self):
        """Capture only the frame identity/action fields used by this predicate."""
        try:
            final = self.snapshot()
        except Exception as exc:
            final = dict(snapshot_error=type(exc).__name__, message=str(exc)[:160])
        result = dict(before=dict(self.before), final=final, cleared=bool(self.cleared),
                      completion_layout_available='completed' in self.layout)
        if self.diagnostic is not None:
            result['dispatch_diagnostic'] = self.diagnostic.snapshot()
        return result
