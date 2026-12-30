"""Capture-kind selection for the EXR II shared factory.

This translates construction options into the typed Rust plan. It never handles
MMIO, advances a device, produces a completion or reads guest program state.
The remaining transition models are constructed by the existing boot graph;
selected capture models execute only as Rust devices.
"""
from dataclasses import dataclass
from emulator.boards.profile import thaw


@dataclass(frozen=True)
class SensorSource:
    """Declared raster, frame cadence and input phase-clock connection."""
    input_controller: object
    width: int
    height: int
    period_ticks: int
    dma_ticks: int
    input_clock: str


@dataclass(frozen=True)
class StillProcessor:
    """Constructor timing; CFA/response data belongs to the selected body."""
    completion_ticks: int = 1000


@dataclass(frozen=True)
class MemoryReadback:
    """Construction references for input channel 4 and its two output banks."""
    input_controller: object
    image_output: object
    parameters: object
    completion_ticks: int = 750000


def builders(*, raw_readback_ticks=None):
    if raw_readback_ticks is not None and (type(raw_readback_ticks) is not int or raw_readback_ticks < 1):
        raise ValueError('RAW readback requires positive virtual transfer ticks')
    def readback(*, completion_ticks=750000, **refs):
        return MemoryReadback(**refs, completion_ticks=(completion_ticks if raw_readback_ticks is None
                                                        else raw_readback_ticks))
    return dict(SensorSource=SensorSource, StillProcessor=StillProcessor, MemoryReadback=readback)


_MODELS = {
    'InputProcessingControl': 'image-input',
    'ImageParameterControl': 'parameters',
    'RawConversionRegisters': 'raw-conversion',
    'PrefilterControl': 'prefilter',
    'RawStatisticsControl': 'raw-statistics',
    'StillISPControl': 'still-processor',
    'StillProcessor': 'still-processor',
    'X70StillISPControl': 'still-processor',
    'ImageScaler': 'scaler',
    'ImageWarpControl': 'warp',
    'AvcCodecControl': 'avc-codec',
    'JPEGEncodeControl': 'jpeg-encoder',
    'ApproximateJPEGEncodeControl': 'jpeg-encoder',
    'JPEGDecodeControl': 'jpeg-decoder',
}
_PARTS = frozenset(('SensorCaptureDMA', 'X70SensorCaptureDMA'))
_PHASE_ACK = {
    None: 'disabled',
    'stock-inactive-phase2-ack': 'inactive',
    'declared-enabled-or-inactive-phase2-stop-ack-unmeasured': 'enabled',
    'xm1-150-phase2-ack-unmeasured': 'preserve_fields',
}


def _irq(line):
    return dict(core=0, line=line)


def _timing(device):
    return dict(completion_ticks=device.completion_ticks, reset_ticks=device.reset_ticks)


