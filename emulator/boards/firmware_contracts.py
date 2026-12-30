"""Firmware/body consistency checks; never sources of device behavior."""
import struct

from tools import firmware_registry as registry
from .control_bus_parameters import resolve_control_bus, _view, body_chips
from .profile import ProfileError, number, thaw
from tools.emulator.prepare import catalog_blocks


def checks(profile):
    def control_bus():
        reference = profile.firmware.get('control_bus_views')
        if reference is None:
            return
        reference = thaw(reference)
        views = resolve_control_bus(profile.firmware_id, spec=reference['data'])
        if any(views.records_for_channel(c) != body_chips(profile, c) for c in (0, 1)):
            raise ProfileError('Firmware control-bus table differs from body chip list')

    def usb():
        if 'usb' not in profile.board.get('service_controllers', {}):
            return
        core = catalog_blocks.device(profile.soc, 'usb', profile.board.get('block_overrides', ()))
        if core is None:
            raise ProfileError('USB IRQ binding requires a declared controller block')
        lines = {'irq': core.interrupt('device'), 'dma_irq': core.interrupt('host')}
        for row in profile.firmware.get('usb_irq_wiring', {}).get('views', ()):
            view = _view(registry.load(profile.firmware_id), row, 'immutable-source')
            if len(view.data) != 12 or struct.unpack('<3I', view.data) != (number(lines[row['name']]), 13, 1):
                raise ProfileError('USB IRQ binding differs from selected stock descriptor triple')
    return (control_bus, usb)


def validate(profile, *, discovery=None):
    for ordinal, check in enumerate(checks(profile), 1):
        try:
            check()
        except ProfileError as error:
            if discovery is None:
                raise
            discovery.worklist[('firmware-contract', check.__name__)] = dict(
                kind='firmware-contract', check=check.__name__, reason=str(error),
                effect='Contract ignored; explicitly selected body behavior proceeds')
            if hasattr(discovery, 'board'):
                discovery.board._native.discovery_note(0, 0, ordinal, 'firmware-contract')
