"""Checked browser graph assembly retained until native export is available."""
import json
import sys
from pathlib import Path

from .boards.profile import ROOT
from tools.emulator.prepare.firmware_profile import ResolvedProfile, resolve
from .boards.profile import thaw, number
from .boards.wiring import wire_graph
from tools.emulator.prepare.board_inputs import BootInputs, PowerInputs
from .boards.input_fixtures import normal_power_on_gpio_profile, normal_power_on_profile, absent_hot_shoe_flash_profile
from tools.emulator.prepare.core_devices import MOVRSZ_PROFILE
from .audio.control_registers import SerialAudioControlRegisters
from .audio.transfer_registers import SerialAudioTransferControlRegisters
from .raw_conversion import RawConversionRegisters, PROFILE as RAW_CONVERSION_PROFILE
from .window_analysis import WindowAnalysisControl
from .hdmi_devices import HDMIStartup
from .output_devices import OutputControl
from .display_formatter import DisplayFormatter
from .pulse_devices import PulseOutputs
from .spi2_devices import SPI2Serial
from .parts.word_stabilizer import WordStabilizer
from .lens_endpoint import LensEndpoint, RESPONSE_PROFILES as LENS_RESPONSE_PROFILES
from .lens_homing_fixture import HOMING_PROFILE, LensHomingFixture
from .jpeg_decode import JPEGDecodeControl, PROFILE as JPEG_DECODE_PROFILE
from .jpeg_encode import JPEGEncodeControl, PROFILE as JPEG_ENCODE_PROFILE
from .image_warp import ImageWarpControl, PROFILE as IMAGE_WARP_PROFILE
from .jpeg_approximation import ApproximateJPEGEncodeControl, PROFILE as JPEG_APPROXIMATION_PROFILE
from .raw_processing import PrefilterControl, RawStatisticsControl, PROFILE as RAW_PROCESSING_PROFILE
from .firmwares.x70_110.still_isp import X70StillISPControl, PROFILE as STILL_ISP_PROFILE
from .firmwares.x70_110.sensor import X70SensorCaptureDMA, PROFILE as SENSOR_CAPTURE_PROFILE
from .firmwares.x70_110.display_timing import DISPLAY_FRAME_TICKS
from .lens_register_motor import LensRegisterMotor, PROFILE as LENS_REGISTER_PROFILE
from .parts.lens_controllers import MixedWidthLensController, ThreeByteLensController
from .parts.three_byte_dc_zoom import ThreeByteDCZoomLensController
from .pulse_input_capture import PulseInputCapture
from .parts.banked_lens_controller import BankedLensController
from .quadrature_counters import QuadratureCounters
from .pulse_timer_control import PulseTimerControl, PROFILE as PULSE_REGISTER_PROFILE
from tools.emulator.prepare.storage_factory import SD_CARD_PROFILES, WIFI_SDIO_PROTOCOLS
WIFI_SDIO_PROFILES = tuple(WIFI_SDIO_PROTOCOLS)
from tools.emulator.prepare.control_bus import PRIMARY_PROFILES as CONTROL_BUS_PROFILES
from tools.emulator.prepare.control_bus import SECONDARY_PROFILES as SECONDARY_BUS_PROFILES
from .fe80_devices import FE80Control
from .input_processing_devices import (InputProcessingControl,PROFILES as INPUT_PROCESSING_PROFILES,
                                      PHASE_PROFILES as INPUT_PHASE_PROFILES,EVENT_PROFILES as INPUT_EVENT_PROFILES)
from .input_auxiliary_devices import InputAuxiliaryControl,CONTROL_PROFILES as AUXILIARY_CONTROL_PROFILES
from .producer_devices import (ProducerControl,STOP_PROFILES as PRODUCER_STOP_PROFILES,
                               DATA_PROFILES as PRODUCER_DATA_PROFILES)
from .image_parameter_devices import ImageParameterControl
from .image_work_devices import (ImageWorkControl, STOP_PROFILES as IMAGE_WORK_STOP_PROFILES,
                                 DATA_PROFILES as IMAGE_WORK_DATA_PROFILES)
