"""Host construction data for native EXR II live-view and analysis blocks."""
from dataclasses import dataclass
from pathlib import Path


@dataclass(frozen=True)
class NativeImaging:
    nodes: tuple


def node(name, ranges, model, dependencies=()):
    return dict(name=name, boot_entries=['rom', 'loader'],
                windows=[dict(base=a, size=b-a) for a, b in ranges],
                dependencies=list(dependencies), model=model)


def builders(options, service, profile):
    """Resolve selected scenario timing/arithmetic without constructing models."""
    routes = 'imaging_routes'
    def outputs(**refs):
        return NativeImaging(tuple(node(f'image_output_{c}', [(base, base+0x100)],
            dict(kind='output-channel', options=dict(
                stop_ticks=options['image_work_stop_ticks'], clock=dict(kind='fixed', ticks=options['image_work_data_ticks']),
                geometry='skip_incomplete', diagnostic_reads=True), base=base, irq=44+c, channel=c,
                channels='image_outputs', routes=routes, frames='live_image', memory_outputs=None),
            ['live_frames']) for c, base in enumerate((0xfff12000, 0xfff13000))))
    def statistics(**refs):
        recorded = options['producer_data_profile'] == 'captured-rec28-output-under-startup50-experiment'
        return NativeImaging((node('statistics', [(0xfff18000, 0xfff19000), (0xfff28000, 0xfff2b400)],
            dict(kind='statistics', options=dict(clock=dict(kind='fixed', ticks=options['producer_data_ticks']),
                 ack_ticks=options['producer_ack_ticks'], stop_ticks=options['producer_stop_ticks'],
                 histogram=not recorded, external_statistics=recorded, diagnostic_reads=True),
                 routes=routes, frames='live_statistics', images='live_image'), ['live_frames']),))
    def phase(**refs):
        selected = options['af_extraction_profile'] or profile.board['af_extraction']['profile']
        arithmetic = ('aperture_sad' if selected == 'register-pdaf-packed12-aperture-sad-unmeasured'
                      else 'paired_u16_sad' if selected else 'disabled')
        return NativeImaging((node('phase_detection', [(0xfff24000,0xfff240d0),(0xfff25004,0xfff250a8)],
            dict(kind='phase-detection', options=dict(arithmetic=arithmetic,
                 data_ticks=options['af_extraction_ticks'], stop_ticks=options['af_extraction_stop_ticks']),
                 routes=routes)),))
    def windows(**refs):
        return NativeImaging((node('window_analysis', [(0xfff42000,0xfff42840)],
            dict(kind='window-analysis', options=dict(arithmetic='y16_gradients_and_local_tracking',
                 ticks_per_window=service['window_analysis']['ticks_per_window']), routes=routes)),))
    def face(**refs):
        result = options.get('face_result_profile')
        mode = profile.board.get('face_register_mode', options['face_register_mode'])
        if result == 'empty' and mode == 'configuration':
            # The configuration model completes its own ordered requests.
            return NativeImaging((node('face_detector', [(0xfff14000,0xfff15000)],
                dict(kind='face-detector', options=dict(mode=mode, results=result), routes=routes)),))
        if result is not None:
            if result not in ('empty', 'box64x20', 'box172x120'):
                raise ValueError('Unknown declared external detector result profile')
            return NativeImaging((node('face_detector', [(0xfff14000,0xfff15000)],
                dict(kind='face-results', profile=result, routes=routes)),))
        return NativeImaging((node('face_detector', [(0xfff14000,0xfff15000)],
            dict(kind='face-detector', options=dict(mode=mode))),))
    return dict(ImageWorkControl=outputs, ProducerControl=statistics,
                AFExtractionControl=phase, WindowAnalysisControl=windows,
                FaceAnalysisControl=face)


def prepare(board):
    """Materialize verified, explicitly selected external input bytes once."""
    models = [d for d in board.devices if isinstance(d, NativeImaging)]
    if not models:
        return [], {}, {}, {}
    nodes = [n for group in models for n in group.nodes]
    kinds = {n['model']['kind'] for n in nodes}
    wires = dict(imaging_routes='irq-routes')
    if 'output-channel' in kinds:
        wires['image_outputs'] = 'output-channels'
    if not kinds & {'output-channel', 'statistics'}:
        return nodes, wires, {}, {}
    # Explicit post-ISP source domain, covering the stock REC and movie sampling
    # windows (the body declares it; X30 movie programs a 2048x1079 FFF10028/2C extent).
    # Output banks resample this same raster; histogram comparators crop it.
    layout = board.profile.board.get('focus_imaging', {}).get('raster',
        dict(width=2496, height=853, stride=4992))
    width, height, stride = (layout[key] for key in ('width', 'height', 'stride'))
    if width % 2 or stride != width*2:
        raise ValueError('External packed-luma raster requires tightly packed even-width rows')
    assets = {'live_pixels': bytes([64,64,128,128])*(width*height//2)}
    scene = dict(images=dict(live_image=dict(width=width,height=height,stride=stride,asset='live_pixels')),
                 statistics=dict(live_statistics=[]))
    options = board._factory_options
    source = options.get('producer_data_profile')
    if source == 'captured-rec28-output-under-startup50-experiment':
        from emulator.recorded_statistics import RecordedStatisticsFixture
        if options.get('producer_data_fixture') is None:
            raise ValueError('Recorded statistics require their explicitly selected fixture')
        fixture_path = Path(options['producer_data_fixture'])
        if not fixture_path.is_absolute():
            fixture_path = Path(__file__).resolve().parents[3] / fixture_path
        fixture = RecordedStatisticsFixture.load(fixture_path)
        spans = fixture.spans
    elif source in (None, 'xm1-150-declared-continuous-statistics-scene-unmeasured'):
        if options.get('producer_data_fixture') is not None:
            raise ValueError('Continuous statistics do not select a recorded fixture')
        spans = ([] if board.profile.board.get('focus_imaging',{}).get('metering') else
                 [(0xfff18508, 0, bytes(1024))])
    else:
        raise ValueError('Unsupported external statistics source: '+str(source))
    for i, (register, offset, data) in enumerate(spans):
        asset = f'live_statistics_{i}'
        assets[asset] = data
        scene['statistics']['live_statistics'].append(dict(
            destination=(register-0xfff18500)//4, offset=offset, asset=asset))
    activity = board.profile.board.get('preview_activity')
    if activity is not None:
        from emulator.boards.profile import thaw
        activity = dict(gpio='serial_gpio', selection=thaw(activity))
    nodes.append(node('live_frames', [], dict(kind='external-frames', activity=activity,
        options=dict(period_ticks=options.get('input_event_ticks',400000)),
        images='live_image',statistics='live_statistics'), ['serial_gpio'] if activity else ()))
    return nodes, wires, scene, assets
