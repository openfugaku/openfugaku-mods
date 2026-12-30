"""Bounded CPU-store observation on the shared native runtime.

Each event describes the actual store span, with its raw old/new integer
values. Host/DMA transfers remain separate native receipt sources. Inspection
never advances the guest. Remove every watch before taking a keyframe.
"""
from . import events


class _Watcher:
    def __init__(self, board):
        self.board, self.watches = board, []
        if not hasattr(board,'_run_observers'):
            raise ValueError('Memory events require a shared runtime board run boundary')
        self.active = self.polling = False

    def restart(self):
        self.poll()
        native = self.board.native
        if self.active:
            native.memory_watch_end()
            self.active = False
        if self.watches:
            native.memory_watch_begin([(w.address,w.address+w.size) for w in self.watches],limit=1_000_000)
            self.active = True
            if self.poll not in self.board._run_observers:self.board._run_observers.append(self.poll)
        elif self.poll in self.board._run_observers:
            self.board._run_observers.remove(self.poll)

    def poll(self):
        if not self.active or self.polling:
            return
        self.polling = True
        try:
            receipt = self.board.native.memory_watch_state()
            if receipt['violation']:
                raise RuntimeError(receipt['violation'])
            # Polls run at stopped boundaries. Start the next bounded epoch
            # before delivering events, so nested runs remain observed too.
            native = self.board.native
            native.memory_watch_end()
            if self.watches:
                native.memory_watch_begin([(w.address, w.address + w.size) for w in self.watches],
                                          limit=1_000_000)
            else:
                self.active = False
            rows = receipt['records']
            for row in rows:
                if row['source'] != 'cpu-write':
                    continue
                if row['value'] is None or row['before'] is None:
                    raise RuntimeError('CPU-store observation lacks complete scalar bytes')
                address,size = row['physical'],row['size']
                old = int.from_bytes(bytes(row['before']),'little')
                new = int.from_bytes(row['value'].to_bytes(size,row['byte_order']),'little')
                if old == new:
                    continue
                for watch in self.watches:
                    if watch.address < address+size and address < watch.address+watch.size:
                        events.emit(self.board,'mem.write',address=address,size=size,label=watch.name,
                            old=old,new=new,pc=row['pc'],core=row['core'],
                            instructions=row['instructions'],ticks=row['tick'])
        finally:
            self.polling = False


class Watch:
    def __init__(self, watcher, address, size, name):
        self.watcher,self.address,self.size,self.name = watcher,address,size,name

    def remove(self):
        watcher = self.watcher
        if self in watcher.watches:
            watcher.poll()
            watcher.watches.remove(self)
            watcher.restart()


def watch(board, address, size, name=None):
    """Emit actual CPU stores that change bytes overlapping this RAM range."""
    if type(address) is not int or type(size) is not int or address < 0 or size <= 0 or address+size > len(board.ram):
        raise ValueError('Watch must lie in RAM')
    watcher = getattr(board,'testbed_watcher',None)
    if watcher is None:
        watcher = board.testbed_watcher = _Watcher(board)
    watcher.poll()
    handle = Watch(watcher,address,size,name)
    watcher.watches.append(handle)
    watcher.restart()
    events.bus_for(board)
    return handle
