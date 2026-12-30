"""Prepare native pulse/lens nodes and physical peer connections.

This is graph preparation and paused host observation. Register laws, serial
framing, movement, counters, and deadlines run in the Rust device crate.
"""
from copy import deepcopy
from dataclasses import dataclass
import json

from emulator.boards.profile import thaw
from .reference_profiles import projected_bytes


@dataclass(frozen=True)
class SerialInputs:
    """Checked source for the Rust serial-part assembly; no device behavior."""
    document: str


def selected_inputs(profile):
    reference = profile.board.get('serial_part')
    if reference is None:
        raise ValueError('Serial controller requires a checked native part')
    raw = projected_bytes(thaw(reference))
    part = json.loads(raw)
    if part['schema'] != 1 or part['spi1'] is None:
        raise ValueError('Selected serial part has no SPI1 endpoint')
    return SerialInputs(raw.decode())


PULSE_KINDS = frozenset(('PulseOutputs', 'PulseTimerControl', 'QuadratureCounters', 'PulseInputCapture'))
LENS_KINDS = frozenset(('LensEndpoint', 'LensHomingFixture', 'LensRegisterMotor',
    'BankedLensController', 'MixedWidthLensController', 'ThreeByteLensController',
    'ThreeByteDCZoomLensController'))


def _exclude(windows, begin, end):
    return [dict(base=a, size=b-a) for w in windows
            for a,b in ((w['base'], min(w['base']+w['size'], begin)),
                        (max(w['base'], end), w['base']+w['size'])) if a < b]


def bridge_node(profile):
    """Resolve the declared motor bridge without constructing a Python part."""
    from tools.emulator.prepare.exr2 import NativeNode
    reference = profile.board.get('serial_part')
    if reference is None:
        raise ValueError('Lens bridge requires its declared serial part')
    part = json.loads(projected_bytes(thaw(reference)))
    bridge = part['bridge']
    if bridge is None:
        raise ValueError('Selected serial part has no lens bridge')
    pulse = next(n['name'] for n in profile.board['devices'] if n['kind'] == 'PulseOutputs')
    return NativeNode('lens_bridge', dict(kind='i2c-motor-bridge', options=bridge['options'],
        registers='lens_bridge', pulses=pulse, gpio='serial_gpio', clock_irq=bridge['clock_irq']), ())


def _optics(optics):
    """The native plan holds each aperture stop as an integer code and value."""
    positions = []
    for stop, value in thaw(optics['positions']):
        if stop != int(stop):
            raise ValueError('Iris optics stop is not an integer code')
        positions.append((int(stop), value))
    return dict(output=optics['output'], positions=positions)


