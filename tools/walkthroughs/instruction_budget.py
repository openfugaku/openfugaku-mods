"""A mod walkthrough's budget in guest instructions: the same stop on every host, loaded or not.

A body declares `execution.walkthrough_guest_instructions` in its walkthrough catalog. The guide
then stops once its camera's board has executed that many instructions since the guide started
(the boot or checkpoint restore before it is not counted). Host CPU time per guest instruction rose
about 25 to 50 percent on a loaded machine (X-E5 ASPECT RATIO, 2026-12-29: the same 37 G
instructions in 1,471 CPU s alone and more than 1,800 CPU s beside other work), so a CPU-second
limit failed guides that had not changed. The body's `walkthrough_cpu_seconds` stays as a backstop
for a host that hangs without running the guest.
"""

from .errors import WalkthroughTimeLimit

GUARDED = ('run', 'run_until')


def declared(execution):
    """The body's guest instruction budget from its catalog `execution` block, else None."""
    value = execution.get('walkthrough_guest_instructions')
    if value is None:
        return None
    if type(value) is not int or value <= 0:
        raise ValueError('execution.walkthrough_guest_instructions must be a positive instruction count')
    return value


def describe(instructions):
    return f'{instructions / 1e9:g} G'


class InstructionBudget:
    """Stop a board once it has run `limit` guest instructions since `arm`.

    The check runs before each board run call, so the stop comes at the first call at or past the
    budget: at most one run step late, and at the same instruction on every host. A board that already
    carries a guard (a stock walkthrough's guest-time budget) is left to that guard."""

    def __init__(self, limit):
        self.limit = limit
        self.board = None
        self.start = None
        self.stopped_at = None

    def arm(self, board):
        """Guard `board`; False for no board, one without an instruction counter, or one already guarded."""
        if (board is None or not isinstance(getattr(board, 'instructions', None), int)
                or any(name in vars(board) for name in GUARDED)):
            return False
        self.board, self.start = board, board.instructions
        for name in GUARDED:
            method = getattr(board, name, None)
            if method is not None:
                setattr(board, name, self._guarded(method))
        return True

    def used(self):
        return None if self.board is None else self.board.instructions - self.start

    def _guarded(self, method):
        def run(*args, **kwargs):
            used = self.used()
            # The stop happens once; cleanup after it runs under the host-CPU backstop only.
            if self.stopped_at is None and used >= self.limit:
                self.stopped_at = used
                raise WalkthroughTimeLimit(
                    f'Exceeded the {describe(self.limit)}-guest-instruction walkthrough budget '
                    f'(walkthrough.json execution.walkthrough_guest_instructions) at {used:,} instructions. '
                    'Dear agent, a guide that runs this long is a bug or a performance problem: '
                    'fix it now. Do not ignore this problem.')
            return method(*args, **kwargs)
        return run

    def disarm(self):
        if self.board is not None:
            for name in GUARDED:
                vars(self.board).pop(name, None)

    def record(self):
        return dict(limit=self.limit, used=self.used(), stopped_at=self.stopped_at)
