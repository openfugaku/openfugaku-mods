"""Bounded native-key settling against firmware RAM and OSD buffer bytes."""
from copy import deepcopy
from contextlib import contextmanager

from .frame_memory import FinishedFrame


class ConsumedPacket:
    """Observe an acknowledged primary sequence, including reused redraws.

    Stock operation 2 reuses the primary sequence. Resource completions
    (0x8000) and posted callbacks (overlay_dispatch_event_word action 0x3000,
    lib/menu's x70_menu_post) carry token zero. None is a new input counter;
    the successful RAM display wait establishes frame completion independently
    of this acknowledgment.
    """
    TOKENLESS_COMMANDS = (0x8000, 0x3000)
    def __init__(self):
        self.token = None

    def observe(self, probe):
        if self.token is None:
            self.token = probe['sender_token']
        return (0 <= (probe['consumer_token'] - self.token) % 256 < 128
            and (probe['consumer_token'] == probe['packet_token']
                 or probe['packet_token'] == 0
                 and probe['copied_command'] in self.TOKENLESS_COMMANDS))


class MemoryRenderSettle:
    def __init__(self, session, *, press, probe, memory, keys, aliases, max_settle, max_chunk):
        """``press(name)`` applies one menu key press and release."""
        self.session = session
        self.press = press
        self.probe, self.memory = probe, memory
        self.keys, self.aliases = keys, aliases
        self.max_settle, self.max_chunk = max_settle, max_chunk

    def key(self, options):
        allowed = {'key', 'max_settle_instructions', 'chunk_instructions'}
        if type(options) is not dict or set(options) - allowed:
            raise ValueError('Unknown settling key options')
        key = options.get('key')
        if type(key) is not str or self.aliases.get(key.lower(), key.lower()) not in self.keys:
            raise ValueError('Unknown menu key')
        budget = options.get('max_settle_instructions', self.max_settle)
        chunk = options.get('chunk_instructions', 1_000_000)
        bounds = ((budget, 0, self.max_settle), (chunk, 1, self.max_chunk))
        if any(type(value) is not int or not low <= value <= high for value, low, high in bounds):
            raise ValueError('Chunk or settle budget exceed their declared bounds')
        session = self.session
        if session.board.failure is not None or session.execution_error is not None:
            raise ValueError('Restore before menu input after a strict stop')
        before = self.probe()
        start = session.board.instructions
        state, after = session.state or {}, before
        runs, key_instructions, prior_instructions = 0, 0, 0
        packet = None
        frame, error = None, None
        status = 'budget-exhausted'
        from fujimod.emulator.waits import wait_until, WaitStops
        def prior_ready():
            nonlocal before
            before = self.probe()
            return self._stopped() or before['ui_idle']
        prior_stops = WaitStops()
        try:
            wait_until(session.board, prior_ready, 'prior OSD idle', instruction_limit=budget, stops=prior_stops,
                       max_run_instructions=chunk if 'chunk_instructions' in options else None)
        except TimeoutError:
            status = 'prior-render-pending'
        else:
            if self._stopped():
                status = 'strict-stop'
            else:
                prior_instructions = session.board.instructions - start
                packet = ConsumedPacket()
                key_start = session.board.instructions
                finished = FinishedFrame()
                with self._observe_input(finished):
                    state = self._action(self.press, key)
                key_instructions = session.board.instructions - key_start
                def frame_ready():
                    nonlocal after, frame, status, error
                    if self._stopped():
                        status = 'strict-stop'
                        return True
                    try:
                        after = self.probe()
                        if packet.observe(after):
                            frame = finished.observe(self.memory.observe(self.probe, previous_wait=finished.wait))
                        else:
                            finished.clear()
                        if frame is not None:
                            finished.accept(frame['context'])
                            status = 'finished-memory-frame'
                            return True
                    except (ValueError, RuntimeError) as diagnostic:
                        status = 'frame-memory-unavailable'
                        error = f'{type(diagnostic).__name__}: {diagnostic}'
                        return True
                    return False
                frame_stops = WaitStops()
                try:
                    wait_until(session.board, frame_ready, 'finished OSD memory frame',
                        instruction_limit=max(0, budget-prior_instructions), stops=frame_stops,
                        max_run_instructions=chunk if 'chunk_instructions' in options else None)
                except TimeoutError:
                    pass
                runs += frame_stops.continuations
        runs += prior_stops.continuations
        state = session.sample(pixels=False)
        if status == 'prior-render-pending':
            prior_instructions = session.board.instructions - start
        result = deepcopy(state)
        result.setdefault('navigation', {})['render_settle'] = dict(
            status=status, key=key, key_instructions=key_instructions,
            settle_instructions=session.board.instructions - start - key_instructions,
            prior_settle_instructions=prior_instructions,
            max_settle_instructions=budget, continuations=runs,
            before=before, after=after, primary_packet_token=None if packet is None else packet.token,
            diagnostic_error=error, frame_memory=None if frame is None else frame['frame_memory'],
            limits='Firmware queue idle, selected stock OSD buffer and identical RAM bytes across a successful stock display wait; no setting or coverage success is inferred.')
        session._last_render_settle = deepcopy(result['navigation']['render_settle'])
        session.state = result
        return result

    @contextmanager
    def _observe_input(self, finished):
        # A static picker can complete during key release. Observe that wait
        # while the input runs, then recheck its bytes after consumption.
        session = self.session
        previous = getattr(session, '_wait_observe', None)
        def observe():
            if previous is not None:
                previous()
            finished.observe(self.memory.observe(self.probe, previous_wait=finished.wait))
        advance = session._advance
        def observed(limit, **options):
            from fujimod.emulator.waits import wait_until
            end = session.board.instructions + limit
            deadline = options.get('pause_at_tick')
            def complete():
                observe()
                return (self._stopped() or session.board.instructions >= end
                        or deadline is not None and session.board.virtual_ticks >= deadline)
            wait_until(session.board, complete, 'input OSD observations', instruction_limit=limit, deadline=deadline)
        session._wait_observe = observe
        session._advance = observed
        try:
            yield
        finally:
            session._wait_observe = previous
            session._advance = advance

    def _stopped(self):
        return self.session.board.failure is not None or self.session.execution_error is not None

    def _action(self, action, options):
        before = self.session.board.instructions
        try:
            return action(options)
        except Exception as error:
            if (action == self.press and isinstance(error, ValueError)
                    and self.session.board.instructions == before and not self._stopped()):
                raise
            if self.session.execution_error is None:
                self.session.execution_error = dict(type=type(error).__name__, error=str(error))
            state = deepcopy(self.session.state or {})
            state['execution_error'] = deepcopy(self.session.execution_error)
            return state