def prepare(board, nodes, models, kinds):
    """Replace selected adapter nodes with checked native constructor data."""
    reference = board.profile.board.get('serial_part')
    part = None if reference is None else json.loads(projected_bytes(thaw(reference)))
    selected = [d.document for d in board.devices if isinstance(d, SerialInputs)]
    if len(selected)>1 or selected and json.loads(selected[0]) != part:
        raise ValueError('Serial constructor inputs differ from the checked native part')
    if part is not None and part['schema'] != 1:
        raise ValueError('Unsupported serial part declaration')
    optics = board.profile.board.get('iris_optics')
    on_bridge = optics is not None and optics.get('actuator', 'lens') == 'bridge'
    if optics is not None and optics.get('actuator', 'lens') not in ('lens', 'bridge'):
        raise ValueError('Iris actuator must be the lens unit or the motor bridge')
    if part is not None and (iris := board.profile.board.get('iris_mechanics')) is not None and not on_bridge:
        part['lens']['motors'][1].update(thaw(iris))
    by_kind = {kind:name for name,kind in kinds.items()}
    pulse_name = by_kind.get('PulseOutputs')
    gpio_name = 'serial_gpio'
    controls = next(d for d in board.devices if type(d).__name__ == 'BootInputs')
    power = next(d for d in board.devices if type(d).__name__ == 'PowerInputs')
    routes = []
    def selections(row):
        p,b,v,q,c,w = row
        return [dict(pin=dict(port=p,pin=b),high=bool(v))] + ([] if w is None else [dict(pin=dict(port=q,pin=c),high=bool(w))])
    def route(transport, selection, endpoint, queue='single'):
        return dict(options=dict(base=0xfff84040,transports=transport,selection=selection,
                                 transfer_ticks=power._transfer_ticks,queue=queue),gpio=gpio_name,endpoint=endpoint)
    for endpoint,config,select,readable in power._spi_routes:
        bank = power._initial_spi_registers[endpoint]
        clock = None
        if endpoint == power._mcu_registers[0] and power.clock_seconds_2000 is not None:
            clock = dict(registers=[0x41,0x42,0x43,0x44],initial_seconds=power.clock_seconds_2000,
                         ticks_per_second=12000000,maximum_seconds=0x5fee65ff,started=power.clock_started_tick)
        endpoint_model = dict(kind='registers',options=dict(registers=sorted(bank.items()),readable=readable,
            status_registers=[r for e,r in power._spi_status_registers if e==endpoint],clock=clock))
        routes.append(route([dict(control=c,configuration=config,bits=16,receive=c>>16==0) for c in (0xe0,0x100e0)],selections(select),endpoint_model))
    transport,select,framing,_ = power._panel_contract
    routes.append(route([dict(control=transport[0],configuration=transport[1],bits=16,receive=False)],
        selections(select),dict(kind='panel',options=dict(used_mask=65535 if framing[2] is None else 0x1ff << framing[2]))))
    for transport,select in power._additional_panels:
        routes.append(route([dict(control=transport[0],configuration=transport[1],bits=16,receive=False)],
            [dict(pin=dict(port=p,pin=b),high=bool(v)) for p,b,v in select],dict(kind='panel',options=dict(used_mask=65535))))
    for _,control,config,select,bits,received in power._fixed_spi_inputs:
        routes.append(route([dict(control=control|direction<<16,configuration=config,bits=bits,receive=direction==0) for direction in (0,1)],
            selections(select),dict(kind='fixed',options=dict(bits=bits,word=received)),queue='fifo'))
    if part is not None and part['spi1']:
        routes.append(dict(options=part['spi1']['options'],gpio=gpio_name,endpoint=part['spi1']['endpoint']))
    serial_outputs = []
    for reference in board.profile.board.get('serial_outputs', ()):
        output = json.loads(projected_bytes(thaw(reference)))
        if output['schema'] != 1 or not output['routes']:
            raise ValueError('Serial output requires declared controller routes')
        output_routes = [dict(options=r['options'], gpio=gpio_name, endpoint=r['endpoint'])
                         for r in output['routes']]
        bases = {r['options']['base'] for r in output_routes}
        if len(bases) != 1:
            raise ValueError('Serial output routes require one controller window')
        if bases == {0xfff84040}:
            if output['name'] != 'serial_spi1':
                raise ValueError('Additional SPI1 output requires its physical controller name')
            routes.extend(output_routes)
            continue
        serial_outputs.append(dict(name=output['name'], boot_entries=['rom','loader'],
            windows=[dict(base=next(iter(bases)),size=0x20)], dependencies=[gpio_name],
            model=dict(kind='spi-controller',routes=output_routes)))
    levels = [controls.gpio_inputs.get(port, 0) for port in range(16)]
    def seed(pin, high):
        port, bit = pin['port'], pin['pin']
        levels[port] = levels[port] & ~(1 << bit) | int(high) << bit
    if part is not None:
        for motor in part['lens']['motors']:
            vane = motor.get('home')
            if vane:
                high = motor['initial_position'] >= vane['threshold'] if vane['side']=='above' else motor['initial_position'] <= vane['threshold']
                seed(vane['pin'], high)
        encoder = part['lens'].get('encoder')
        if encoder:
            phase = part['lens']['motors'][0]['initial_position'] // encoder['steps_per_phase']
            for bit,pin in enumerate(encoder['pins']):
                seed(pin, [3,2,0,1][phase % 4] >> bit & 1)
        if part['lens'].get('zoom'):
            zoom = part['lens']['zoom']; vane = zoom.get('home')
            if vane:
                seed(vane['pin'], zoom['initial_position'] <= vane['threshold'])
    for encoder_input in board.profile.board.get('encoders', ()):
        options = encoder_input['options']
        for bit,pin in enumerate(options.get('pins') or ()):
            seed(pin, options['rest_phase'] >> (1-bit) & 1)
    gpio_irqs = [] if part is None else deepcopy(part['gpio_irqs'])
    gpio_irqs.extend(thaw(board.profile.board.get('gpio_irqs', ())))
    contact_nodes = []
    for reference in board.profile.board.get('contact_actuators', ()):
        contact = json.loads(projected_bytes(thaw(reference)))
        if contact['schema'] != 1:
            raise ValueError('Unsupported physical contact actuator declaration')
        options = contact['options']
        initial = options['positions'][options['initial_position']]['contacts']
        for pin, high in zip(options['contacts'], initial, strict=True):
            if bool(levels[pin['port']] >> pin['pin'] & 1) != high:
                raise ValueError('Contact actuator initial position differs from declared GPIO inputs')
        gpio_irqs.extend(contact['gpio_irqs'])
        contact_nodes.append(dict(name=contact['name'], boot_entries=['rom','loader'], windows=[],
            dependencies=[gpio_name], model=dict(kind='contact-actuator', options=options, gpio=gpio_name)))
    extra_spi2 = [] if part is None else [dict(options=route['options'], gpio=gpio_name,
        endpoint=route['endpoint']) for route in part['spi2_routes']]
    cs_pins = {(s['pin']['port'],s['pin']['pin']) for r in routes for s in r['options']['selection']}
    cs_pins.update((s['pin']['port'],s['pin']['pin']) for r in extra_spi2
                   for s in r['options']['selection'])
    cs_pins.update((s['pin']['port'],s['pin']['pin']) for output in serial_outputs
                  for r in output['model']['routes'] for s in r['options']['selection'])
    if part is not None:
        cs_pins.update((s['pin']['port'],s['pin']['pin']) for s in part['spi2']['selection'])
    outputs = [dict(pin=dict(port=p,pin=b),high=True) for p,b in sorted(cs_pins)]
    gpio = dict(name=gpio_name, boot_entries=['rom','loader'],
                # SD pad timing has its own clock-control owner.
                windows=_exclude([dict(base=0xfff89000,size=0x480)],0xfff8941c,0xfff89420),dependencies=[],
                model=dict(kind='gpio',options=dict(input_levels=levels,output_levels=outputs),irqs=gpio_irqs))
    removed = set() if part is None else {name for name,kind in kinds.items()
               if kind in LENS_KINDS or kind in PULSE_KINDS - {'PulseOutputs'} or kind in ('WordStabilizer','SPI1SerialBus')}
    wires = {'release':'software-pulse'}
    if optics is not None:
        wires[optics['output']] = 'aperture'
    nd = board.profile.board.get('nd_filter')
    if nd is not None:
        if optics is None:
            raise ValueError('ND filter requires a declared iris output')
        wires[nd['output']] = 'aperture'
    focus = board.profile.board.get('focus_axis')
    if focus is not None:
        wires[focus['output']] = 'focus'
    for node in nodes:
        name = node['name']; kind = kinds.get(name)
        if name in removed:
            models.pop(name, None)
            continue
        node['dependencies'] = [n for n in node['dependencies'] if n not in removed]
        if part is not None and kind == 'PulseOutputs':
            node['windows'] = [dict(base=0xfffa9000,size=0xd00)]
            node['model'] = dict(kind='exr2-pulse',options=part['pulse'],irqs=part['irqs'])
            node['dependencies'] = []
        elif part is not None and kind == 'SPI2Serial':
            node['model'] = dict(kind='spi-controller',routes=[dict(options=part['spi2'],gpio=gpio_name,
                endpoint=dict(kind='lens-unit',options=part['lens'],pulses=pulse_name,gpio=gpio_name,completion=part['completion'],
                              optics=None if optics is None or on_bridge else _optics(optics),
                              focus=None if focus is None else thaw(focus),
                              nd=None if nd is None else dict(register=nd['register'],insert_mask=nd['insert_mask'],
                                  remove_mask=nd['remove_mask'],factor=nd['factor'],
                                  aperture=optics['output'],transmission=nd['output']))), *deepcopy(extra_spi2)])
            node['dependencies'] = [pulse_name,gpio_name]
        elif node['model']['kind'] == 'i2c-motor-bridge':
            wires['lens_bridge'] = 'bridge-registers'
            node['model'] = dict(kind='i2c-motor-bridge',options=deepcopy(part['bridge']['options']),registers='lens_bridge',
                                 pulses=pulse_name,gpio=gpio_name,clock_irq=part['bridge']['clock_irq'])
            if on_bridge:
                iris = board.profile.board.get('iris_mechanics')
                if iris is not None:
                    node['model']['options']['travel_limits'] = list(iris['travel_limits'])
                node['model']['optics'] = dict(_optics(optics), nd=None if nd is None else nd['output'])
            secondary = next(n for n in nodes if n['name'] == 'control_bus1')
            secondary['model']['bridge'] = 'lens_bridge'
            node['dependencies'] = [pulse_name, gpio_name, secondary['name']]
        if node['model']['kind'] != 'adapter':
            models.pop(name, None)
        else:
            node['model']['adapter']['references']['serial_gpio'] = gpio_name
    # Native GPIO must be constructed before both native serial channels and
    # remaining adapters with explicit electrical peer references.
    nodes = nodes[:4] + [gpio] + [n for n in nodes[4:] if n['name'] not in removed]
    spi1 = dict(name='serial_spi1',boot_entries=['rom','loader'],windows=[dict(base=0xfff84040,size=0x20)],
                dependencies=[gpio_name],model=dict(kind='spi-controller',routes=routes))
    nodes.insert(5,spi1)
    nodes[6:6] = serial_outputs
    nodes.extend(contact_nodes)
    for encoder_input in board.profile.board.get('encoders', ()):
        options=thaw(encoder_input['options'])
        analog=options.get('outputs',{}).get('kind')=='adc'
        peer=encoder_input.get('adc') if analog else gpio_name
        if analog and not any(node['name']==peer and node['model']['kind']=='adc' for node in nodes):
            raise ValueError('Analog encoder requires its declared native ADC peer')
        model=dict(kind='encoder',options=options,counter=encoder_input.get('counter'))
        model['adc' if analog else 'gpio']=peer
        nodes.append(dict(name='encoder_'+encoder_input['name'],boot_entries=['rom','loader'],windows=[],
            dependencies=[peer],model=model))
    board._serial_gpio_id = next(i for i,n in enumerate(nodes) if n['name']==gpio_name)
    board._serial_register_routes = {row[0]: i for i,row in enumerate(power._spi_routes)}
    power.bind(board)
    board._native_serial_nodes = {n['name']:n['model']['kind'] for n in nodes if n['model']['kind'] != 'adapter'}
    controls.bind(board)
    return nodes, wires
