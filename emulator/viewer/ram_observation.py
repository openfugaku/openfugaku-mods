"""Paused consumption of bounded native CPU-access receipts."""
class RamObservation:
    def __init__(self, board, ranges, consume, *, limit=1_000_000):
        self.board,self.ranges,self.consume,self.limit=board,tuple(ranges),consume,limit
        board.native.memory_watch_begin(list(self.ranges),limit=limit)
        board._run_observers.append(self.poll)
        self.active=True

    def poll(self):
        if not self.active:return
        native=self.board.native
        receipt=native.memory_watch_state()
        if receipt['violation']:raise RuntimeError(receipt['violation'])
        # This explicit run boundary is stopped; replacing the epoch leaves no
        # interval of unobserved guest execution and bounds retained diagnostics.
        native.memory_watch_end()
        native.memory_watch_begin(list(self.ranges),limit=self.limit)
        for row in receipt['records']:
            if row['source'] in ('cpu-read','cpu-write'):
                if row['value'] is None or row['before'] is None:
                    raise RuntimeError('RAM diagnostics require complete scalar CPU-access bytes')
                self.consume(row)

    def close(self):
        if self.active:
            self.poll();self.board.native.memory_watch_end()
            self.board._run_observers.remove(self.poll);self.active=False


def dispatch_observer(board, callback):
    """Observe the stock key-dispatch read with its actual caller registers."""
    if board.instruction_observer is not None:
        raise ValueError('Dispatch tracing requires unowned instruction points')
    targets=(0x9c9478,0x409c9478)
    def observe(cpu,core,pc):callback(cpu,core,pc)
    board.instruction_observer=observe
    for core in (0,1):board.native.instruction_points(core,list(targets))