from .face_analysis_devices import FaceAnalysisControl, STOP_PROFILES as FACE_STOP_PROFILES
from .af_extraction import AFExtractionControl, PROFILES as AF_EXTRACTION_PROFILES
from .scanout import RectangleProfile, UnsupportedScanout
from tools.emulator.prepare.core_devices import (graphics as native_graphics, scanout as native_scanout, serial_audio_dma, serial_audio_transmitter, serial_audio_duplex, image_combination, COPY_PROFILE, CLEAR_PROFILE, UI_PROFILE, GRAPHICS_PROFILES, BACKDROP_PROFILES)
from tools.emulator.prepare.nand import node as nand_node
from tools.emulator.prepare.persistent import (selection as nand_selection, load_assets as nand_assets,
                                               definition as nand_definition)
from tools.emulator.prepare.exr2 import RuntimeBoard, InterruptConnections, NativeNode

REC_SETTINGS = {'language': 'en', 'setup': 'done'}
DEFAULT_CLOCK_SECONDS_2000 = 845000000


def _settings_storage_defaults(layout, selection, camera_settings):
    if selection not in ('settings', 'profile') or layout.get('profile') is None:
        return camera_settings, False
    missing = sorted(name for name, value in REC_SETTINGS.items()
                     if value not in (layout.get('settings', {}).get(name) or {}).get('values', {}))
    if missing:
        raise ValueError(f"Settings profile does not locate {', '.join(missing)}")
    requested = dict(REC_SETTINGS)
    requested.update(camera_settings or {})
    return requested, True


