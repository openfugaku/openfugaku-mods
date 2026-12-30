"""Declared I2C construction data for the shared native device graph."""
from tools.emulator.prepare.exr2 import NativeNode
from emulator.control_bus_contracts import DEFAULT_REGISTERS, DEFAULT_REPLIES, ControlBusReplies
from emulator.secondary_control_bus_contracts import (
    DEFAULT_REGISTERS as SECONDARY_REGISTERS, DEFAULT_REPLIES as SECONDARY_REPLIES)

REGISTER_STATUS_PROFILE = 'declared-register-status-pair-latched-irq-unmeasured'
SECONDARY_REGISTER_PROFILE = 'declared-bus1-register-replies-unmeasured'
PWIC_PROFILE = 'usbcharge-disconnected-pwic61-zero'
PWIC_STARTUP_PROFILE = 'usbcharge-disconnected-pwic-startup-tagged'

WRITE_ACK_PROFILE = 'endpoint9-1cxx-virtual-write-ack'
EXTENDED_PROFILE = 'endpoint7-and9-virtual-write-ack'
STATIONARY_PROFILE = 'endpoint7-stationary-z-plus-1g'
HEARTBEAT_PROFILE = 'endpoint7-stationary-and9-heartbeat-counter'
LATCHED_HEARTBEAT_PROFILE = 'endpoint7-stationary-and9-heartbeat-latched-irq-unmeasured'
DISCONNECTED_PROFILE = 'usbcharge-disconnected-zero-registers'
PRIMARY_PROFILES = (WRITE_ACK_PROFILE, EXTENDED_PROFILE, STATIONARY_PROFILE,
                    HEARTBEAT_PROFILE, LATCHED_HEARTBEAT_PROFILE, REGISTER_STATUS_PROFILE)
SECONDARY_PROFILES = (DISCONNECTED_PROFILE, PWIC_PROFILE,
                      PWIC_STARTUP_PROFILE, SECONDARY_REGISTER_PROFILE)


def _node(name, registers, modes, profile, ticks, parts, cable=None):
    return NativeNode(name, dict(kind='i2c', options=dict(base=registers.base,
        irq=registers.irq, modes=list(modes), transfer_ticks=ticks, profile=profile,
        parts=parts), controllers=['irq0', 'irq1'], cable=cable, bridge=None),
        ((registers.base, registers.base+0x40),), ('irq0', 'irq1'))


def primary(*, profile=None, transfer_ticks=4, registers=None, endpoints=None,
            polarity=None, replies=None, status_targets=None, stationary_input=False,
            command_targets=(), touch=None):
    registers = DEFAULT_REGISTERS if registers is None else registers
    replies = ((DEFAULT_REPLIES if endpoints is None else ControlBusReplies(None, None))
               if replies is None else replies)
    # A firmware polarity view is provenance. Only the resolved physical
    # endpoint addresses and declared part protocols enter hardware execution.
    parts = dict(kind='primary', touch=touch, sensor_address=replies.sensor_address,
        prefix_address=replies.prefix_address, sensor_fields=sorted(replies.sensor_registers),
        prefix_high=replies.prefix_high, heartbeat_register=replies.heartbeat_register,
        topology=None if endpoints is None else [row.address for row in endpoints],
        stationary=stationary_input, status=[dict(address=r.address,
            writable_registers=list(r.writable_registers), status=list(r.status),
            transitions=[dict(register=reg, data=data, frame=list(frame))
                         for reg,data,frame in r.write_replies]) for r in status_targets or ()],
        commands=[dict(address=r.address, prefix_mask=r.prefix_mask,
            prefix_value=r.prefix_value, register_mask=r.register_mask,
            write_masks=list(r.write_masks), read_frames=[(reg,list(frame)) for reg,frame in r.read_frames],
            commands=list(r.commands)) for r in command_targets])
    return _node('control_bus0', registers, registers.modes, profile, transfer_ticks, parts)


def secondary(*, usb_connected, profile=None, transfer_ticks=4, registers=None,
              endpoints=None, polarity=None, replies=None):
    registers = SECONDARY_REGISTERS if registers is None else registers
    replies = SECONDARY_REPLIES if replies is None else replies
    modes = (1,9) if profile in (PWIC_PROFILE, PWIC_STARTUP_PROFILE) else registers.modes
    pwic = ([(1,0), (0x61,0), (0x20,0x80)] if profile == PWIC_STARTUP_PROFILE else
            [(0x61,0)] if profile == PWIC_PROFILE else [])
    values = (list(replies.register_values) if profile == SECONDARY_REGISTER_PROFILE else
              [(register,0) for register,_ in replies.register_values])
    # An unconfigured bus supplies no replies and imposes no cable state.
    parts = dict(kind='secondary', register_address=replies.register_address,
        pwic_address=replies.pwic_address, register_modes=list(replies.register_modes),
        pwic_modes=list(replies.pwic_modes), register_values=values,
        register_masks=list(replies.register_write_masks),
        pwic_values=list(replies.pwic_values) if profile == SECONDARY_REGISTER_PROFILE else pwic,
        # The startup power domain uses the same five-bit register-01 law
        # as the native boot recipe. Zero is a declared input, not a readback.
        pwic_masks=([(1,0x1f),*replies.pwic_write_masks] if profile == PWIC_STARTUP_PROFILE
                    else list(replies.pwic_write_masks)),
        pwic_read_prefixes=[(reg,list(frame)) for reg,frame in replies.pwic_read_prefixes],
        topology=None if endpoints is None else [row.address for row in endpoints],
        connected=(replies.usb_connected if profile == SECONDARY_REGISTER_PROFILE else
                   False if profile in ('usbcharge-disconnected-zero-registers', PWIC_PROFILE, PWIC_STARTUP_PROFILE)
                   else None))
    if replies.extra_registers:
        parts['extra_registers'] = [dict(address=address, modes=list(chip_modes), values=list(values),
                                         masks=list(masks))
                                    for address, chip_modes, values, masks in replies.extra_registers]
    if type(usb_connected) is not bool:
        raise ValueError('USB cable input must be boolean')
    if parts['connected'] is not None and parts['connected'] != usb_connected:
        raise ValueError('I2C reply contract differs from the USB cable input')
    return _node('control_bus1', registers, modes, profile, transfer_ticks, parts, 'usb_cable')
