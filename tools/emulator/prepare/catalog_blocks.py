"""Direct views of processor blocks and body block overrides.

The catalog records each processor fact once, on a block: its window, its
interrupt outputs, its per-core views and its device model. A body changes a
block only through ``block_overrides``. Consumers read those records here
instead of projecting the retired peripheral and register-map dictionaries.
"""
from __future__ import annotations

from collections.abc import Mapping
from dataclasses import dataclass


@dataclass(frozen=True)
class Block:
    """One processor block with the device its selected body leaves in place."""

    raw: dict
    device: dict | None

    @property
    def id(self) -> str:
        return self.raw['id']

    @property
    def base(self) -> int:
        return self.raw['base']

    @property
    def size(self) -> int:
        return self.raw['size']

    @property
    def kind(self) -> str:
        return self.raw['kind']

    @property
    def views(self) -> list[dict]:
        return self.raw.get('views') or []

    @property
    def interrupts(self) -> list[dict]:
        return self.raw.get('interrupts') or []

    @property
    def registers(self) -> list[dict]:
        return self.raw.get('registers') or []

    def view(self, core: str) -> dict | None:
        """The address one core sees this block at, when it declares a view."""
        return next((row for row in self.views if row['core'] == core), None)

    def interrupt(self, output: str | None = None, *, index: int = 0) -> int | None:
        """The line of one named output, or the line at ``index``."""
        rows = [row for row in self.interrupts if output is None or row['output'] == output]
        if not 0 <= index < len(rows):
            return None
        return rows[index]['line']

    def lines(self) -> list[int]:
        return [row['line'] for row in self.interrupts]


def _overrides(overrides) -> dict[str, dict]:
    result = {}
    for item in overrides or ():
        if not isinstance(item, Mapping) or set(item) != {'block_id', 'device'}:
            raise ValueError('A block override names one block and its replacement device')
        result[item['block_id']] = item['device']
    return result


def blocks(soc, overrides=()) -> list[Block]:
    """Every processor block, with the body's replacement device where declared."""
    replacement = _overrides(overrides)
    known = {row['id'] for row in soc['blocks']}
    absent = sorted(set(replacement) - known)
    if absent:
        raise ValueError('Body override names an absent processor block: ' + ', '.join(absent))
    return [Block(row, replacement.get(row['id'], row.get('device')))
            for row in soc['blocks']]


def block(soc, block_id: str, overrides=()) -> Block:
    matches = [row for row in blocks(soc, overrides) if row.id == block_id]
    if len(matches) != 1:
        raise ValueError(f'Processor {soc.get("id")} must declare block {block_id} exactly once')
    return matches[0]


def with_device(soc, model: str, overrides=()) -> list[Block]:
    """Blocks whose selected device has the given model, in record order."""
    return [row for row in blocks(soc, overrides)
            if row.device is not None and row.device.get('model') == model]


def device(soc, model: str, overrides=()) -> Block | None:
    """The first block carrying a device model, when the processor declares one."""
    matches = with_device(soc, model, overrides)
    return matches[0] if matches else None


def interrupts(soc) -> list[dict]:
    """Every fixed interrupt route, read from the block that raises it."""
    return [dict(source_block=row.id, output_id=line['output'], core=line['core'], line=line['line'])
            for row in blocks(soc) for line in row.interrupts if 'core' in line]


def control_requests(soc, overrides=()) -> list[tuple[int, int]]:
    """Every control block's request word and the ticks its acknowledge takes."""
    return [(row.base + row.device['request_offset'], row.device['ack_ticks'])
            for row in blocks(soc, overrides)
            if row.device is not None
            and row.device.get('model') in ('control_request', 'control_group')]


def interrupt_output(soc, source_block: str, output_id: str) -> dict:
    """The single controller target of one block output."""
    matches = [line for row in blocks(soc) if row.id == source_block
               for line in row.interrupts if line['output'] == output_id]
    if len(matches) != 1:
        raise ValueError('Interrupt output must have exactly one declared target: '
                         + source_block + '/' + output_id)
    line = matches[0]
    if 'core' not in line:
        raise ValueError('Interrupt output has no fixed core: ' + source_block + '/' + output_id)
    return {'Core': dict(core=_core_index(soc, line['core']), line=line['line'])}


def _core_index(soc, core_id: str) -> int:
    return next(index for index, core in enumerate(soc['processors']) if core['id'] == core_id)


def mmio(soc, core: str = 'core0') -> list[dict]:
    """The windows one core sees, in ascending address order."""
    windows = []
    for row in blocks(soc):
        view = row.view(core)
        if view is None:
            continue
        windows.append(dict(address=view['address'], physical=row.base, size=row.size))
    return sorted(windows, key=lambda item: item['address'])


def image_sensor_read_gate(body_id: str, sensor_input: Mapping | None = None) -> dict | None:
    """The read gate {register, mask} of the body's image sensor, or None.

    FujiMod declares it on the body's ``image-sensor`` part (fujimod 7470e8bf6); an older
    ``sensor_input['read_gate']`` still wins when present."""
    if sensor_input is not None and sensor_input.get('read_gate') is not None:
        return dict(sensor_input['read_gate'])
    return image_sensor_gates(body_id)[0]


def image_sensor_gates(body_id: str) -> tuple[dict | None, dict | None]:
    """The (read gate, standby gate) of the body's ``image-sensor`` part, each {register, mask} or None."""
    from tools import catalog_records

    body = catalog_records.body(body_id)
    for part_id in body.get('parts', ()):
        part = catalog_records.part(part_id)
        if part is None:
            continue
        interface = part.get('model', {}).get('interface', {})
        if interface.get('kind') == 'image-sensor':
            return tuple(None if interface.get(k) is None else dict(interface[k])
                         for k in ('read_gate', 'standby_gate'))
    return None, None
