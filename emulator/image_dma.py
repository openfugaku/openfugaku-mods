"""Shared image DMA completion: sealed rows, virtual time, data before IRQ.

Firmware descriptors, function addresses and capture policy do not belong here.
Actions are plain checkpointable values. Only a due completion mutates guest
memory; reading a deadline or validating an action is observational.
"""
from .hardware import UnsupportedDevice

MAX_BYTES = 64 * 1024 * 1024


def irq_route(board, line, *, cpu=None, drained=False):
    """Latch the route programmed by the guest, without a firmware vector list."""
    if type(line) is not int or not 0 <= line < 128:
        raise UnsupportedDevice('Image DMA IRQ line is outside the controller')
    banks = board.interrupts.banks
    owners = [i for i, bank in enumerate(banks) if bank.enabled & (1 << line)]
    if len(owners) != 1 or cpu is not None and owners != [cpu]:
        raise UnsupportedDevice('Image DMA requires one programmed IRQ owner')
    owner = owners[0]
    bank = banks[owner]
    vector = bank.config.get(0x400 + 4 * line)
    priority = bank.config.get(0x800 + 4 * line)
    trigger = bank.config.get(0x180 + 4 * (line // 16), 0) >> (2 * (line % 16)) & 3
    if (type(vector) is not int or not 0 < vector < 2**32 or vector & 3
            or type(priority) is not int or not 0 <= priority < 32
            or getattr(bank, 'source_config', 0) & (1 << line)):
        raise UnsupportedDevice('Image DMA IRQ vector/priority/source is invalid')
    if drained and any(getattr(b, 'pending', 0) & (1 << line)
            or getattr(b, 'active', None) == line or getattr(b, 'injected', None) == line
            or any(item.get('line') == line for item in getattr(b, 'active_stack', ()))
            for b in banks):
        raise UnsupportedDevice('Image DMA IRQ is not drained')
    return dict(cpu=owner, line=line, vector=vector, priority=priority, trigger=trigger)


def _physical(address, count):
    if type(address) is not int or not 0 < address < 0x60000000:
        raise UnsupportedDevice('Image DMA row address is outside DRAM')
    physical = address - 0x40000000 if address >= 0x40000000 else address
    if not 0 < count <= MAX_BYTES or physical + count > 0x20000000:
        raise UnsupportedDevice('Image DMA row span escapes bounded DRAM')
    return physical


def _validate_rows(action):
    if not 0 <= action['started_tick'] < action['due_tick'] < 2**64:
        raise UnsupportedDevice('Image DMA retained transfer changed')
    total = 0
    spans = []
    for address, data in action['rows']:
        if type(data) is not bytes:
            raise UnsupportedDevice('Image DMA requires immutable row bytes')
        start = _physical(address, len(data))
        total += len(data)
        if total > MAX_BYTES:
            raise UnsupportedDevice('Image DMA output exceeds its bounded transfer')
        spans.append((start, start + len(data)))
    spans.sort()
    if not spans or any(a[1] > b[0] for a, b in zip(spans, spans[1:])):
        raise UnsupportedDevice('Image DMA rows are empty or physically overlap')


def prepare(board, *, rows, line, cpu=None, delay):
    now = board.virtual_ticks
    if (type(now) is not int or type(delay) is not int
            or not 0 <= now < 2**64 or not 0 < delay < 2**64 - now):
        raise UnsupportedDevice('Image DMA completion clock overflows')
    action = dict(started_tick=now, due_tick=now + delay,
        route=irq_route(board, line, cpu=cpu, drained=True), rows=tuple(rows),
        completed_tick=None)
    _validate_rows(action)
    return action


def validate(board, action, *, route=True):
    _validate_rows(action)
    if route:
        try:
            current = irq_route(board, action['route']['line'], drained=True)
        except UnsupportedDevice as error:
            raise UnsupportedDevice('Image DMA IRQ owner changed during DMA') from error
        if current != action['route']:
            raise UnsupportedDevice('Image DMA IRQ owner changed during DMA')


def complete(board, action, publish):
    """Write every row, publish device status, then assert the physical IRQ.

    The owner validates its source/driver lifetime before calling. ``publish``
    runs immediately, is never retained and must only publish device state.
    """
    if action['completed_tick'] is not None or board.virtual_ticks < action['due_tick']:
        return False
    validate(board, action)
    for address, data in action['rows']:
        board.write_memory(address, data, cpu_id=action['route']['cpu'])
    publish()
    action['completed_tick'] = board.virtual_ticks
    board.queue_irq(action['route']['cpu'], action['route']['line'])
    return True
