"""Firmware views selected by identity; no controller or reply behavior is installed."""
from dataclasses import dataclass
import hashlib
import json
from pathlib import Path
import struct

from tools import firmware_registry as registry
from .profile import ProfileError, number


@dataclass(frozen=True)
class FirmwareView:
    firmware_id: str
    address: int
    data: bytes
    sampling: str

    def sample(self, memory_bus):
        """Sample mutable guest RAM at the declared transaction boundary.

        The immutable DAT bytes verify the initializer only. Runtime polarity
        need not equal those bytes; it must come from the guest bus view.
        """
        if self.sampling != 'transaction':
            raise ProfileError('Immutable view cannot sample mutable RAM')
        raw = bytes(memory_bus.read(self.address, len(self.data)))
        if len(raw) != len(self.data):
            raise ProfileError('Short firmware view read')
        return struct.unpack('<2I', raw)


@dataclass(frozen=True)
class EndpointDescriptor:
    index: int
    address: int
    polarity_selector: int
    channel: int


@dataclass(frozen=True)
class ControlBusParameters:
    descriptors: FirmwareView
    polarity_words: FirmwareView
    records: tuple

    def records_for_channel(self, channel):
        if type(channel) is not int or channel not in (0, 1):
            raise ProfileError('Unknown control-bus channel')
        return tuple(row for row in self.records if row.channel == channel)


def _view(entry, spec, sampling):
    address, size = number(spec['address']), number(spec['size'], positive=True)
    if address + size > 2**32 or spec.get('sampling') != sampling:
        raise ProfileError('Invalid firmware view extent/sampling')
    spans = [(base, data) for base, data in registry.regions(entry, unit='main')
             if base <= address and address + size <= base + len(data)]
    if len(spans) != 1:
        raise ProfileError('Firmware view must have one mapped owner')
    base, data = spans[0]
    raw = data[address-base:address-base+size]
    if hashlib.sha256(raw).hexdigest() != spec.get('sha256'):
        raise ProfileError('Firmware view bytes differ from their declared digest')
    return FirmwareView(entry['id'], address, raw, sampling)


def resolve_control_bus(firmware_id, *, view_id=None, spec=None):
    entry = registry.load(firmware_id)
    from tools.emulator.prepare.reference_profiles import resolve_view, projected_bytes, encoded
    if spec is None:
        try:
            reference = resolve_view(entry, view_id or 'control-bus-' + firmware_id, kind='control_bus_tables')
        except ValueError as error:
            raise ProfileError(f'No control-bus parameter data for {firmware_id}: {error}') from error
        raw = projected_bytes(reference)
        spec = json.loads(raw)
    else:
        raw = encoded(spec)
    if type(spec.get('schema')) is not int or spec['schema'] != 1 or spec.get('firmware_id') != firmware_id:
        raise ProfileError('Control-bus parameter identity/schema mismatch')
    if spec.get('source_sha256') != entry['source']['sha256']:
        raise ProfileError('Control-bus parameters differ from registry identity')
    source = registry.source_path(entry)
    if source.stat().st_size != entry['source']['size']:
        raise ProfileError('Original DAT size differs from registry identity')
    table = _view(entry, spec['descriptors'], 'immutable-source')
    count = number(spec['descriptors']['count'], positive=True)
    if len(table.data) != count * 12:
        raise ProfileError('Descriptor count/extent mismatch')
    polarity = _view(entry, spec['polarity_words'], 'transaction')
    if len(polarity.data) != 8 or polarity.address & 3:
        raise ProfileError('Polarity view must contain two aligned words')
    records = tuple(EndpointDescriptor(n, *row) for n, row in enumerate(struct.iter_unpack('<3I', table.data)))
    if any(row.address > 0x7f or row.polarity_selector > 1 or row.channel > 1 for row in records):
        raise ProfileError('Unsupported descriptor grammar')
    return ControlBusParameters(table, polarity, records)


def body_chips(profile, channel):
    """Physical bus population is body data; stock tables only check it."""
    rows = tuple(EndpointDescriptor(number(r['index']), number(r['address']),
                 number(r['polarity_selector']), number(r['channel']))
                 for r in profile.board['control_bus_chips'])
    if (len({r.index for r in rows}) != len(rows)
            or any(r.address > 0x7f or r.polarity_selector > 1 or r.channel > 1 for r in rows)
            or any(len({r.address for r in rows if r.channel == c}) != sum(r.channel == c for r in rows) for c in (0, 1))):
        raise ProfileError('Invalid body control-bus chip list')
    return tuple(r for r in rows if r.channel == channel)
