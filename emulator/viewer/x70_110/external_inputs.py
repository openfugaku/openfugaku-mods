"""Checked power-on gestures and passive position observations."""
import json


def apply_boot(board, values, *, pressed=True):
    if type(values) not in (list, tuple) or len(values) > 4:
        raise ValueError('Power-on inputs require at most four external controls')
    from tools.raw_exposure.remote import compiled_controls, install_controls
    controls = compiled_controls(board)
    actuators = {item['id']: item for item in controls['confirmation']['actuators']}
    changes, usb, seen = {}, None, set()
    for value in values:
        if type(value) is not dict or set(value) - {'id', 'stage', 'position'} or type(value.get('id')) is not str:
            raise ValueError('Invalid external boot input')
        identifier = value['id']
        if identifier in seen:
            raise ValueError('Duplicate power-on input')
        seen.add(identifier)
        if identifier == 'usb':
            if value != {'id': 'usb', 'position': 'on'}:
                raise ValueError('USB boot input requires position on')
            usb = pressed
            continue
        actuator = actuators.get(identifier)
        if actuator is None or not actuator['momentary']:
            raise ValueError('Power-on hold requires a momentary contact')
        states = [item['position'] for item in actuator['states']]
        stage = value.get('stage', states[1])
        if set(value) - {'id', 'stage'} or stage not in states[1:]:
            raise ValueError('Invalid power-on contact stage')
        changes[identifier] = stage if pressed else states[0]

    wiring = controls['wiring']
    pose = {item['id']: item['initial'] for item in wiring['controls']}
    pose.update(changes)
    for circuit in wiring['circuits']:
        positions = [pose[name] for name in circuit['controls']]
        if not any(case['positions'] == positions for case in circuit['cases']):
            raise ValueError('Unsupported simultaneous physical contacts: ' + str(circuit['controls']))

    if pressed:
        install_controls(board, controls, initial_positions=changes)
    else:
        from fujimod.remote import control
        from tools.raw_exposure.remote import board_remote, facts
        remote = board_remote(board, facts()).blocking
        for identifier in changes:
            remote.set_input(control(identifier), 'released', deadline=remote.now + 36_000_000)
    if usb is not None:
        power = next(device for device in board.devices if type(device).__name__ == 'PowerInputs')
        power.usb_connected = usb
        board.native.input_level('usb_cable', usb)
    board.record('External power-on gesture inputs', pressed=pressed, inputs=values)


def positions(session):
    """Observe positions after Undo without constructing or driving contacts."""
    native = session.board.native
    return json.loads(native.control_state())['positions'] if native.controls_connected() else {}