class CaptureModels:
    """Declared capture resources, shared by the selected controller nodes."""

    def __init__(self, board):
        self.board = board
        self.devices = tuple(board.devices)
        self.wires, self.scene, self.assets = {}, {}, {}
        self._numbers = {id(device): i for i, device in enumerate(self.devices)}
        self._sensors, self._readbacks = {}, {}
        for device in self.devices:
            kind = type(device).__name__
            if isinstance(device, SensorSource):
                self._sensors[id(device.input_controller)] = device
            elif kind in ('SensorCaptureDMA', 'X70SensorCaptureDMA'):
                self._sensors[id(device.input)] = device
            elif isinstance(device, MemoryReadback):
                from .liveview import NativeImaging
                if not isinstance(device.image_output, NativeImaging):
                    raise ValueError('RAW readback requires native output channels')
                outputs = device.image_output.nodes
                if (len(outputs) != 2 or any(n['model']['kind'] != 'output-channel' for n in outputs)
                        or {n['model']['channel'] for n in outputs} != {0, 1}):
                    raise ValueError('RAW readback requires both output banks')
                key = id(device.input_controller)
                if key in self._readbacks:
                    raise ValueError('Input controller already has a RAW readback connection')
                self._readbacks[key] = device
                wire = self._wire(device, 'memory-outputs')
                for output in outputs:
                    if output['model']['memory_outputs'] is not None:
                        raise ValueError('Output bank already has a RAW readback connection')
                    output['model']['memory_outputs'] = wire
        self.color = board.profile.board.get('capture_color')

    def owns(self, device):
        return type(device).__name__ in _MODELS or self.is_part(device)

    @staticmethod
    def is_part(device):
        return isinstance(device, (SensorSource, MemoryReadback)) or type(device).__name__ in _PARTS

    def _wire(self, device, kind):
        name = f'capture_{self._numbers[id(device)]}_{kind.replace("-", "_")}'
        self.wires[name] = kind
        return name

    def _color(self):
        if self.color is None:
            raise ValueError('Selected capture color path has no body CFA/response data')
        return self.color

    def _sensor(self, sensor, command):
        color = self._color()
        frames = f'capture_sensor_{self._numbers[id(sensor)]}'
        # An explicit initial external RGB exposure. Host replacement is a
        # separate scene input; dimensions here describe the physical sensor.
        self.scene.setdefault('sensors', {})[frames] = dict(
            width=1, height=1, pixels='rgb24', asset=frames)
        self.assets[frames] = bytes(color['initial_rgb'])
        # Three-byte register records without body radiometry are stored only;
        # readout keeps the declared linear response of the scene frame.
        controls = dict(kind='register-records') if command == 'packed_words' else None
        if 'radiometry' in color:
            self.wires.update(sensor_exposure='exposure', lens_aperture='aperture')
            self.wires['sensor_statistics_grid']='image-grid'
            self.wires['sensor_frame_period']='frame-period'
            controls = dict(kind='xtrans16',
                options=dict(pixel_clock_hz=color['radiometry']['pixel_clock_hz'],
                             mode_change_frames=color['radiometry']['mode_change_frames'],
                             preview_field=thaw(color['radiometry']['preview_field']),
                             shutter=thaw(color['radiometry'].get('shutter')),
                             curtains=thaw(color['radiometry'].get('curtains')),
                             rolling_references=thaw(color['radiometry']['rolling_references'])),
                calibration=self._radiometric_calibration(),
                exposure='sensor_exposure', aperture='lens_aperture',
                projection=thaw(color['radiometry'].get('projection')))
            controls['frame_clock']=dict(output='sensor_frame_period',ticks_per_second=color['radiometry']['ticks_per_second'])
        return dict(frames=frames, controls=controls, options=dict(
            width=sensor.width, height=sensor.height, image_area=list(color['sensor_image_area']),
            cfa=list(color['sensor_cfa']),
            black=color['black'], full_scale=color['full_scale'],
            reference_white=list(color['reference_white'])))

    def _radiometric_calibration(self, live=False):
        color = self._color()
        calibration = dict(full_scale=color['full_scale'], reference_white=list(color['reference_white']),
                           saturation_lux_seconds=color['radiometry']['saturation_lux_seconds'],
                           color_sample_weights=[list(color['sensor_cfa']).count(c) for c in range(3)])
        # A body may calibrate its live-view path separately from the sensor's
        # still readout (declared `radiometry.live_view`); absent, both match.
        override = color['radiometry'].get('live_view') if live else None
        if override is not None:
            calibration.update(reference_white=list(override['reference_white']),
                               saturation_lux_seconds=override['saturation_lux_seconds'])
        return calibration

    def connect_liveview(self, nodes):
        if not self._sensors or self.color is None or 'radiometry' not in self.color:
            return
        sources = [n['model'] for n in nodes if n['model']['kind'] == 'external-frames']
        if not sources:
            return
        sensors = [n['model']['sensor'] for n in nodes
                   if n['model']['kind'] == 'image-input' and n['model']['sensor']]
        if not sensors and not self._sensors:
            # Body calibration describes a capability; an explicit frame-source
            # graph can run without selecting physical sensor DMA.
            return
        if len(sensors) != 1:
            raise ValueError('Radiometric live view requires one physical sensor')
        parameters = [n['model']['bank'] for n in nodes if n['model']['kind'] == 'parameters']
        if len(parameters) != 1:
            raise ValueError('Radiometric live view requires one image parameter bank')
        sensor_owner=next(n['name'] for n in nodes if n['model']['kind']=='image-input' and n['model']['sensor'])
        for node in nodes:
            if node['model']['kind'] == 'statistics':
                node['model']['grid'] = 'sensor_statistics_grid'
        for node in nodes:
            if node['model']['kind'] == 'external-frames':
                node['dependencies'] = sorted(set(node.get('dependencies', ())) | {sensor_owner})
                source = node['model']
                source['sensor_clock'] = sensors[0]['frames']
                source['frame_period'] = None
                source['radiometric'] = dict(frames=sensors[0]['frames'],
                    exposure='sensor_exposure', aperture='lens_aperture',
                    parameters=parameters[0], calibration=self._radiometric_calibration(live=True),
                    projection=thaw(self.color['radiometry'].get('projection')))

    def _input(self, device):
        sensor = self._sensors.get(id(device))
        readback = self._readbacks.get(id(device))
        selection = sensor.input_clock if isinstance(sensor, SensorSource) else None
        if selection is not None and selection not in ('sensor', 'periodic'):
            raise ValueError('SensorSource input_clock must be sensor or periodic')
        if selection == 'sensor' and device.event_profile is None:
            raise ValueError('SensorSource input clock requires declared input phase gates')
        clock = None
        if device.event_profile is not None:
            configured = device.event_profile == 'xm1-150-configured-phase-clock-unmeasured'
            source = dict(kind='periodic', period_ticks=device.event_ticks, first_delay_ticks=None)
            if selection == 'sensor' or (selection is None and not configured
                    and sensor is not None and 'radiometry' in self._color()):
                source = dict(kind='sensor')
            clock = dict(mode='register_periods' if configured else 'input_enable',
                         source=source, secondary=True, companion_secondary=True)
        command = None if device.command_profile is None else (
            'packed_words' if device.command_profile == 'packed-three-byte-command-words'
            else 'packed_writes')
        return dict(kind='image-input', options=dict(
            reset_ticks=device.reset_ticks, command_ticks=device.command_ticks,
            phase_ticks=device.phase_ticks, command=command,
            command_controls=list(device.command_controls), phase_ack=_PHASE_ACK[device.phase_profile],
            clock=clock, sensor_period_ticks=None if sensor is None else sensor.period_ticks,
            raw_dma_ticks=1000 if sensor is None else sensor.dma_ticks,
            readback_ticks=750000 if readback is None else readback.completion_ticks,
            # RAW4 consumes the capture window, including its sensor phase.
            # The separate still processor consumes the cropped active area.
            cfa=None if readback is None else list(self._color()['sensor_cfa'])),
            phase_irqs=[_irq(39), _irq(41), _irq(40)], raw_irq=_irq(36), readback_irq=_irq(38),
            shutter_output=None if sensor is None else self._color().get('radiometry', {}).get('shutter_output'),
            sensor=None if sensor is None else self._sensor(sensor, command),
            parameters=None if readback is None else self._wire(readback.parameters, 'parameters'),
            memory_outputs=None if readback is None else self._wire(readback, 'memory-outputs'),
            statistics_grid='sensor_statistics_grid' if 'sensor_statistics_grid' in self.wires else None,
            frame_period='sensor_frame_period' if 'sensor_frame_period' in self.wires else None,
            edges=self._wire(device, 'phase-edges'))

    def model(self, device):
        kind = _MODELS[type(device).__name__]
        if kind == 'image-input':
            return self._input(device)
        if kind == 'parameters':
            return dict(kind=kind, options={}, bank=self._wire(device, 'parameters'))
        if kind == 'raw-conversion':
            return dict(kind=kind, options={})
        if kind in ('prefilter', 'raw-statistics'):
            return dict(kind=kind, options=_timing(device), irq=_irq(49 if kind == 'prefilter' else 50))
        if kind == 'still-processor':
            return dict(kind=kind, options=dict(completion_ticks=device.completion_ticks,
                        cfa=list(self._color()['processing_cfa'])), irq=_irq(61))
        if kind == 'scaler':
            return dict(kind=kind, options=dict(completion_ticks=device.completion_ticks), irq=_irq(67))
        if kind == 'warp':
            return dict(kind=kind, options=dict(completion_ticks=device.completion_ticks,
                        stop_ticks=device.stop_ticks), irq=_irq(74), stream=self._wire(device, 'stream'))
        if kind == 'avc-codec':
            return dict(kind=kind, options=dict(backend=self.board._factory_options['video_encoder_backend']), irq=_irq(75))
        if kind == 'jpeg-encoder':
            source = getattr(device, 'stream_source', device)
            return dict(kind=kind, options=_timing(device), irq=_irq(77),
                        stream=self._wire(source, 'stream'))
        if kind == 'jpeg-decoder':
            return dict(kind=kind, options=dict(completion_ticks=1000, reset_ticks=2), irq=_irq(76))
        raise AssertionError(kind)

    def windows(self, device):
        kind = _MODELS[type(device).__name__]
        if kind == 'still-processor':
            # 0x04..0x37: spatial filter configuration; 0x100..0x10ff: correction
            # tables written by X30 1.03 0x937284 (both retained, not applied;
            # see StillProcessor::valid).
            return ((0xfff30000, 0xfff30038), (0xfff300b4, 0xfff300fc),
                    (0xfff30100, 0xfff31100),
                    (0xfff31400, 0xfff34c00), (0xfff38000, 0xfff38060),
                    (0xfff40000, 0xfff40100), (0xfff41000, 0xfff42000),
                    (0xfff44000, 0xfff46100))
        if kind == 'avc-codec':
            return ((0xfff60400, 0xfff60500), (0xfff60b00, 0xfff61000))
        base, size = {
            'image-input': (0xfff10000, 0x400), 'parameters': (0xfff19000, 0x1000),
            'raw-conversion': (0xfff42000, 0x1000), 'prefilter': (0xfff1a000, 0x230),
            'raw-statistics': (0xfff1c000, 0x1000), 'scaler': (0xfff47000, 0x84),
            'warp': (0xfff65000, 0x14c), 'jpeg-encoder': (0xfff62000, 0x12c),
            'jpeg-decoder': (0xfff63000, 0x12c),
        }[kind]
        return ((base, base+size),)
