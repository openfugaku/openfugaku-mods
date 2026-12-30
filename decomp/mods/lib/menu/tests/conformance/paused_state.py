"""One paused observation, batching only the board's plain DRAM reads."""


class PausedReads:
    def __init__(self, board, *, at_observer=False):
        if board._running and not at_observer:
            raise RuntimeError('Render state must be sampled on a paused board')
        self.board = board
        self.ram_size = len(getattr(board, 'ram', ()))
        self.pages = {}

    def __getattr__(self, name):
        return getattr(self.board, name)

    def read_memory(self, address, size, cpu_id=0):
        physical = address & 0x3fffffff if 0x40000000 <= address < 0x40000000+self.ram_size else address
        if size <= 0 or not 0 <= physical <= self.ram_size-size:
            return self.board.read_memory(address, size, cpu_id=cpu_id)
        page = address & ~4095
        if address+size > page+4096:
            return self.board.read_memory(address, size, cpu_id=cpu_id)
        key = cpu_id, page
        if key not in self.pages:
            count = min(4096, self.ram_size-(physical & ~4095))
            raw = bytes(self.board.read_memory(page, count, cpu_id=cpu_id))
            if len(raw) != count:
                raise ValueError('Truncated paused DRAM page')
            self.pages[key] = raw
        return self.pages[key][address-page:address-page+size]


def read_render_state(board, *, at_observer=False):
    from emulator.viewer.x70_110.render import read_render_state as read
    return read(PausedReads(board, at_observer=at_observer))


def settle_stride(label, animation, context_ok, mismatch, ready, sample_count):
    # Retain 50k close poses and two independently composed ready frames.
    # No intermediate unfinished scene can pass the unchanged predicate.
    if label == 'popup-close':
        return 50_000
    return 10_000+(sample_count % 7)*1_000 if ready and not animation and context_ok and not mismatch else 250_000


def row_direction(rows, target):
    """Shortest actual key route; stock skips status >=2 and may forbid wrap."""
    eligible = [index for index, status in enumerate(rows['statuses']) if status < 2]
    current = rows['cursor']
    if current not in eligible or target not in eligible:
        return 'up'
    here, there = eligible.index(current), eligible.index(target)
    if not rows['wrap']:
        return 'up' if there < here else 'down'
    upward = (here-there) % len(eligible)
    downward = (there-here) % len(eligible)
    return 'up' if upward <= downward else 'down'