def make_board(entry='rom', quantum=1000,storage_profile='settings',graphics_profile=None,
               *, backdrop_profile=None,rectangle_profile=None,display_frame_ticks=None,copy_profile=None,clear_profile=None,irq_tie_profile=None,
               mcu_profile=None,user_journals=None,phase_profile='bit16',spi0_input_profile=None,
               control_bus_profile=None,secondary_bus_profile=None,input_processing_profile=None,input_phase_profile=None,
               input_event_profile=None,input_event_ticks=400000,counter_input_profile=None,pulse_timer_profile=None,
               lens_response_profile=None,lens_response_ticks=400000,
               sd_card_profile=None,sd_card_present=False,sd_card_transfer_ticks=100,sd_card_sectors=0x800000,
               sd_card_format=None,sd_card_files=(),sd_card_max_dirty_sectors=None,sd_card_initialization_fault=None,sd_card_latency=None,
               wifi_sdio_profile=None,wifi_sdio_transfer_ticks=100,access_point=None,capability_reply=None,
               hdmi_sink=None, initial_gpio=(), timing_profile=None,
               clock_seconds_2000=None, video_encoder_backend=None, audio_input_profile=None,
               raw_readback_ticks=None,
               auxiliary_control_profile=None,auxiliary_control_ticks=2,
               producer_stop_profile=None,producer_stop_ticks=2,cache_instructions=True,
               producer_data_profile=None,producer_data_fixture=None,producer_data_ticks=400000,producer_ack_ticks=2,
               image_work_stop_profile=None,image_work_stop_ticks=2,
               image_work_data_profile=None,image_work_data_ticks=400000,
               histogram_profile=None,histogram_data_ticks=400000,
               movrsz_profile=None,movrsz_ticks=400000,face_stop_profile=None,face_register_mode='configuration',
               face_result_profile=None,
               af_extraction_profile=None,af_extraction_ticks=400000,af_extraction_stop_ticks=2,
               sensor_frame_clock=None,
               still_pipeline_profile=None,jpeg_decode_profile=None,
               instructions_per_tick=1,settings=None,camera_settings=None,firmware_profile=None,discovery=False,discovery_continue_refusals=False):
    if video_encoder_backend is None:
        video_encoder_backend = 'software'
    if video_encoder_backend not in ('videotoolbox', 'software'):
        raise ValueError('Unknown video encoder backend: ' + str(video_encoder_backend))
    if audio_input_profile not in (None, 'declared-silent-stereo-pcm48000'):
        raise ValueError('Unknown external audio input profile')
    sd_card_files = tuple(sd_card_files)
    if sd_card_files and sd_card_format is None:
        raise ValueError('Card seed files require an explicit FAT geometry')
    if face_register_mode not in ('configuration','retained_words'):
        raise ValueError('Unknown face register mode')
    if sensor_frame_clock not in (None, 'sensor', 'periodic'):
        raise ValueError('Unknown native sensor frame clock')
    if clock_seconds_2000 is None:
        # The battery-backed clock runs from power-on at the shared default.
        clock_seconds_2000 = DEFAULT_CLOCK_SECONDS_2000
    factory_options={key: str(value) if isinstance(value, Path) else value
                     for key, value in locals().items()
                     if key not in ('sd_card_files','sd_card_format','access_point','capability_reply') and (key not in ('settings','camera_settings','firmware_profile','clock_seconds_2000','sensor_frame_clock') or value is not None) and (key not in ('still_pipeline_profile','instructions_per_tick') or value not in (None,1)) and (key not in ('discovery','discovery_continue_refusals') or value)}
    if timing_profile is None:
        factory_options.pop('timing_profile')
    if sd_card_latency is None:
        factory_options.pop('sd_card_latency')
    if sd_card_initialization_fault is None:
        factory_options.pop('sd_card_initialization_fault')
    if 'instructions_per_tick' in factory_options:
        from fujimod.emulator.timing import normalize_instructions_per_tick, ratio_option
        factory_options['instructions_per_tick']=ratio_option(normalize_instructions_per_tick(instructions_per_tick))
    rectangle_profile = None if rectangle_profile is None else RectangleProfile(rectangle_profile)
    if type(sd_card_present) is not bool or sd_card_profile not in (None,*SD_CARD_PROFILES):
        raise ValueError('SD card requires a named profile and explicit boolean presence')
    if sd_card_present and sd_card_profile is None:
        raise ValueError('SD presence requires an explicitly selected card profile')
    if (wifi_sdio_profile not in (None,*WIFI_SDIO_PROFILES)
            or type(wifi_sdio_transfer_ticks) is not int or wifi_sdio_transfer_ticks<1):
        raise ValueError('WiFi SDIO requires a named profile and positive virtual transfer ticks')
    if access_point is not None and WIFI_SDIO_PROTOCOLS.get(wifi_sdio_profile) != 'mt5931':
        raise ValueError('Access point requires the MT5931 SDIO profile')
    if capability_reply is not None and (
            type(capability_reply) not in (list, tuple) or len(capability_reply) != 20
            or any(type(value) is not int or not 0 <= value <= 0xff for value in capability_reply)):
        raise ValueError('MT5931 capability reply requires 20 bytes')
    if hdmi_sink is None:
        hdmi_sink_options = dict(connected=False, edid=[])
    else:
        if (not isinstance(hdmi_sink, dict)
                or set(hdmi_sink) != {'connected', 'edid_hex', 'basis'}
                or type(hdmi_sink['connected']) is not bool
                or not isinstance(hdmi_sink['edid_hex'], str)
                or not isinstance(hdmi_sink['basis'], str) or not hdmi_sink['basis']):
            raise ValueError('HDMI sink input requires explicit cable state, EDID bytes and a basis')
        try:
            edid = bytes.fromhex(hdmi_sink['edid_hex'])
        except ValueError as error:
            raise ValueError('HDMI EDID must be hexadecimal bytes') from error
        if not 128 <= len(edid) <= 512 or len(edid) % 128:
            raise ValueError('HDMI EDID must contain one to four whole 128-byte blocks')
        hdmi_sink_options = dict(connected=hdmi_sink['connected'], edid=list(edid))
    if (clock_seconds_2000 is not None and
            (type(clock_seconds_2000) is not int or not 0 <= clock_seconds_2000 < 0x5fee6600)):
        raise ValueError('RTC boot time must be seconds since 2000-01-01 and before the firmware limit')
    if firmware_profile is not None and not isinstance(firmware_profile,ResolvedProfile):
        raise TypeError('Boot firmware_profile must be an explicitly resolved ResolvedProfile')
    profile=resolve('x70-110') if firmware_profile is None else firmware_profile
    gpu_timing = display_timing = None
    if timing_profile is not None:
        source = timing_profile.get('source', {})
        if (timing_profile.get('schema') != 'fujimod-timing-profile/1'
                or timing_profile.get('body') != profile.board['id']
                or source.get('firmware', profile.firmware_id) != profile.firmware_id
                or ('firmware_sha256' in source and source['firmware_sha256'] != profile.manifest['source_sha256'])):
            raise ValueError('Timing profile schema, body or firmware mismatch')
        models = {'vector-gpu': 'GraphicsAccelerator', 'display-timing': 'DisplayTiming'}
        available = {node['kind'] for node in profile.board['devices']}
        tables = timing_profile['devices']
        if not tables or any(models.get(kind) not in available for kind in tables):
            raise ValueError('Unsupported timing profile devices for this board')
        if any(not isinstance(table, dict) or not table for table in tables.values()):
            raise ValueError('Expected nonempty timing costs')
        gpu_timing = tables.get('vector-gpu')
        display_timing = tables.get('display-timing')
    if profile.soc.get('runtime_abi') == 'c5931-arm926-v1':
        from tools.emulator.prepare.c5931 import C5931Board
        return C5931Board(**factory_options)
    from .boards.wiring import select_models
    profile=select_models(profile,{'lens_response_profile':lens_response_profile, 'audio_input_profile':audio_input_profile})
    if (lens_response_profile is not None and
            not any(node['kind']=='LensEndpoint' for node in profile.board['devices'])):
        raise ValueError('Selected lens controller does not accept transaction-fixture response profiles')
    if profile.board.get('execution_scope')=='isolated-driver':
        raise ValueError('Driver-only profile cannot construct a boot board')
    if ('persistent_inputs' not in profile.firmware and
            (storage_profile in ('captured','browser') or mcu_profile is not None or user_journals is not None or settings=='owner')):
        raise ValueError('Selected captured fixtures differ from the resolved firmware; use explicit sibling backing')
    selected_storage = nand_selection(factory_options)
    settings_layout = None
    if selected_storage in ('settings', 'profile'):
        from .boards.browser_media import _layout
        settings_layout = _layout(profile.firmware_id)
        camera_settings, applied = _settings_storage_defaults(
            settings_layout, selected_storage, camera_settings)
        if applied:
            factory_options.update(camera_settings=camera_settings)
    board=RuntimeBoard(entry=entry,quantum=quantum,profile=profile,cache_instructions=cache_instructions,
                instructions_per_tick=instructions_per_tick)
    if type(discovery) is not bool:
        raise TypeError('discovery must be an explicit boolean')
    if type(discovery_continue_refusals) is not bool:
        raise TypeError('discovery_continue_refusals must be an explicit boolean')
    if discovery_continue_refusals and not discovery:
        raise ValueError('Continuing modeled refusals requires discovery on the shared runtime')
    board.discovery_continue_refusals = discovery_continue_refusals
    if discovery:
        board.discovery = True
        board.mmio_policy = 'discovery'
        from tools.emulator.prepare.exr2 import DiscoverySession
        board.discovery_runtime = DiscoverySession(board)
    if profile.firmware_id != 'x70-110':
        board.firmware_id = profile.firmware_id
        board.viewer_abi = profile.firmware.get('viewer_abi', profile.firmware_id)
    board._factory_options=factory_options
    from .boards.firmware_contracts import validate as validate_firmware_contracts
    validate_firmware_contracts(profile, discovery=getattr(board, 'discovery_runtime', None))
    runtime_board = board
    board = runtime_board.device_services
    gpio_profile=dict(profile.board['inputs']['gpio'])
    gpio_profile['gpio_inputs']={int(k):v for k,v in gpio_profile['gpio_inputs'].items()}
    if not isinstance(initial_gpio, (list, tuple)):
        raise ValueError('Initial GPIO inputs must be a sequence of declared external levels')
    seen_initial_pins = set()
    for row in initial_gpio:
        if (not isinstance(row, dict) or set(row) != {'port','pin','level','basis'}
                or any(type(row[key]) is not int or not 0 <= row[key] < 16
                       for key in ('port','pin'))
                or type(row['level']) is not int or row['level'] not in (0,1)
                or not isinstance(row['basis'], str) or not row['basis']):
            raise ValueError('Initial GPIO input requires a binary level and declared basis')
        pin = row['port'], row['pin']
        if pin in seen_initial_pins:
            raise ValueError('Initial GPIO input repeats a pin')
        seen_initial_pins.add(pin)
        value = gpio_profile['gpio_inputs'].get(row['port'], 0)
        gpio_profile['gpio_inputs'][row['port']] = (value & ~(1 << row['pin'])
            | row['level'] << row['pin'])
    from .boards.service_parameters import service_parameters
    service=service_parameters(profile)
    if profile.board['inputs']['usb_connected'] is not False and 'usb' not in service:
        raise ValueError('USB-connected profile requires its explicit endpoint binding')
    if 'control_bus0' in service and control_bus_profile is not None:
        raise ValueError('Profile-selected control bus cannot be overridden by another reply profile')
    if 'control_bus1' in service and secondary_bus_profile is not None:
        # The body declares its secondary-bus replies with the cable attached;
        # a run may keep the stock disconnected profile while no cable is.
        if profile.board['inputs']['usb_connected'] is True:
            raise ValueError('Profile-selected secondary bus cannot be overridden while the USB cable is connected')
        service.pop('control_bus1')
    if 'display_timing' in service and (display_frame_ticks is not None or phase_profile!='bit16'):
        raise ValueError('Profile-selected display timing cannot be overridden by another clock profile')
    body_counter_profile = profile.board.get('counter_input_profile')
    if body_counter_profile is not None:
        if counter_input_profile not in (None, body_counter_profile):
            raise ValueError('Body-wired lens feedback cannot be replaced by another counter input')
        counter_input_profile = body_counter_profile
    power_profile=dict(profile.board['inputs']['power'])
    power_profile['adc_samples']=tuple(power_profile['adc_samples'])
    power_profile['packet']=bytes.fromhex(profile.board['inputs']['mcu_packet_hex'])
    if selected_storage in ('settings', 'profile'):
        # Requested settings include the profile header the power controller keeps.
        from fujimod._native.emulator import settings_header
        header = settings_header(json.dumps(settings_layout), profile.flash_storage,
                                 dict(camera_settings or {}))
        if header is not None:
            power_profile['packet'] = bytes(header)
    if profile.board['inputs']['usb_connected'] is True:
        power_profile['usb_connected']=True
    if spi0_input_profile is not None:
        absent=absent_hot_shoe_flash_profile()
        if spi0_input_profile!=absent['spi0_input_profile']:
            raise ValueError('Unknown SPI0 input profile')
        power_profile.update(absent)
    captured=None
    if mcu_profile is not None or settings=='owner':
        if mcu_profile not in (None,'captured-backup'):
            raise ValueError('Unknown MCU input profile')
        if settings == 'owner':
            from fujimod._native.emulator import persistent_packet
            catalog = thaw(profile.firmware['persistent_inputs'])
            selected = nand_selection(factory_options)
            captured = dict(packet=bytes(persistent_packet(json.dumps(nand_definition(catalog)), selected,
                nand_assets(profile, catalog, selected))), profile_name=selected, provenance=selected)
        else:
            from .captured_mcu_profile import captured_mcu_profile
            captured=captured_mcu_profile()
        power_profile.update(packet=captured['packet'],profile_name=captured['profile_name'])
    from .boards.control_bus_parameters import body_chips
    from .control_bus_contracts import ControlBusReplies
    from .secondary_control_bus_contracts import DEFAULT_REPLIES as secondary_replies
    bus0_chips = body_chips(profile, 0)
    bus0_addresses = {row.address for row in bus0_chips}
    bus_defaults = dict(endpoints=bus0_chips, replies=ControlBusReplies(
        sensor_address=0x1c if 0x1c in bus0_addresses else None,
        prefix_address=0x55 if 0x55 in bus0_addresses else None))
    touch_input = profile.board.get('touch_input')
    if touch_input is not None and runtime_board is not None:
        bus_defaults['touch'] = dict(touch_input)
        if 'control_bus0' in service:
            service['control_bus0']['touch'] = dict(touch_input)
    board.record('H.264 backend selected', backend=video_encoder_backend)
    controls=power=lens=None
    homing=None
    from tools.emulator.prepare.core_devices import (graphics as native_graphics, usb as native_usb,
        lz as native_lz, memory_dma as native_memory_dma, image_scaler as native_image_scaler,
        avc_codec as native_avc_codec, image_transfer as native_image_transfer)
    from tools.emulator.prepare.control_bus import primary as native_i2c0, secondary as native_i2c1
    from tools.emulator.prepare.serial_parts import bridge_node as native_bridge, selected_inputs as native_serial_inputs
    from tools.emulator.prepare.reference_profiles import interrupt_output
    builders={
        'PowerDevices': lambda **refs: PowerInputs(board,
            clock_seconds_2000=clock_seconds_2000,**power_profile),
        'BootControls': lambda **refs: BootInputs(board, **gpio_profile),
        'KernelInterrupts': lambda **refs: InterruptConnections(runtime_board,irq_tie_profile),
        'FujiDecompressor': lambda **refs: (native_lz(movrsz_profile=movrsz_profile,
            movrsz_ticks=movrsz_ticks)),
        'LoaderMemoryDMA': lambda **refs: (native_memory_dma()),
        'SerialAudioDMA': lambda **refs: serial_audio_dma(len(board.ram)),
        'ImageCombination': lambda **refs: image_combination(arithmetic='packed_image_unmeasured'),
        'NandController': lambda **refs: nand_node(),
        'ImageScaler': lambda **refs: native_image_scaler(),
        'ImageTransferControl': lambda **refs: native_image_transfer(),
        'AvcCodecControl': lambda **refs: native_avc_codec(backend=video_encoder_backend),
        'JPEGEncodeControl': lambda **refs: JPEGEncodeControl(board,profile=JPEG_ENCODE_PROFILE,completion_ticks=1000),
        'JPEGDecodeControl': lambda **refs: JPEGDecodeControl(board,profile=JPEG_DECODE_PROFILE),
        'PrefilterControl': lambda **refs: PrefilterControl(board,profile=RAW_PROCESSING_PROFILE),
        'RawStatisticsControl': lambda **refs: RawStatisticsControl(board,profile=RAW_PROCESSING_PROFILE),
        'X70StillISPControl': lambda **refs: X70StillISPControl(board,profile=STILL_ISP_PROFILE),
        'ImageWarpControl': lambda **refs: ImageWarpControl(board,profile=IMAGE_WARP_PROFILE),
        'ApproximateJPEGEncodeControl': lambda **refs: ApproximateJPEGEncodeControl(board,profile=JPEG_APPROXIMATION_PROFILE,**refs),
        'X70SensorCaptureDMA': lambda **refs: X70SensorCaptureDMA(board,profile=SENSOR_CAPTURE_PROFILE,
            **profile.board['sensor_capture'],**refs),
        'LensRegisterMotor': lambda **refs: LensRegisterMotor(board,profile=LENS_REGISTER_PROFILE,**refs),
        'PulseTimerControl': lambda **refs: PulseTimerControl(board,profile=PULSE_REGISTER_PROFILE,**refs),
        'RawConversionRegisters': lambda **refs: RawConversionRegisters(board,profile=RAW_CONVERSION_PROFILE),
        'WindowAnalysisControl': lambda **refs: WindowAnalysisControl(board,**service['window_analysis']),
        'USBControl': lambda **refs: (native_usb(len(board.ram), endpoint_contract=service.get('usb'))),
        'SerialAudioControlRegisters': lambda **refs: SerialAudioControlRegisters(board),
        'SerialAudioTransferControlRegisters': lambda **refs: SerialAudioTransferControlRegisters(board),
        'SerialAudioReceiveSource': lambda **refs: serial_audio_duplex(len(board.ram)),
        'SerialAudioTransmitSink': lambda **refs: serial_audio_transmitter(len(board.ram)),
        'PulseOutputs': lambda **refs: PulseOutputs(board,counter_input_profile=counter_input_profile,timer_profile=pulse_timer_profile,**service.get('pulse_inputs',{})),
        'MixedWidthLensController': lambda **refs: MixedWidthLensController(board, **refs,**service.get('lens_motion',{})),
        'QuadratureCounters': lambda **refs: QuadratureCounters(board, **refs),
        'LensBridge': lambda **refs: (native_bridge(runtime_board.profile)),
        'ThreeByteLensController': lambda **refs: ThreeByteLensController(board, **refs,**service.get('lens_motion',{})),
        'ThreeByteDCZoomLensController': lambda **refs: ThreeByteDCZoomLensController(board, **refs,**service.get('lens_motion',{})),
        'PulseInputCapture': lambda **refs: PulseInputCapture(board, **refs),
        'BankedLensController': lambda **refs: BankedLensController(board, **refs),
        'LensEndpoint': lambda **refs: LensEndpoint(board,response_profile=lens_response_profile,response_ticks=lens_response_ticks,
                                   homing_fixture=homing,**refs),
        'WordStabilizer': lambda **refs: WordStabilizer(board,**service['stabilizer']),
        'SPI1SerialBus': lambda **refs: native_serial_inputs(profile),
        'SPI2Serial': lambda **refs: SPI2Serial(board,endpoint=refs['endpoint'], **getattr(refs['endpoint'], 'spi_transport', {})),
        'ControlBus': lambda **refs: (native_i2c0(**service.get('control_bus0',dict(profile=control_bus_profile, **bus_defaults)))),
        'SecondaryControlBus': lambda **refs: (native_i2c1(usb_connected=refs['power'].usb_connected,
            **service.get('control_bus1',dict(profile=secondary_bus_profile, endpoints=body_chips(profile, 1), replies=secondary_replies)))),
        'FE80Control': lambda **refs: (NativeNode('companion', dict(kind='companion', options={}),
            ((0xfe318000,0xfe319000),(0xfe3b0000,0xfe3b1000),
             (0xfe80c000,0xfe80d000),(0xfe80d000,0xfe80e000)))),
        'InputProcessingControl': lambda **refs: InputProcessingControl(board,command_profile=input_processing_profile,phase_profile=input_phase_profile,
                                        event_profile=input_event_profile,event_ticks=input_event_ticks,**service.get('input_processing',{})),
        'InputAuxiliaryControl': lambda **refs: InputAuxiliaryControl(board,control_profile=auxiliary_control_profile,control_ticks=auxiliary_control_ticks),
        'ProducerControl': lambda **refs: ProducerControl(board,stop_profile=producer_stop_profile,stop_ticks=producer_stop_ticks,
        data_profile=producer_data_profile,
        data_ticks=producer_data_ticks,ack_ticks=producer_ack_ticks),
        'ImageParameterControl': lambda **refs: ImageParameterControl(board),
        'ImageWorkControl': lambda **refs: ImageWorkControl(board,stop_profile=image_work_stop_profile,stop_ticks=image_work_stop_ticks,
        data_profile=image_work_data_profile,data_ticks=image_work_data_ticks),
        'FaceAnalysisControl': lambda **refs: FaceAnalysisControl(board,stop_profile=face_stop_profile),
        'AFExtractionControl': lambda **refs: AFExtractionControl(board,profile=(af_extraction_profile if af_extraction_profile is not None
            else profile.board['af_extraction']['profile']),
            data_ticks=af_extraction_ticks,stop_ticks=af_extraction_stop_ticks),
        'HDMISink': lambda **refs: (NativeNode('hdmisink',
            dict(kind='hdmi-sink', options=hdmi_sink_options), ())),
        'HDMIStartup': lambda sink, **refs: (NativeNode('hdmi',
            dict(kind='hdmi', options={}, sink=sink.name,
                 hot_plug=interrupt_output(profile.soc, 'hdmi-1', 'hot-plug')),
            ((0xfff68000,0xfff69000),(0xfff76000,0xfff77000),(0xfff77000,0xfff78000)),
            (sink.name,))),
        'OutputControl': lambda **refs: OutputControl(board),
        'GraphicsAccelerator': lambda **refs: native_graphics(len(board.ram),copy_profile=copy_profile,
                                                              clear_profile=clear_profile,timing=gpu_timing),
        'DisplayScanout': lambda **refs: native_scanout(len(board.ram),
            graphics_profile=graphics_profile,backdrop_profile=backdrop_profile,
            rectangle_profile=None if rectangle_profile is None else rectangle_profile.value),
        'DisplayTiming': lambda **refs: (runtime_board.display_timing_node(service.get('display_timing',
                                     {'frame_period_ticks':DISPLAY_FRAME_TICKS if display_frame_ticks is None else display_frame_ticks,'phase_profile':phase_profile}), timing=display_timing)),
        'DisplayFormatter': lambda **refs: DisplayFormatter(board),
        'SataHost': lambda **refs: sata_host(),
    }
    from tools.emulator.prepare.storage_factory import card_bridge, sata_node
    bridge = card_bridge(profile.board.get('construction'))
    bridge_slot = None

    def sata_host():
        if bridge is not None and sd_card_profile is not None and bridge_slot is None:
            raise ValueError('The SATA card bridge must follow the boot controls that drive its slot')
        return sata_node(profile.board['construction'], bridge_slot)

    def after_attach(kind, device):
        nonlocal controls, power, lens, homing, bridge_slot
        if kind=='BootControls':
            controls=device
            if sd_card_profile is not None:
                contacts = profile.board['sd_card_contacts']
                from tools.emulator.prepare.storage_factory import card_node, card_slot
                runtime_board._storage_files = sd_card_files
                slot = card_slot(controls, contacts, sectors=sd_card_sectors,
                    present=sd_card_present, geometry=sd_card_format, files=sd_card_files,
                    max_dirty_sectors=sd_card_max_dirty_sectors)
                if bridge is not None:
                    # The slot sits behind the card bridge on the SATA link.
                    if sd_card_initialization_fault is not None or sd_card_latency is not None:
                        raise ValueError('The SATA card bridge models no SD initialization faults or latency')
                    bridge_slot = slot
                else:
                    board.attach(card_node(slot, transfer_ticks=sd_card_transfer_ticks,
                        ram_bytes=len(board.ram), initialization_fault=sd_card_initialization_fault,
                        latency=sd_card_latency))
            if wifi_sdio_profile is not None:
                from tools.emulator.prepare.storage_factory import sdio_node
                sdio_inputs = (profile.firmware_inputs or {}).get('sdio_inputs', {})
                board.attach(sdio_node(wifi_sdio_profile, transfer_ticks=wifi_sdio_transfer_ticks,
                                       ram_bytes=len(board.ram),
                                       firmware_bytes=sdio_inputs.get('firmware_bytes'),
                                       access_point=access_point,
                                       capability_reply=capability_reply))
        elif kind=='KernelInterrupts':
            board.interrupts=device
        elif kind=='SerialAudioControlRegisters' and entry=='loader':
            # X70's transfer driver reads/writes TransferBankRegisters.control
            # at +0x0c. Keep this bounded driver-backed register overlay on
            # the loader boot path; the established ROM benchmark does not
            # select this additional input. It does not model FIFO/audio output.
            from .audio_transfer_control import arm as arm_audio_transfer
            arm_audio_transfer(device)
        elif kind=='NandController':
            board.nand=device
        elif kind=='LoaderMemoryDMA':
            if captured is not None:
                board.record('Captured MCU RAM packet used as inferred input',profile=captured['provenance'])
        elif kind=='PowerDevices':
            power=device
        elif kind=='PulseOutputs':
            if lens_response_profile==HOMING_PROFILE:
                if counter_input_profile!=PulseOutputs.COUNTER_LENS_PROFILE:
                    raise ValueError('Full lens startup requires the named lens feedback counter profile')
                homing=board.attach(LensHomingFixture(board,response_ticks=lens_response_ticks))
        elif kind=='LensEndpoint':
            lens=device
        elif kind=='DisplayTiming':
            board.display_timing=device
        elif kind=='DisplayFormatter':
            board.display_formatter=device
    board.connection_profile = thaw(profile.board.get('connections', ()))
    instances={}
    from tools.emulator.prepare.capture import builders as capture_builders
    from tools.emulator.prepare.liveview import builders as liveview_builders
    builders.update(capture_builders(raw_readback_ticks=raw_readback_ticks))
    builders.update(liveview_builders(factory_options | dict(
        image_work_stop_ticks=image_work_stop_ticks, image_work_data_ticks=image_work_data_ticks,
        producer_data_ticks=producer_data_ticks, producer_ack_ticks=producer_ack_ticks,
        producer_stop_ticks=producer_stop_ticks, histogram_profile=histogram_profile,
        af_extraction_profile=af_extraction_profile, af_extraction_ticks=af_extraction_ticks,
        af_extraction_stop_ticks=af_extraction_stop_ticks), service, profile))
    wire_graph(board, profile.board, builders, after_attach, instances=instances, entry=entry)
    if sensor_frame_clock is not None:
        from tools.emulator.prepare.capture import SensorSource
        sensor = profile.board.get('sensor_capture')
        input_controller = instances.get('inputprocessingcontrol')
        if sensor is None or input_controller is None:
            raise ValueError('Sensor frames require native input and sensor geometry')
        board.attach(SensorSource(input_controller, sensor['width'], sensor['height'],
                                  sensor['period_ticks'], sensor['dma_ticks'], sensor_frame_clock))
    if jpeg_decode_profile is not None:
        board.attach(JPEGDecodeControl(board, profile=jpeg_decode_profile))
    if settings not in (None,'default','owner'):
        raise ValueError('Settings must be default or owner')
    if settings=='owner' and (storage_profile not in ('captured','browser') or user_journals not in (None,'restored') or mcu_profile not in (None,'captured-backup')):
        raise ValueError('Owner settings require captured storage and compatible journals/MCU inputs')
    runtime_board.finish()
    return runtime_board

