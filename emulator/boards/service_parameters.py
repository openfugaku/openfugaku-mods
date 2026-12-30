"""Resolve explicitly selected service device contracts from profile parts.

This supplies constructor parameters to the sole boot factory. It owns no
board constructor, firmware selection, device list, or per-model branches.
"""
from .profile import number, ProfileError
from .control_bus_parameters import body_chips
from emulator.control_bus_contracts import ControlBusRegisters, ControlBusReplies, RegisterStatusReply, CommandRegisterReply
from tools.emulator.prepare.control_bus import REGISTER_STATUS_PROFILE, EXTENDED_PROFILE, STATIONARY_PROFILE
from tools.emulator.prepare import catalog_blocks
from emulator.usb_endpoint import USBEndpointContract


def service_parameters(profile):
    selected = profile.board.get('service_controllers', {})
    if not selected:
        return {}
    if set(selected) - {'control_bus0', 'control_bus1', 'usb', 'fe80', 'display_timing', 'window_analysis', 'input_processing', 'pulse_inputs', 'lens_motion', 'spi1_serial', 'stabilizer'}:
        raise ProfileError('Unknown service controller binding')
    result = {}
    overrides = profile.board.get('block_overrides', ())
    if 'spi1_serial' in selected:
        spec=selected['spi1_serial']
        if set(spec)!={'transports','selection','transfer_ticks','basis'} or not spec['basis']:
            raise ProfileError('SPI1 serial attachment requires explicit transport and GPIO wiring')
        result['spi1_serial']=dict(transports=tuple(tuple(number(v) for v in row) for row in spec['transports']),
            selection=tuple(number(v) for v in spec['selection']),transfer_ticks=number(spec['transfer_ticks'],positive=True))
    if 'stabilizer' in selected:
        spec=selected['stabilizer']
        if set(spec)!={'status','telemetry','basis'} or not spec['basis']:
            raise ProfileError('Stabilizer requires explicit synthetic status/telemetry inputs')
        result['stabilizer']=dict(status=number(spec['status']),telemetry=number(spec['telemetry']))
    if 'pulse_inputs' in selected:
        spec=selected['pulse_inputs']
        if set(spec)!={'counter_channels','basis'} or not isinstance(spec['basis'],str) or not spec['basis']:
            raise ProfileError('Pulse inputs require declared channels and their wiring basis')
        channels=tuple(number(v)for v in spec['counter_channels'])
        if not channels or len(set(channels))!=len(channels) or any(ch not in range(8)for ch in channels):
            raise ProfileError('Unsupported external counter channel wiring')
        result['pulse_inputs']=dict(counter_channels=channels)
    if 'lens_motion' in selected:
        spec=selected['lens_motion']
        if set(spec)!={'counter_outputs','basis'} or not isinstance(spec['basis'],str) or not spec['basis']:
            raise ProfileError('Lens feedback outputs require explicit wiring and basis')
        result['lens_motion']=dict(counter_outputs=tuple((axis,number(channel),number(divider,positive=True))
            for axis,channel,divider in spec['counter_outputs']))
    if 'input_processing' in selected:
        spec=selected['input_processing']
        if set(spec)!={'command_controls','basis'} or not isinstance(spec['basis'],str) or not spec['basis']:
            raise ProfileError('Input command controller configuration requires its register value and basis')
        controls=tuple(number(v)for v in spec['command_controls'])
        if not controls or len(controls)>8 or len(set(controls))!=len(controls) or any(v not in (0,2,0x30000,0x1000000,0x1030000)for v in controls):
            raise ProfileError('Unsupported input command controller configuration')
        result['input_processing']=dict(command_controls=controls)
    if 'window_analysis' in selected:
        from emulator.window_analysis import PROFILE
        spec = selected['window_analysis']
        if set(spec) != {'profile', 'ticks_per_window', 'basis'} or spec['profile'] != PROFILE:
            raise ProfileError('Window analysis requires its explicit numerical and clock law')
        result['window_analysis'] = dict(profile=PROFILE,
            ticks_per_window=number(spec['ticks_per_window'], positive=True))
    if 'control_bus1' in selected:
        from tools.emulator.prepare.control_bus import SECONDARY_REGISTER_PROFILE
        from emulator.secondary_control_bus_contracts import SecondaryBusReplies
        spec = selected['control_bus1']
        if spec['profile'] != SECONDARY_REGISTER_PROFILE:
            raise ProfileError('Secondary bus binding requires explicit register replies')
        registers = catalog_blocks.device(profile.soc, 'secondary_bus', overrides)
        if registers is None:
            raise ProfileError('Secondary bus binding requires a declared controller block')
        reply = spec['replies']
        result['control_bus1'] = dict(profile=SECONDARY_REGISTER_PROFILE,
            transfer_ticks=number(spec['transfer_ticks'], positive=True),
            registers=ControlBusRegisters(base=number(registers.base),
                irq=number(registers.interrupt('controller')),
                modes=tuple(sorted({number(v) for key in ('register_modes','pwic_modes') for v in reply[key]}
                                   | {number(v) for chip in reply.get('extra_registers') or () for v in chip['modes']}))),
            endpoints=body_chips(profile, 1),
            replies=SecondaryBusReplies(usb_connected=reply.get('usb_connected'),
                register_address=number(reply['register_address']), pwic_address=number(reply['pwic_address']),
                **{key:tuple((number(a),number(b)) for a,b in reply[key]) for key in
                   ('register_values','register_write_masks','pwic_values','pwic_write_masks')},
                pwic_read_prefixes=tuple((number(a),bytes.fromhex(b)) for a,b in reply['pwic_read_prefixes']),
                register_modes=tuple(number(v) for v in reply['register_modes']),
                pwic_modes=tuple(number(v) for v in reply['pwic_modes']),
                extra_registers=tuple((number(chip['address']), tuple(number(v) for v in chip['modes']),
                    *(tuple((number(a),number(b)) for a,b in chip[key]) for key in ('values','write_masks')))
                    for chip in reply.get('extra_registers') or ())))
    if 'display_timing' in selected:
        from tools.emulator.prepare.core_devices import EXTERNAL_DISPLAY_CLOCK_PROFILE
        spec = selected['display_timing']
        if spec['phase_profile'] != EXTERNAL_DISPLAY_CLOCK_PROFILE:
            raise ProfileError('Service external clock requires its explicit input profile')
        result['display_timing'] = dict(phase_profile=spec['phase_profile'],
            frame_period_ticks=number(spec['frame_period_ticks'],positive=True),
            stop_delay_ticks=number(spec['stop_delay_ticks'],positive=True))
    if 'control_bus0' in selected:
        spec = selected['control_bus0']
        registers = catalog_blocks.device(profile.soc, 'control_bus', overrides)
        if registers is None:
            raise ProfileError('Service bus binding requires a declared controller block')
        targets = tuple(RegisterStatusReply(number(row['address']),
            tuple(number(r) for r in row['writable_registers']),
            bytes.fromhex(row['status_hex']),
            tuple((number(r), number(value), bytes.fromhex(frame)) for r, value, frame in row['write_replies']))
            for row in spec.get('status_targets', ()))
        if spec['profile'] not in (REGISTER_STATUS_PROFILE, EXTENDED_PROFILE, STATIONARY_PROFILE):
            raise ProfileError('Service bus binding requires an explicit bounded profile')
        if bool(targets) != (spec['profile'] == REGISTER_STATUS_PROFILE):
            raise ProfileError('Status targets require only the selected status profile')
        sensor = spec.get('sensor')
        if sensor is not None and sensor['reply_model'] not in ('stationary-z-plus-1g', 'write-only'):
            raise ProfileError('Unknown selected sensor input model')
        if ((spec['profile'] == EXTENDED_PROFILE and (sensor is None or sensor['reply_model'] != 'write-only'))
                or (spec['profile'] == STATIONARY_PROFILE and (sensor is None or sensor['reply_model'] != 'stationary-z-plus-1g'))):
            raise ProfileError('Sensor input differs from selected bounded bus profile')
        result['control_bus0'] = dict(profile=spec['profile'], transfer_ticks=number(spec['transfer_ticks'], positive=True),
            registers=ControlBusRegisters(base=number(registers.base),
                irq=number(registers.interrupt('controller')),
                offsets=frozenset(number(v) for v in registers.device['offsets']),
                modes=tuple(number(v) for v in registers.device['modes'])),
            endpoints=body_chips(profile, 0),
            replies=ControlBusReplies(sensor_address=None if sensor is None else number(sensor['address']),
                                      prefix_address=None))
        if spec.get('command_targets'):
            result['control_bus0']['command_targets'] = tuple(CommandRegisterReply(
                number(r['address']), number(r['prefix_mask']), number(r['prefix_value']), number(r['register_mask']),
                tuple((number(a),number(b)) for a,b in r['write_masks']),
                tuple((number(a),bytes.fromhex(b)) for a,b in r['read_frames']),
                tuple(number(v) for v in r['commands'])) for r in spec['command_targets'])
        if spec['profile'] == REGISTER_STATUS_PROFILE:
            result['control_bus0'].update(status_targets=targets,
                stationary_input=sensor is not None and sensor['reply_model'] == 'stationary-z-plus-1g')
    if 'usb' in selected:
        spec = selected['usb']
        core = catalog_blocks.device(profile.soc, 'usb', overrides)
        phy = catalog_blocks.device(profile.soc, 'usb_phy', overrides)
        if core is None or phy is None:
            raise ProfileError('USB service binding requires declared core and PHY blocks')
        result['usb'] = USBEndpointContract(core=number(core.base), phy=number(phy.base),
            irq=number(core.interrupt('device')), dma_irq=number(core.interrupt('host')),
            transfer_ticks=number(spec['transfer_ticks'], positive=True),
            packet_bytes=number(spec['packet_bytes'], positive=True),
            out_endpoints=tuple((number(a), number(port)) for a, port in spec['out_endpoints']),
            in_endpoints=tuple((number(a), number(port)) for a, port in spec['in_endpoints']))
        # The endpoint engine is part of the controller whether or not a cable
        # is attached; the cable is the separate `usb_cable` input.
    return result
