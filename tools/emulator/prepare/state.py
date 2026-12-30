"""Compare the complete modeled state owned by the shared Rust session."""


def runtime_state(board):
    if board._running or board._context is not None:
        raise RuntimeError('State comparison requires a paused runtime client')
    before = board.execution_boundary()
    # Rust includes memory, processors, devices (including transition adapters),
    # wires, controls, scene inputs and scheduler state. Client diagnostic logs
    # and observation caches have no modeled effects and survive a replay.
    payload = dict(format='shared-runtime-machine-v3', instructions=board.instructions,
                   virtual_ticks=board.virtual_ticks,
                   native=board.native.complete_state())
    if board.execution_boundary() != before:
        raise RuntimeError('State comparison changed the runtime execution boundary')
    return payload
