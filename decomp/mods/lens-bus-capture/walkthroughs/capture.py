"""One AF-S half press with the lens bus capture installed, after the aperture half press the stock
lens walkthrough makes first: the FujiMod event log holds each focus drive request and the position
read after each drive completion, with the time, and its positioned drives are the ones the stock
walkthrough observes at the drive wrappers."""
import struct

from fujimod.walkthroughs import walkthrough
from decomp.mods.lib.log.decode import Build

HEADER = 16                     # struct FM_LogState: lock, next_sequence, count, capacity
RECORD = struct.Struct('<10I')  # struct FM_LogRecord
CLOCK_HZ = 3_000_000            # X70_TIMER_CLOCK_HZ: the records' invocation field


def _signed(value):
    return value - 0x10000 if value & 0x8000 else value


def _symbol(manifest, name):
    """A linked symbol's address: an aarch64 manifest lists {name, address} rows, an X-Processor 4 (Pro)
    manifest maps each name to its address."""
    symbols = manifest['symbols']
    if isinstance(symbols, dict):
        return int(symbols[name], 16)
    return next(int(row['address'], 16) for row in symbols if row['name'] == name)


def log_records(camera):
    """The event log's records in sequence order, read from guest RAM."""
    from tools.build_fujimod import target_arch
    manifest = camera.inventory.manifest
    # FM_Log_state is a pointer: 8 bytes on an aarch64 body, 4 on an ARM32 one.
    width = 8 if target_arch(manifest['target']) == 'aarch64' else 4
    pointer = int.from_bytes(bytes(camera.board.read_memory(_symbol(manifest, 'FM_Log_state'), width)), 'little')
    if not pointer:
        return []   # the ring is placed by its first record
    capacity, = struct.unpack_from('<I', bytes(camera.board.read_memory(pointer, HEADER)), 12)
    raw = bytes(camera.board.read_memory(pointer, HEADER + capacity * RECORD.size))
    rows = sorted((RECORD.unpack_from(raw, HEADER + index * RECORD.size) for index in range(capacity)),
                  key=lambda row: row[0])
    build = Build()
    try:
        return list(build.records(b''.join(RECORD.pack(*row) for row in rows if row[0])))
    finally:
        build.close()


def lens_bus(records):
    """The LensBus records as drives and position reads, times in ms from the first."""
    events = []
    for record in records:
        if record['event'] == 'LensBus_Drive':
            subject = int(record['owner'], 16)
            events.append(dict(kind='stop' if subject & 0xff else 'drive', positioned=bool(subject >> 8 & 0xff),
                               speed=record['argument0'] & 0xffff, target=_signed(record['argument0'] >> 16),
                               request_bytes=f"{record['argument1']:08x}", time=record['invocation']))
        elif record['event'] == 'LensBus_PositionRead':
            subject = int(record['owner'], 16)
            events.append(dict(kind='read', message=hex(subject & 0xffff), after_result=bool(subject >> 16),
                               status=record['argument0'], body=_signed(record['argument1'] & 0xffff),
                               reply=_signed(record['argument1'] >> 16), time=record['invocation']))
    if events:
        start = events[0]['time']
        for event in events:
            event['ms'] = round(((event.pop('time') - start) & 0xffffffff) * 1000 / CLOCK_HZ, 3)
    return events


def describe(event):
    """One line per record: time, then the drive or the read."""
    if event['kind'] == 'read':
        return (f"{event['ms']:9.3f} ms read {event['message']} status {event['status']:#x} "
                f"body {event['body']} reply {event['reply']}{'' if event['after_result'] else ' (no result)'}")
    kind = 'stop' if event['kind'] == 'stop' else 'positioned' if event['positioned'] else 'scan'
    return (f"{event['ms']:9.3f} ms {kind} target {event['target']} speed {event['speed']} "
            f"bytes {event['request_bytes']}")


@walkthrough('Capture the lens bus around one AF-S half press')
def capture(camera, guide):
    # As the stock lens walkthrough does: the aperture half press first, so the AF-S press
    # starts from a lens the body has already settled.
    with guide.step('Half-press the shutter button once'):
        camera.exercise_lens_aperture()
    lens = camera.observe_lens()
    before = len(lens_bus(log_records(camera)))
    with guide.step('Half-press the shutter button in AF-S'):
        stock = camera.exercise_lens_focus()
    events = lens_bus(log_records(camera))[before:]
    drives = [event for event in events if event['kind'] != 'read']
    guide.report['lens_bus'] = dict(events=events, stock=stock, lens=lens)
    summary = [f"start: body {lens['body_focus_position']} lens {lens['lens_focus_position']}",
               *map(describe, events),
               f"stock commanded {stock['commanded_positions']} observed {stock['observed_positions']} "
               f"sweeps {stock['sweeps']}"]
    with guide.step('View the captured lens bus', '\n'.join(summary)):
        pass
    assert drives, 'The capture logged no focus drive'
    assert any(event['kind'] == 'read' for event in events), 'The capture logged no position read'
    # The stock walkthrough keeps the drives commanded while the button is held. The ring keeps every drive, and
    # a body whose live view drives the lens on its own after the release (the X-S10 wobbles it around the AF
    # result) adds those after them.
    commanded = [drive['target'] for drive in drives if drive['positioned']]
    held = stock['commanded_positions']
    assert commanded[:len(held)] == held, (commanded, held)
