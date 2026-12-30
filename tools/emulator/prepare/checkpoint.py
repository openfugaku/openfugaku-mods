"""Reusable paused caller state, including the driver's Python bookkeeping."""
from copy import deepcopy


class HarnessCheckpoint:
    """An in-process checkpoint owned by one isolated FirmwareHarness.

    Native state includes all cores, RAM and devices. The driver also owns
    allocation receipts, payload overrides, hooks and diagnostics in Python.
    Keep immutable input/lookup objects and the board itself by identity.
    Hook functions are retained: their mutable state must live on the fixture
    being restored, or be installed by the test after restoration.
    """

    def __init__(self, harness):
        board = harness.board
        if board.executing_cpu is not None:
            raise ValueError('Checkpoint requires a paused caller')
        if board.failure is not None:
            raise ValueError('Cannot prepare a failed caller')
        self.harness = harness
        self.native = board.native.checkpoint()
        self.references = {name: harness.__dict__[name]
                           for name in ('board', '_symbols', '_memory')}
        # deepcopy of a bound method also copies its owner. Hooks must keep
        # calling the original fixture, whose attributes are restored by its
        # owner, while each restored breakpoint record remains independent.
        self.callbacks = tuple(value for record in harness._breakpoints.values()
                               for value in record.values() if callable(value))
        self.driver = self._copy_driver()
        self.board = deepcopy({name: getattr(board, name) for name in
            ('identity', 'selected_core', 'failure', 'event_log', 'transactions',
             'transaction_limit', 'executing_cpu')})

    def _copy_driver(self):
        return deepcopy({name: value for name, value in self.harness.__dict__.items()
                         if name not in self.references}, self._memo())

    def _memo(self):
        return {id(value): value for value in
                (*self.references.values(), self.harness, *self.callbacks)}

    def restore(self):
        harness = self.harness
        board = harness.board
        if board.executing_cpu is not None:
            raise ValueError('Restore requires a paused caller')
        board.native.restore_checkpoint(self.native)
        harness.__dict__.clear()
        harness.__dict__.update(self.references)
        harness.__dict__.update(deepcopy(self.driver, self._memo()))
        for name, value in deepcopy(self.board).items():
            setattr(board, name, value)
        return harness
