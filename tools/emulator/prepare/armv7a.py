"""Rust-owned application-profile execution, selected by the checked SoC ABI."""
from collections.abc import Mapping
import hashlib
import json
import os
from pathlib import Path
import weakref
import fujimod._native as native_extension
from fujimod._native.emulator import Board
from fujimod.emulator.processor import Processor
from fujimod.emulator import registers
from fujimod.emulator.board import xp4_byte_i2c_definition
from emulator.boards.profile import number, checked_bytes, thaw
from tools.emulator.prepare.card import normalize_files, normalize_preload_files
from tools.emulator.prepare.storage_factory import subtract
from tools.emulator.prepare.xp4_serial_flash import serial_flash_options
from tools.emulator.prepare import catalog_blocks
from tools import catalog_records


def row(obj, names):
    return {key: getattr(obj, key) for key in names}


def profile_storage(profile, header_base, requested):
    """The installed update with the stock user-profile journal records placed
    in its NOR settings stores, and the sixteen-byte profile header as
    `(position, value)` pairs from `header_base`, built from the firmware's
    catalog settings layout. Positions are sub-CPU registers, or byte offsets
    into the loader handoff block when the layout declares `loader_offset`.
    """
    from emulator.boards.browser_media import _layout
    layout = _layout(profile.firmware_id)
    if layout.get('bank') is not None or layout.get('profile') is None:
        raise ValueError('ARMv7-A user profiles require a located profile without a settings bank')
    unknown = sorted(set(requested) - set(layout['settings']))
    if unknown:
        raise ValueError(f'{profile.firmware_id} has no located setting {", ".join(unknown)}')
    header, records = native_extension.emulator.settings_profile(
        json.dumps(layout), profile.flash_storage, dict(requested))
    records = [(block << 16, data) for block, data in records]
    # The body's calibration and lens-registration records sit at declared flash offsets,
    # whichever way the user-profile header travels, so loader-handoff bodies use them too
    # (the X-Pro2 5.11 records live above the installed update).
    records += flash_calibration(profile)
    records += lens_registration(profile)
    image = bytearray(profile.flash_storage)
    for start, data in sorted(records):
        if start < len(image):
            raise ValueError('Profile record overlaps the installed update or another record')
        image += b'\xff' * (start - len(image)) + data
    return bytes(image), [(header_base + i, value) for i, value in enumerate(header)]


def lens_registration(profile):
    """The body's flash records of the attached lens, as profile records."""
    from tools.emulator.prepare.run_configuration import CONFIGURATION_ROOT, INPUT_ROOT
    registration = (profile.board.get('lens') or {}).get('registration')
    if registration is None:
        return []
    # Private checked captures live zstd-compressed under the private run-inputs
    # root beside the run configuration that declares them; FujiMod's published
    # assets are uncompressed under the configuration root. Both may use one asset
    # name for different records, so the declared identity selects the file.
    name = registration['asset']
    selection = getattr(profile, 'run_selection', None)
    published = Path(profile.root) / CONFIGURATION_ROOT / 'assets' / (name + '.bin')
    candidates = [published.read_bytes] if published.exists() else []
    if selection is not None:
        private = Path(profile.root) / INPUT_ROOT / selection.id / 'assets' / (name + '.bin.zst')
        if private.exists():
            from compression import zstd
            candidates.insert(0, lambda: zstd.decompress(private.read_bytes()))
    if not candidates:
        raise FileNotFoundError('Lens registration asset is missing: ' + name)
    size = sum(size for _, size in registration['regions'])
    raw = next((data for data in (read() for read in candidates)
                if len(data) == size and hashlib.sha256(data).hexdigest() == registration['sha256']), None)
    if raw is None:
        raise ValueError('Lens registration asset identity differs')
    records, at = [], 0
    for start, size in registration['regions']:
        records.append((start, raw[at:at + size]))
        at += size
    return records


def flash_calibration(profile):
    """The body's declared calibration records, as (flash offset, bytes)."""
    calibration = profile.board.get('flash_calibration')
    if calibration is None:
        return []
    return [(record['flash'], bytes.fromhex(record['data'])) for record in calibration['records']]


def jpeg_encoder(soc, overrides=()):
    """The JPEG encoder board option from the SoC's catalog entry."""
    entry = next(row for row in catalog_blocks.with_device(soc, 'jpeg_codec', overrides)
                 if 'decoder' not in row.id)
    memory_type = catalog_blocks.block(soc, entry.device['memory_type_block_id'], overrides)
    return dict(base=number(entry.base), irq=entry.interrupt(), run_ticks=entry.device['run_ticks'],
                destination_high=number(memory_type.base))


def jpeg_decoder(soc, overrides=()):
    """The JPEG decoder board option, when the SoC's catalog declares one (playback needs it)."""
    entry = next((row for row in catalog_blocks.with_device(soc, 'jpeg_codec', overrides)
                  if 'decoder' in row.id), None)
    if entry is None:
        return None
    return dict(base=number(entry.base), irq=entry.interrupt(), run_ticks=entry.device['run_ticks'])


def still_engines(soc, overrides=(), develop=False, file_site=None):
    """The declared still-processing engines, from the catalog blocks that own them.

    `develop` (a declared `xp4_still_develop` on the modelled still path): RECC develops the picture the sensor
    read-out recorded through the colour pages the firmware programs, and RESZ scales the result. `file_site`, the
    declaration's X-Trans site of a RAW read back from a RAF (RAW CONVERSION), goes to the developing RECC."""
    rows = [dict(engine=row.device['engine'], base=number(row.base), irq=row.interrupt(),
                 run_ticks=row.device['run_ticks'])
            for row in catalog_blocks.with_device(soc, 'still_engine', overrides)]
    for row in rows if develop else ():
        if row['engine'] == 'recc':
            # The read-out writes the scene through the sensor's own colour gains (green strongest, as raw), and
            # the white-balance gains the firmware programs apply as the absolute factors they are.
            row.update(raw_from_sensor=True, firmware_color=True, firmware_chroma_matrix=True,
                       firmware_luma_bands=True, firmware_lut=True, firmware_tone_gain=True, firmware_lens_shading=True,
                       firmware_hue_window=True, firmware_shared_stage=True, firmware_absolute_gains=True)
            if file_site is not None:
                row['file_raw_site'] = list(file_site)
        if row['engine'] == 'resz':
            # Scales its pictures, with the lens distortion correction of its radial table.
            row.update(compute=True, lens_distortion=True)
    return rows


def still_develop(board):
    """The declared still develop when the host selects the modelled still path (`XT5_STILL_PATH=real`), else None.

    The full-height sensor frame is then the board's picture (the camera description's `picture`; colour bars
    when it shows none)."""
    declared = board.get('xp4_still_develop')
    if declared is None or os.environ.get('XT5_STILL_PATH') != 'real':
        return None
    scene = dict(optical_black=list(declared['optical_black']), min_lines=declared['min_lines'])
    # The body's own sensor colours, the samples its firmware counts in a statistics cell (live and
    # still), its exposure registers and its optical-black statistics level.
    for key in ('sensor_daylight', 'statistics_cell_samples', 'still_statistics_cell_samples',
                'sensor_exposure', 'optical_black_level'):
        if declared.get(key) is not None:
            scene[key] = _plain(declared[key])
    return scene


def _plain(value):
    """A catalog value (frozen mappings and tuples) as plain JSON types."""
    if isinstance(value, Mapping):
        return {k: _plain(v) for k, v in value.items()}
    if isinstance(value, (list, tuple)):
        return [_plain(v) for v in value]
    return value


def xp4_still_register_banks():
    """Unmodeled still-pipeline pages, excluding RECC's 0xfff86000 and 0xfff87000 parameter pages."""
    return [(0xfff88000, 0xfff8b000), (0xfff90000, 0xfff99000)]


def still_dsp(soc, overrides=()):
    """The still DSP host interface from the catalog block that owns it."""
    entry = catalog_blocks.device(soc, 'dsp', overrides)
    if entry is None:
        raise ValueError('The still DSP requires a declared processor block')
    return dict(irq=entry.interrupt(), run_ticks=entry.device['run_ticks'])


def filter_engine(soc, overrides=()):
    """The filter engine option from the catalog block that owns it."""
    entry = catalog_blocks.device(soc, 'filter_engine', overrides)
    if entry is None:
        raise ValueError('The filter engine requires a declared processor block')
    memory_types = catalog_blocks.block(soc, entry.device['memory_types_block_id'], overrides)
    return dict(base=number(entry.base), memory_types=number(memory_types.base),
                irq=entry.interrupt(), run_ticks=entry.device['run_ticks'])


def countdown_timers(soc, overrides=()):
    """The countdown timer bank's window and channel routes from its catalog block."""
    entry = catalog_blocks.device(soc, 'countdown_timer', overrides)
    if entry is None:
        raise ValueError('Countdown timers require a declared processor block')
    routes = [(int(row['output'].removeprefix('channel')), row['line']) for row in entry.interrupts]
    if sorted(channel for channel, _ in routes) != list(range(entry.device['channels'])):
        raise ValueError('The countdown timer block must route every channel once')
    return number(entry.base), routes


def usb_condition(soc, overrides=()):
    """The USB cable condition word's block, and the cable state a run declares."""
    entry = catalog_blocks.device(soc, 'usb_condition', overrides)
    if entry is None:
        raise ValueError('The USB condition word requires a declared processor block')
    return number(entry.base), False


def sd_clock_words(profile, overrides=()):
    """The SD interface clock halfwords: each host's layout word and the free-standing ones."""
    words = [(number(clock.base), number(clock.device['settle_ticks']))
             for clock in catalog_blocks.with_device(profile.soc, 'sd_host_clock', overrides)]
    hosts = catalog_blocks.with_device(profile.soc, 'sd_host', overrides)
    if hosts:
        settles = {number(host.device['clock_ticks']) for host in hosts}
        if len(settles) != 1:
            raise ValueError('XP4 SD hosts declare different clock settle times')
        settle = settles.pop()
        design = catalog_records.ip(profile.root, hosts[0].raw['ip'])
        offset = next(row['offset'] for row in design['registers'] if row['name'] == 'clock_control')
        words += [(number(host.base) + number(offset), settle) for host in hosts]
    return sorted(words)


def block_record(row):
    """A selected processor block as the plain record a discovery report carries."""
    return thaw(dict(row.raw, device=row.device))


def face_detector(soc):
    """The face detection engine board option from the SoC's catalog entry."""
    entry = catalog_blocks.device(soc, 'face_detection')
    if entry is None:
        raise ValueError('Face detection requires a declared processor block')
    return dict(base=number(entry.base), irq=entry.interrupt(), run_ticks=entry.device['run_ticks'])


def stabilizer_link_options(base, idle, link):
    """The native stabilizer link peer on the SPI controller at `base`: its GPIO wiring, declared boot delay and
    command replies (by integer id; an id not listed replies data 0). `idle` is the controller's input level while
    the peer is not selected."""
    pad = lambda p: dict(port=p['port'], pin=p['pin'])
    options = dict(base=base, idle=idle,
                   select=dict(pad(link['select']), active_high=link['select']['active_high']),
                   power=[pad(p) for p in link['power']], reset=pad(link['reset']), ready=pad(link['ready']),
                   boot_ticks=link['boot_ticks'],
                   replies={int(k): v for k, v in (link.get('replies') or {}).items()})
    if (loader := link.get('loader')) is not None:
        # Declared block transfers (a virtual loader peer); the native peer checks the values.
        options['loader'] = dict(
            block_bytes=loader['block_bytes'], read_command=loader['read_command'],
            write_commands=list(loader['write_commands']), busy_ticks=loader['busy_ticks'],
            boot_ticks=loader['boot_ticks'], erased=loader['erased'],
            read_regions={int(k): v for k, v in (loader.get('read_regions') or {}).items()})
    return options


def stepper_options(stepper):
    if stepper is None:
        return None
    return dict(
        port=number(stepper['port']), step_ticks=stepper['step_ticks'],
        motors=[dict(command=number(m['command']),
                     busy=None if m.get('busy') is None else tuple(m['busy']),
                     sensor=None if m.get('sensor') is None else tuple(m['sensor']))
                for m in stepper['motors']])


def byte_i2c_controllers(soc, overrides=()):
    """The processor's byte I2C controller blocks by bus number (block `byte-i2c-<bus>`)."""
    return {row.id.removeprefix('byte-i2c-'): row
            for row in catalog_blocks.with_device(soc, 'byte_i2c', overrides)}


def split_display_output_windows(outputs, timing):
    """Give timing banks their register pages without dropping output registers."""
    if timing is None:
        return outputs
    banks = set(timing[0])
    result = []
    for output in outputs:
        base, end = output['base'], output['base'] + output['size']
        inside = sorted(bank for bank in banks if base <= bank < end)
        if not inside:
            result.append(output)
            continue
        if base in inside:
            raise ValueError('Display timing overlaps output control registers')
        boundaries = sorted({base, end, *(edge for bank in inside for edge in (bank, bank + 0x1000))})
        pieces = []
        for start, stop in zip(boundaries, boundaries[1:]):
            if start in inside:
                continue
            pieces.append(dict(output, base=start, size=stop - start,
                               set_bits=[(base + offset - start, mask) for offset, mask in output['set_bits']
                                         if start <= base + offset < stop],
                               clear_bits=[(base + offset - start, mask) for offset, mask in output['clear_bits']
                                           if start <= base + offset < stop],
                               scanout=output['scanout'] if start == base else None,
                               handshake_ticks=output['handshake_ticks'] if start == base else None))
        if any(sum(len(piece[key]) for piece in pieces) != len(output[key])
               for key in ('set_bits', 'clear_bits')):
            raise ValueError('Display timing overlaps output status registers')
        result.extend(pieces)
    return result


def constructor_options(profile, *, discovery=False, storage_profile=None, camera_settings=None, declared_sd_cards=None):
    declared_rate = profile.soc.get('instructions_per_tick')
    default_rate = ((declared_rate['numerator'], declared_rate['denominator'])
                    if isinstance(declared_rate, dict) else (1, 1))
    rate = profile.board.get('execution_clock', {}).get('instructions_per_tick', default_rate)
    if (not isinstance(rate, (list, tuple)) or len(rate) != 2
            or any(type(v) is not int or not 1 <= v <= 1 << 32 for v in rate)
            or rate[0] < rate[1]):
        raise ValueError('A7 instruction throughput requires a positive ratio of at least one')
    rate = tuple(rate)
    entry_labels = profile.entry_labels
    overrides = profile.board.get('block_overrides', ())
    def model(name):
        return catalog_blocks.device(profile.soc, name, overrides)
    def models(name):
        return catalog_blocks.with_device(profile.soc, name, overrides)
    xpp = profile.soc['id'] == 'xpp'
    timer = model('interval_timer')
    requests = catalog_blocks.control_requests(profile.soc, overrides)
    serial_flash = model('serial_flash')
    storage = None if xpp else serial_flash
    chip = profile.board.get('serial_flash')
    flash_controller = serial_flash if xpp else None
    capture = profile.board.get('capture')
    dma = model('dma')
    pl330 = model('pl330')
    serial_ports = models('serial_port')
    sub_cpu = profile.board.get('sub_cpu')
    gauge = profile.board.get('battery_gauge')
    idle_serial = [number(p['port']) for p in profile.board.get('idle_serial_ports', [])]
    flash_input = profile.board.get('flash_aperture')
    spi_inputs = profile.board.get('spi_inputs', {})
    spi = {row.id.removeprefix('spi'): row for row in models('spi')}
    caches = profile.soc.get('cache_geometry')
    io_groups = model('io_groups')
    decompressor = model('decompressor')
    display_frames = next((row for row in models('display') if 'period_ticks' in row.device), None)
    display_outputs = [row for row in models('display')
                       if any(key in row.device for key in ('set_bits', 'clear_bits', 'scanout', 'handshake_ticks'))]
    display_outputs += models('display_output')
    display_outputs.sort(key=lambda row: (row.device.get('order') is None, row.device.get('order', 0)))
    imaging_control = model('imaging_control')
    pll_clocks = model('pll_clocks')
    pll_input = profile.board.get('pll_input')
    reset_gates = model('reset_gates')
    lens = profile.board.get('lens')
    shutter = profile.board.get('shutter')
    stabilizer_line = profile.board.get('stabilizer')
    key_lines = profile.board.get('key_lines')
    stepper = profile.board.get('stepper_driver')
    gpio_interrupts = profile.board.get('gpio_interrupts')
    imaging_frames = profile.board.get('imaging_frames')
    frame_period = lambda declared: declared if imaging_frames is None else imaging_frames['period_ticks']
    # The shared catalog declares a sensor read-out unit on the imaging control
    # page (offset +0xc0, interrupt 98, 2,605,440 ticks, starting on the first
    # frame of the frame sync after the start write). This board path wired the
    # page but not that unit until `imaging_readout` was added, so a started
    # read-out could be accepted without any completion or interrupt.
    imaging_readout_mode = profile.board.get('imaging_readout')
    imaging_readout = (imaging_control.device.get('readout')
                       if imaging_control is not None and imaging_readout_mode else None)
    # Each X-Processor Pro SD channel with a declared card, by its host base.
    xpp_sd_cards = {number(card['host_base']): card['card'] for card in profile.board.get('sd_cards') or []}
    xpp_sd_hosts = [(sd, xpp_sd_cards[number(sd.base)]) for sd in models('xpp_sd')
                    if number(sd.base) in xpp_sd_cards]
    xpp_i2c = models('i2c')
    i2c_parts = profile.board.get('i2c_parts') or []
    # The controllers the body wires to its byte I2C peers, as FujiMod's XP4 catalog builds them.
    byte_i2c = xp4_byte_i2c_definition(thaw(profile.soc), thaw(profile.board))
    dram_controller = model('dram_controller')
    power_control = model('power_control')
    dram_alias = profile.soc.get('dram_alias')
    xpp_usb = model('xpp_usb')
    usb_cable = profile.board.get('usb_cable')
    if usb_cable is None:
        xpp_usb = None
    elif xpp_usb is None:
        raise ValueError('USB cable input requires a declared controller')
    dram_refresh = profile.board.get('dram_refresh')
    frame_sync = model('frame_sync')
    hdmi_tx = model('hdmi_tx')
    statistics = model('imaging_statistics')
    zone_statistics = profile.board.get('zone_statistics')
    live_view_image = profile.board.get('live_view_image')
    face = model('face_detection')
    bits = lambda b: None if b is None else (b['offset'], b['mask'])
    register_blocks = sorted(models('register_block'),
                             key=lambda row: (row.device.get('order') is None, row.device.get('order', 0)))
    lcdc = [row for row in models('display') if 'pixel_clock_ticks' in row.device]
    movdc = models('movdc')
    frame_input = profile.board.get('processed_frame_input')
    dmp = model('dmp')
    command = model('sensor_command')
    receiver = model('imaging_receiver')
    imaging_buffer = model('imaging_input_buffer')
    sensor_input = profile.board.get('sensor_input')
    adc = model('adc')
    adc_input = profile.board.get('adc_input')
    sd_clock_blocks = models('sd_host_clock')
    sd_cards = {number(card['host_base']): card['card'] for card in profile.board.get('sd_cards') or []}
    # A card declared with `present: false` leaves its host's slot empty at power-on (FujiMod's
    # `card_absent`); its geometry is the card a run would put in.
    empty_slots = {number(card['host_base']) for card in profile.board.get('sd_cards') or []
                   if card.get('present') is False}
    # A declared host owns its page, its clock halfword included.
    sd_hosts = [host for host in models('sd_host') if number(host.base) in sd_cards]
    sd_host_pages = {number(host.base) for host in sd_hosts}
    sd_clocks = sd_clock_words(profile, overrides)
    usb = model('usb')
    usb_input = profile.board.get('usb_input')
    phy = model('usb_phy')
    phy_input = profile.board.get('usb_phy_input')
    gpio = model('gpio')
    gpio_input = profile.board.get('gpio_input')
    temperature = next((row for row in models('adc') if row.id == 'temperature'), None)
    temperature_input = profile.board.get('temperature_input')
    power = next(((port, pin['power_registers']) for port,pin in spi_inputs.items() if 'power_registers' in pin), None)
    checksum_power = next(((port, pin['power_checksum_registers']) for port,pin in spi_inputs.items()
                           if 'power_checksum_registers' in pin), None)
    checksum_power_alarm = None if checksum_power is None else checksum_power[1].get('alarm')
    stabilizer = next(((port, pin['stabilizer_link']) for port, pin in spi_inputs.items()
                       if 'stabilizer_link' in pin), None)

    if (adc is None) != (adc_input is None):
        raise ValueError('XP4 ADC controller requires its explicit external inputs')
    if usb_input is None:
        usb = None
    elif usb is None:
        raise ValueError('XP4 USB input requires a declared controller')
    if phy_input is None:
        phy = None
    elif phy is None:
        raise ValueError('XP4 USB PHY input requires a declared PHY')
    if set(spi) != set(spi_inputs):
        raise ValueError('XP4 SPI controller and explicit MISO input must be selected together')
    if (storage is None) != (chip is None):
        raise ValueError('XP4 serial-flash controller and explicit chip input must be selected together')
    if (flash_controller is None) != (flash_input is None) or (flash_controller is None) != (pl330 is None):
        raise ValueError('X-Processor Pro flash controller, PL330 and explicit flash input must be selected together')
    selected_flash = chip if chip is not None else flash_input
    user_profile = storage_profile == 'profile'
    profile_power_register = None
    if user_profile:
        from emulator.boards.browser_media import _layout
        layout = _layout(profile.firmware_id)
        if (selected_flash is None or selected_flash['contents'] != 'registered-update'
                or layout.get('profile') is None):
            raise ValueError('ARMv7-A user profiles require the registered update and a located profile')
        profile_power_register = layout['profile'].get('power_register')
        if profile_power_register is not None and (checksum_power is None or sub_cpu is not None):
            raise ValueError('Profile header requires the declared checksum SPI power controller')
        if (sub_cpu is not None and 'profile_header' not in sub_cpu
                and layout['profile'].get('loader_offset') is None):
            raise ValueError('ARMv7-A user profiles require a sub-CPU or loader profile header')
    elif storage_profile is not None and (selected_flash is None or storage_profile != selected_flash['contents']):
        raise ValueError('ARMv7-A storage selection differs from the checked body input')
    elif camera_settings:
        raise ValueError('Camera settings require the user-profile storage selection')
    storage_image = None if selected_flash is None else profile.flash_storage
    sub_cpu_registers = [] if sub_cpu is None else [(r['register'], r['value']) for r in sub_cpu['registers']]
    if user_profile:
        requested = camera_settings or {}
        sub_cpu = profile.board.get('sub_cpu')
        if sub_cpu is not None and 'profile_header' in sub_cpu:
            storage_image, header = profile_storage(profile, number(sub_cpu['profile_header']), requested)
            sub_cpu_registers += header
        else:
            storage_image, header = profile_storage(profile, number(layout['profile']['loader_offset']), requested)
        if profile_power_register is not None:
            port, device = checksum_power
            device = thaw(device)
            packet = bytes(value for _, value in header)
            for i in range(0, len(packet), 2):
                register = profile_power_register + i // 2
                if str(register) not in device['inputs']:
                    raise ValueError('Profile header register is absent from the power input')
                device['inputs'][str(register)] = int.from_bytes(packet[i:i + 2], 'little')
            checksum_power = port, device
            spi_inputs = {**spi_inputs, port: {**spi_inputs[port], 'power_checksum_registers': device}}
    backend = dict(name='rust-unicorn-armv7a', cpu_model='Cortex-A7',
                         cores=profile.soc['cores'], unicorn_linkage='static',
                         unicorn_abi=native_extension.emulator.UNICORN_ABI,
                         extension_sha256=hashlib.sha256(
                             Path(native_extension.__file__).read_bytes()).hexdigest(),
                         mmu='UC_TLB_CPU', instructions_per_tick=list(rate))
    if selected_flash is not None:
        backend['storage_input'] = thaw(dict(selected_flash, size=len(profile.flash_storage),
                                                 sha256=hashlib.sha256(profile.flash_storage).hexdigest()))
    if user_profile:
        backend['storage_input'].update(profile=dict(
            requested=dict(requested), size=len(storage_image), sha256=hashlib.sha256(storage_image).hexdigest(),
            header=bytes(value for _, value in header).hex(), header_position=header[0][0]))
    if spi_inputs:
        backend['spi_inputs'] = thaw(spi_inputs)
    if caches is not None:
        backend['cache_geometry'] = thaw(caches)
    if lcdc:
        backend['lcdc'] = [block_record(row) for row in lcdc]
    if movdc:
        backend['movdc'] = [block_record(row) for row in movdc]
        backend['processed_frame_input'] = thaw(frame_input)
    if temperature_input is not None:
        backend['temperature_input'] = thaw(temperature_input)
    if gpio_input is not None:
        backend['gpio_input'] = thaw(gpio_input)
    if pll_input is not None:
        backend['pll_input'] = thaw(pll_input)
    if adc is not None:
        backend['adc_input'] = thaw(adc_input)
    if sd_clock_blocks is not None:
        backend['sd_host_clocks'] = [block_record(row) for row in sd_clock_blocks]
    if usb is not None:
        backend['usb'] = block_record(usb)
        backend['usb_input'] = thaw(usb_input)
    if phy is not None:
        backend['usb_phy'] = block_record(phy)
        backend['usb_phy_input'] = thaw(phy_input)
    if dmp is not None:
        backend['dmp'] = block_record(dmp)
    if sensor_input is not None:
        backend['sensor_input'] = thaw(sensor_input)
    display_timing = (None if display_frames is None or 'timing' not in display_frames.device else
                      (list(display_frames.device['timing']['bases']),
                       display_frames.device['timing']['stop_ticks']))
    display_output_options = [dict(base=number(o.base), size=number(o.size),
                                   handshake_ticks=o.device.get('handshake_ticks'),
                                   **{key: [(number(b['offset']), number(b['mask']))
                                           for b in o.device.get(key, [])]
                                      for key in ('set_bits', 'clear_bits')},
                                   scanout=None if 'scanout' not in o.device else
                                   (o.device['scanout']['output'], o.device['scanout']['period_ticks']))
                              for o in display_outputs]
    options = dict(
        ram_size=profile.ram_size,
        cores=profile.soc['cores'],
        discovery=discovery,
        labels=sorted(entry_labels),
        cbar=None if profile.soc.get('cbar') is None else number(profile.soc['cbar']),
        timer_base=None if timer is None else number(timer.base),
        timer_layout=None if timer is None else timer.device['layout'],
        instructions_per_tick=rate,
        timer_routes=[] if timer is None else [
            (int(row['output'].removeprefix('channel')), row['line']) for row in timer.interrupts],
        storage_jedec=None if chip is None else number(chip['jedec_id']),
        storage_dma_routes=[] if storage is None or dma is None else dma.lines(),
        storage_irq=None if storage is None else storage.interrupt(),
        xpp_storage=None if flash_controller is None else dict(
            flash_controller=number(flash_controller.base),
            aperture=number(catalog_blocks.block(profile.soc, flash_controller.device['aperture_block_id'], overrides).base),
            aperture_size=number(flash_controller.device.get('aperture_size',
                catalog_blocks.block(profile.soc, flash_controller.device['aperture_block_id'], overrides).size)),
            dma=number(pl330.base), dma_irq_routes=pl330.lines(),
            dma_setup_ticks=pl330.device['setup_ticks'], dma_bytes_per_tick=pl330.device['bytes_per_tick'],
            # The declared channel-2 endpoint: bank page, channel, interrupt
            # line, and the ticks a request waits for its answer, all from the
            # run inputs. A body declares it once a strict boot of its firmware
            # is observed using the channel (X-Pro2 5.11, X-H1 2.15); the bank
            # stays undeclared on the other X-Processor Pro bodies.
            **({'xpro2_channel2': dict(
                   base=number(capture['base']), channel=capture['channel'],
                   irq=number(capture['irq']),
                   completion_ticks=number(capture['completion_ticks']))}
               if capture is not None
               else {}),
            irq=flash_controller.interrupt(),
            nor=None if flash_input.get('nor') is None else dict(
                chip_select=flash_input['nor']['chip_select'],
                registers=dict(enhanced_volatile_reset=flash_input['nor']['enhanced_volatile_reset'],
                               write_ticks=flash_input['nor']['register_write_ticks']),
                array={k: flash_input['nor'][k] for k in ('page_bytes', 'erase_ticks', 'page_ticks')})),
        xpp_serial=[number(row.base) for row in serial_ports],
        xpp_lens=None if lens is None else dict(
            port=number(lens['port']), page=list(bytes.fromhex(lens['page'])),
            replies=[tuple(r) for r in lens['replies']], power=tuple(lens['power']), ready=tuple(lens['ready']),
            line=lens['line'], contacts=[tuple(c) for c in lens['contacts']],
            **{k: lens[k] for k in ('ready_ticks', 'release_ticks', 'drive_ticks', 'poll_ticks')}),
        xpp_shutter=None if shutter is None else dict(
            mode=tuple(shutter['mode']), motor=tuple(shutter['motor']),
            sensors=[tuple(p) for p in shutter['sensors']], line=shutter['line'],
            positions=[list(p) for p in shutter['positions']],
            step_ticks=shutter['step_ticks'], poll_ticks=shutter['poll_ticks']),
        # Only a body that declares the stabilizer names the field.
        **({} if stabilizer_line is None else {'xpp_stabilizer': dict(
            port=number(stabilizer_line['port']), replies=[tuple(r) for r in stabilizer_line['replies']],
            power=tuple(stabilizer_line['power']), ready=tuple(stabilizer_line['ready']), line=stabilizer_line['line'],
            ready_ticks=stabilizer_line['ready_ticks'], release_ticks=stabilizer_line['release_ticks'],
            poll_ticks=stabilizer_line['poll_ticks'])}),
        xpp_key_lines=None if key_lines is None else dict(
            lines=[tuple(k) for k in key_lines['lines']], poll_ticks=key_lines['poll_ticks']),
        xpp_sub_cpu=None if sub_cpu is None else dict(
            port=number(sub_cpu['port']),
            registers=sub_cpu_registers,
            clock=None if 'clock' not in sub_cpu else {
                k: sub_cpu['clock'][k] for k in ('first', 'hold', 'seconds', 'ticks_per_second')}),
        xpp_battery_gauge=None if gauge is None else dict(
            port=number(gauge['port']),
            registers=[(r['register'], r['value']) for r in gauge['registers']],
            # Only a gauge behind a chip select names the field.
            **({} if 'select' not in gauge else {'select': (
                gauge['select']['port'], gauge['select']['pin'], gauge['select']['active_high'])})),
        xpp_idle_serial=idle_serial,
        xpp_adc=None if adc is None or flash_controller is None else dict(
            base=number(adc.base), samples=list(adc_input['samples']), conversion_ticks=adc.device['sample_ticks']),
        xpp_clocks=None if pll_clocks is None else (number(pll_clocks.base), pll_clocks.device['lock_ticks'],
            [] if pll_input is None else list(pll_input['running'])),
        xpp_imaging_control=None if imaging_control is None else number(imaging_control.base),
        xpp_imaging_readout=None if imaging_readout is None else (
            imaging_readout['offset'], imaging_readout['irq_route'], imaging_readout['ticks'],
            frame_period(frame_sync.device['period_ticks'])
            if imaging_readout.get('starts_on_frame') and frame_sync is not None
            and imaging_readout_mode != 'from_write' else None),
        xpp_reset_gates=None if reset_gates is None else number(reset_gates.base),
        xpp_sd_hosts=[dict(
            options=dict(base=number(sd.base), register_offset=sd.device['register_offset'],
                         update_offset=sd.device['update_offset'],
                         transfer_ticks=sd.device['transfer_ticks'], clock_ticks=sd.device['clock_ticks'],
                         reset_ticks=sd.device['reset_ticks'], rca=card['rca'], ram_bytes=profile.ram_size,
                         high_speed=card['high_speed']),
            card=dict(sectors=card['sectors'], max_dirty_sectors=1 << 21,
                      partition_start=card['format']['partition_start'],
                      sectors_per_cluster=card['format']['sectors_per_cluster'],
                      label=card['format']['label']),
            irq=sd.interrupt(), reset_channel=sd.device['reset_channel'])
            for sd, card in xpp_sd_hosts],
        xpp_hdmi=None if hdmi_tx is None else number(hdmi_tx.base),
        xpp_register_blocks=[dict(base=number(b.base), size=number(b.size),
                                  idle=[(i['offset'], i['mask']) for i in b.device.get('idle_bits', [])],
                                  frames=None if 'frames' not in b.device else dict(
                                      start=(b.device['frames']['start']['offset'], b.device['frames']['start']['mask']),
                                      stopped=(b.device['frames']['stopped']['offset'], b.device['frames']['stopped']['mask']),
                                      irq=b.interrupt('frame') or b.interrupt(),
                                      period_ticks=frame_period(b.device['frames']['period_ticks'])),
                                  job=None if 'job' not in b.device else dict(
                                      start=(b.device['job']['start']['offset'], b.device['job']['start']['mask']),
                                      status=bits(b.device['job'].get('status')), stop=bits(b.device['job'].get('stop')),
                                      irq=b.interrupt('interrupt') or b.interrupt(), ticks=b.device['job']['ticks']),
                                  fixed=[(w['offset'], w['value']) for w in b.device.get('fixed_words', [])],
                                  commands=[dict(c) for c in b.device.get('commands', [])])
                             for b in register_blocks],
        xpp_statistics=None if statistics is None else (
            number(statistics.base), statistics.interrupt(), frame_period(statistics.device['period_ticks'])),
        xpp_statistics_scene=None if zone_statistics is None else list(zone_statistics['zone_sums']),
        xpp_live_view_image=None if live_view_image is None else (
            number(live_view_image['unit']), live_view_image['lines'], list(live_view_image['ycbcr'])),
        xpp_statistics_buffers=[] if zone_statistics is None else [
            (b['output'], list(b['words'])) for b in zone_statistics.get('buffers', [])],
        xpp_face=None if face is None or profile.soc.get('id') == 'xp4' else (
            number(face.base), face.interrupt(), face.device['run_ticks']),
        xpp_frame_sync=None if frame_sync is None else dict(
            base=number(frame_sync.base), interrupts=number(frame_sync.device['interrupts']),
            frame_lines=[(source['status_bit'] // 8,
                          frame_sync.interrupt(f"frame-status-{source['status_bit']}") or frame_sync.interrupt())
                         for source in frame_sync.device['sources']],
            period_ticks=frame_period(frame_sync.device['period_ticks'])),
        xpp_dram=None if dram_controller is None else (number(dram_controller.base), dram_refresh['level']),
        dram_alias=None if dram_alias is None else number(dram_alias),
        xpp_power=None if power_control is None else number(power_control.base),
        xpp_usb=None if xpp_usb is None else (number(xpp_usb.base), xpp_usb.interrupt(),
                                              xpp_usb.device['command_ticks'], xpp_usb.device['transaction_ticks'],
                                              {'high': 0, 'super': 4}[usb_cable['speed']]),
        xpp_i2c=[] if xpp_i2c is None else [dict(
            options=dict(base=number(block.base), irq=block.interrupt(),
                         fifo_depth=xpp_i2c[0].device['fifo_depth'], clock_hz=xpp_i2c[0].device['clock_hz'],
                         tick_hz=xpp_i2c[0].device['tick_hz']),
            parts=[dict(address=p['address'], select_mask=p['select_mask'], width=p['width'], little_endian=p['little_endian'],
                        registers={str(r): v for r, v in p['registers']}) for p in i2c_parts if p['bus'] == bus])
            for bus, block in enumerate(xpp_i2c)],
        xpp_display_outputs=split_display_output_windows(display_output_options, display_timing),
        xpp_display_frames=None if display_frames is None else dict(
            irqs=display_frames.lines(), period_ticks=display_frames.device['period_ticks'],
            timing=display_timing),
        storage_geometry=None if chip is None else tuple(number(chip['geometry'][k]) for k in (
                 'erase_bytes','page_bytes','erase_ticks','page_ticks')),
        cache_sizes=None if caches is None else tuple(number(caches[k]) for k in (
                 'l1_data_bytes', 'l1_instruction_bytes', 'l2_bytes')),
        io_group_base=None if io_groups is None else number(io_groups.base),
        decompressor=None if decompressor is None else (number(decompressor.base), decompressor.interrupt()),
        lcdc=[(number(bank.base), bank.device['pixel_clock_ticks'], *bank.lines(),
               bank.device.get('picture_layout'), bank.device.get('video_layout'),
               bank.device.get('overlay_layout'))
                   for bank in lcdc],
        adc=None if adc is None or flash_controller is not None else (adc_input['samples'], adc.device['sample_ticks']),
        dmp=None if dmp is None else (number(dmp.base), dmp.interrupt()),
        imaging=None if command is None else (
                 (number(command.base), number(receiver.base),
                  [line['line'] for line in receiver.interrupts if line['output'].startswith('normal')],
                  [line['line'] for line in receiver.interrupts if line['output'].startswith('error')],
                  [line['line'] for line in command.interrupts if line['output'].startswith('timing')],
                  [line['line'] for line in receiver.interrupts if line['output'].startswith('raw-dma')]),
                 (sensor_input['frame_period_ticks'], sensor_input['frame_active_ticks'],
                  command.device['command_ticks'], command.device['reset_ticks']),
                 tuple(None if gate is None else (gate['register'] if type(gate['register']) is int else number(gate['register']), gate['mask'])
                       for gate in (catalog_blocks.image_sensor_read_gate(profile.board['id'], sensor_input),
                                    catalog_blocks.image_sensor_gates(profile.board['id'])[1])),
                 None if imaging_buffer is None else (
                     number(imaging_buffer.base), imaging_buffer.interrupt(), imaging_buffer.device['reset_ticks'],
                     number(next(region for region in profile.soc['memory_regions']
                                 if region['id'] == imaging_buffer.device['sram_region_id'])['base']),
                     number(imaging_buffer.device['bank_bytes']),
                     json.dumps(thaw(sensor_input['statistics_scene']),sort_keys=True))),
        sd_clocks=[(address, ticks) for address, ticks in sd_clocks
                   if address & ~0xfff not in sd_host_pages],
        sd_hosts=[dict(
            options=dict(base=number(host.base), transfer_ticks=host.device['transfer_ticks'], clock_ticks=host.device['clock_ticks'],
                         rca=sd_cards[number(host.base)]['rca'], ram_bytes=profile.ram_size,
                         high_speed=sd_cards[number(host.base)]['high_speed'],
                         capabilities=host.device['capabilities'], capabilities_2=host.device['capabilities_2'],
                         slot_and_version=host.device['slot_and_version'], vendor_offsets=host.device.get('vendor_offsets', [])),
            card=dict(sectors=sd_cards[number(host.base)]['sectors'], max_dirty_sectors=1 << 21,
                      partition_start=sd_cards[number(host.base)]['format']['partition_start'],
                      sectors_per_cluster=sd_cards[number(host.base)]['format']['sectors_per_cluster'],
                      label=sd_cards[number(host.base)]['format']['label']),
            irq=host.interrupt(),
            **({'card_absent': True} if number(host.base) in empty_slots else {})) for host in sd_hosts],
        usb=None if usb is None else (number(usb.base), usb.interrupt(), usb.device['command_ticks'],
                 usb.device['transaction_ticks'], {'high': 0, 'super': 4}[usb_input['speed']]),
        usb_phy=None if phy is None else (number(phy.base), phy_input['registers'], phy_input['parallel']),
        movdc=[(number(output.base), output.interrupt(), output.device['reset_ticks'],
                     frame_input['frame_period_ticks'],frame_input['luma']) for output in movdc],
        gpio=None if gpio is None else gpio_input['levels'],
        gpio_base=None if gpio is None else number(gpio.base),
        gpio_interrupts=[] if gpio_interrupts is None else [
            {k: route[k] for k in ('port', 'pin', 'line', 'active_high')} for route in gpio_interrupts['routes']],
        temperature=None if temperature is None else (temperature_input['millicelsius'], temperature.device['sample_ticks']),
        power_spi=None if power is None else (number(spi[power[0]].base),spi_inputs[power[0]]['level']=='high',power[1]['chip_select']['port'],power[1]['chip_select']['pin'],power[1]['chip_select']['active_high'],{int(k):v for k,v in power[1]['inputs'].items()},power[1]['rtc_ticks_per_second']),
        checksum_power_spi=None if checksum_power is None else (
            number(spi[checksum_power[0]].base),spi_inputs[checksum_power[0]]['level']=='high',
            checksum_power[1]['chip_select']['port'],checksum_power[1]['chip_select']['pin'],
            checksum_power[1]['chip_select']['active_high'],
            {int(k):v for k,v in checksum_power[1]['inputs'].items()},
            [(row['register'], row['value']) for row in checksum_power[1]['disable_writes']],
            None if 'rtc' not in checksum_power[1] else thaw(checksum_power[1]['rtc']),
            list(checksum_power[1]['retained_registers'])),
        checksum_power_alarm=None if checksum_power is None or 'alarm' not in checksum_power[1] else {
            key: checksum_power[1]['alarm'][key] for key in ('enable', 'seconds')},
        spi_inputs=[(number(spi[port].base), pin['level'] == 'high')
                         for port, pin in spi_inputs.items()
                         if not {'unknown_peer', 'power_registers', 'power_checksum_registers', 'stabilizer_link'} & pin.keys()],
        control_requests=requests,
    )
    unknown_spi = [number(spi[port].base) for port, pin in spi_inputs.items() if pin.get('unknown_peer') is True]
    if unknown_spi:
        options['unknown_spi_inputs'] = unknown_spi
    if gpio is not None and gpio_input.get('pad_readback') is not None:
        options['gpio_pad_readback'] = list(gpio_input['pad_readback'])
    if sensor_input is not None and sensor_input.get('single_read_descriptor') is True:
        options['sensor_single_read_descriptor'] = True
    if sensor_input is not None and sensor_input.get('readout_hold') is not None:
        # The output pad through which the firmware holds the sensor's read-out: a held frame ends with no
        # end-of-frame timing line.
        hold = sensor_input['readout_hold']
        options['imaging_readout_hold'] = [hold['port'], hold['pin']]
    dotlcd = profile.board.get('xp4_dotlcd')
    if dotlcd is not None:
        options['xp4_dotlcd'] = {k: v for k, v in thaw(dotlcd).items() if k != 'basis'}
    bank_commands = models('bank_command')
    if bank_commands:
        options['bank_command_registers'] = [number(b.base) for b in bank_commands]
    if checksum_power is not None and "rules" in checksum_power[1]:
        rules = thaw(checksum_power[1]["rules"])
        options["checksum_power_rules"] = {k: v for k, v in rules.items() if k != "basis"}
    if byte_i2c:
        options['byte_i2c'] = byte_i2c
    stepper_input = stepper_options(stepper)
    if stepper_input is not None:
        options['xpp_stepper'] = stepper_input
    if checksum_power_alarm is not None:
        options['checksum_power_alarm'] = {
            'enable': checksum_power_alarm['enable'],
            'seconds': checksum_power_alarm['seconds'],
        }
    bus_dram_limit = getattr(profile, 'bus_dram_limit', None)
    if bus_dram_limit is not None:
        # DRAM the bus masters address above the processors' DRAM space (X-T4 FINE+RAW buffers);
        # only a declaring firmware passes the key.
        options['bus_dram_limit'] = bus_dram_limit
    if stabilizer is not None:
        # Only a declaring body passes the key, so boards without the peer keep their native options unchanged.
        options['stabilizer_link'] = stabilizer_link_options(
            number(spi[stabilizer[0]].base), spi_inputs[stabilizer[0]]['level'] == 'high', stabilizer[1])
    lens_link = profile.board.get('xp4_lens_link')
    if lens_link is not None:
        # FujiMod's X-mount lens on the mount's serial controller. The board routes the ready interrupt itself.
        options['xp4_lens_link'] = thaw(lens_link)
    if profile.soc.get('id') == 'xp4':
        filter_memory_types = number(catalog_blocks.block(
            profile.soc, 'lane-mux-fff4a710', overrides).base)
        jpeg_memory_type = number(catalog_blocks.block(
            profile.soc, 'lane-mux-fff4a744', overrides).base)
        # The DRAM controller words are declared register blocks; the rest of each
        # 1 MiB window stays plain memory.
        regions = []
        for window in (0xff500000, 0xff600000):
            low = window
            for base in sorted(number(b.base) for b in register_blocks if window <= number(b.base) < window + 0x100000):
                if base > low:
                    regions.append(dict(base=low, size=base - low, permissions=7))
                low = base + 0x1000
            regions.append(dict(base=low, size=window + 0x100000 - low, permissions=7))
        # On-chip SRAM above the input buffer's two statistics banks (0xfff10000..0xfff1e000, model-owned): the
        # processor's boot-sram region, plain memory the boot ROM's first stage runs from. An emulated X-T3 5.11
        # still capture reads 0xfff1e000.
        regions.append(dict(base=number(profile.soc['boot_sram_address']),
                            size=number(profile.soc['boot_sram_size']), permissions=7))
        options['memory_regions'] = regions
        # XP4 peripheral register windows no device model owns. The SD host
        # keeps its clock halfwords in the same pages as its other registers,
        # so carve out each clock word (the clock model keeps the halfword).
        clock_words = [address for address, _ in sd_clocks]
        windows = []
        for page in (0xfffc4000, 0xfffc6000, 0xfffc8000, 0xfffca000):
            if page in sd_host_pages:
                continue
            segments = [(page, page + 0x1000)]
            for clock in clock_words:
                if not page <= clock < page + 0x1000:
                    continue
                split = []
                for lo, hi in segments:
                    if clock < lo or clock + 2 > hi:
                        split.append((lo, hi))
                        continue
                    if lo < clock:
                        split.append((lo, clock))
                    if clock + 2 < hi:
                        split.append((clock + 2, hi))
                segments = split
            windows.extend(segments)
        windows.extend([
            # 0xfff3c000..0xfff3c050 and 0xfff3c100..0xfff3c200 are the countdown timer bank.
            (0xfff3c050, 0xfff3c100),  # interval-timer page, between the timer bank's windows
            (0xfff3c200, 0xfff3c300),  # interval-timer page, left of the timer
            (0xfff3c350, 0xfff3d000),  # interval-timer page, right of the timer
            (0xfff3f000, 0xfff40000),  # gate/config page before the ADC
            # Last-write words with no modeled behavior: X-T4 2.12 pages written through 0x0005a9fc once a lens is attached.
            (0xfff5a000, 0xfff5c000),
            (0xfff49500, 0xfff4a000),  # interface/power-up, per-slot gates, 0xfff49700
            (0xfff4a100, 0xfff4a300),  # condition bit (0xfff4a200)
            (0xfff4a304, 0xfff4a500),  # power/enable (0xfff4a400)
            # Lane/mux 2-bit bank (0xfff4a7xx); the filter engine and the JPEG encoder own
            # their memory type words.
            (0xfff4a600, filter_memory_types),
            (filter_memory_types + 8, jpeg_memory_type),
            (jpeg_memory_type + 4, 0xfff4a800),
            # Reset/clock + config (0xfff4aa1x); the still DSP owns 0xfff4aa10, 0xfff4aa1c and 0xfff4aa20
            # (X-T3 5.11 0x10790ac, 0x10790e4, 0x1079080).
            (0xfff4a880, 0xfff4aa10),
            (0xfff4aa14, 0xfff4aa1c),
            (0xfff4aa24, 0xfff4b000),
            (0xfff7b000, 0xfff7c000),  # display/imaging register file after lcdc0
            (0xfff75000, 0xfff78000),  # words between the MOVDC outputs and the 0xfff78000 register block
            # Imaging stand-ins: last-write words with no modeled behavior. The firmware's first
            # access to each was an unmapped read or write during the live-view start (X-T3 5.11
            # 0x104f1a4 and neighbors); the camera reads 0x10003 at 0xfff6b004 in REC.
            (0xfff60000, 0xfff69000),  # imaging pipeline stage words below the receiver
            (0xfff6b000, 0xfff6c000),  # lane map and mux words
            (0xfff6c400, 0xfff6d000),  # imaging command words after the modeled sensor command block
            (0xfff6e000, 0xfff6f000),  # imaging words that hang the camera when read in REC
            # Still-pipeline stand-ins, written through the X-T3 5.11 register-load tables 0x14eae1c
            # (179 (address, offset, count) rows, loader 0x1061aac/0x1061ac8) and 0x14f236c (532 rows,
            # loader 0x1064aa0/0x106804c) during the still RECC step. 0xfff90000..0xfff99000 is the still
            # twin of the live-view stage words 0xfff60000..0xfff69000 the same table loads. Last-write words
            # with no modeled behavior; 0xfff83000..0xfff86000 are catalog register blocks and RECC owns
            # its parameter pages 0xfff86000..0xfff88000.
            *xp4_still_register_banks(),
        ])
        # Forward every catalog `register_storage` block not already covered by
        # `memory_regions`, active SD hosts/clocks, fixed lane/still-DSP words, or the
        # explicit stand-in windows above (matching FujiMod's `Catalog::register_storage`).
        storage_excluded = [
            *windows,
            *((r['base'], r['base'] + r['size']) for r in regions),
            *((page, page + 0x1000) for page in sd_host_pages),
            *((clock, clock + 2) for clock in clock_words),
            (filter_memory_types, filter_memory_types + 8),
            (jpeg_memory_type, jpeg_memory_type + 4),
            (0xfff4aa10, 0xfff4aa14),
            (0xfff4aa1c, 0xfff4aa24),
        ]
        windows.extend(subtract(
            [(number(b.base), number(b.base) + number(b.size)) for b in models('register_storage')],
            storage_excluded,
        ))
        # A byte I2C channel with no declared bus keeps its page as last-write storage where the
        # processor says so (X-T3 5.11 and X-E4 2.01 boot write 0xfff3e000..0xfff3e018).
        wired = profile.board.get('byte_i2c_inputs') or {}
        windows.extend((number(block.base), number(block.base) + number(block.size))
                       for bus, block in byte_i2c_controllers(profile.soc, overrides).items()
                       if block.device.get('storage_without_bus') and bus not in wired)
        # A declared byte I2C controller owns its page, so no stand-in window covers it.
        owned = {b['base'] for b in byte_i2c}
        windows = [(lo, hi) for lo, hi in windows if not any(lo <= page < hi for page in owned)]
        # Catalog register blocks own their full windows, including words
        # backed by last-write storage inside the device, and so does the modeled
        # sensor command block: its catalog size decides where the imaging command
        # stand-in words after it begin.
        modeled = [*register_blocks, *bank_commands, *([command] if command is not None else [])]
        options['register_banks'] = subtract(
            windows, ((number(block.base), number(block.base) + number(block.size)) for block in modeled))
        options['countdown_timers'] = countdown_timers(profile.soc, overrides)
        countdown_dials = profile.board.get('countdown_dials')
        if countdown_dials is not None:
            options['countdown_dials'] = [
                dict(name=d['control'], channel=d['channel'], phase_ticks=d['phase_ticks'],
                     rest_phase=d['rest_phase']) for d in countdown_dials['dials']]
        adc_dials = profile.board.get('adc_dials')
        if adc_dials is not None:
            # Command dials whose phases are levels on two ADC channels (X-T4).
            options['adc_dials'] = [
                dict(name=d['control'], channels=list(d['channels']), low=d['low'], high=d['high'],
                     phase_ticks=d['phase_ticks'], rest_phase=d['rest_phase']) for d in adc_dials['dials']]
        linked = profile.board.get('xp4_storage_dma_linked')
        if linked is not None:
            options['storage_dma_linked'] = list(linked['channels'])
        audio = profile.board.get('xp4_storage_dma_audio')
        if audio is not None:
            # Storage DMA channels that carry sound, paced in the processor's cpu-tick clock.
            ticks = next((c['frequency_hz'] for c in profile.soc.get('clocks', ()) if c.get('id') == 'cpu-tick'), None)
            if ticks is None:
                raise ValueError('XP4 storage DMA audio needs the processor\'s cpu-tick frequency')
            options['storage_dma_audio'] = dict(
                channels=list(audio['channels']), bytes_per_second=audio['bytes_per_second'],
                ticks_per_second=ticks, irq_at_end=audio['irq_at_end'])
        frame_timing = profile.board.get('xp4_sensor_frame_timing')
        if frame_timing is not None:
            # Frames of the declared sensor readout last as long as the sensor command block's timing
            # generator programs (the still read-out excluded), in the processor's cpu-tick clock.
            ticks = next((c['frequency_hz'] for c in profile.soc.get('clocks', ()) if c.get('id') == 'cpu-tick'), None)
            if ticks is None:
                raise ValueError('XP4 sensor frame timing needs the processor\'s cpu-tick frequency')
            options['imaging_frame_timing'] = dict(
                readout=frame_timing['readout'], shutter_register=frame_timing['shutter_register'],
                clock_hz=frame_timing['clock_hz'], ticks_per_second=ticks)
            sync = frame_timing.get('display_sync')
            if sync is not None:
                # Frames that a display's frame starts, and that display's declared frame.
                display = next((row for row in models('display') if row.id == sync['display']), None)
                if display is None:
                    raise ValueError(f"XP4 sensor display sync names no display controller {sync['display']!r}")
                options['imaging_frame_timing']['display_sync'] = dict(
                    lines=sync['lines'], display=number(display.base), frame_ticks=sync['frame_ticks'])
        pulse = [] if command is None else [line['line'] for line in command.interrupts
                                            if line['output'] == 'frame-start']
        if len(pulse) > 1:
            raise ValueError('The XP4 sensor command block declares more than one frame start line')
        if pulse:
            # The sensor pulses its frame start line at every frame start, with no enable or status word.
            options['imaging_frame_start_pulse'] = pulse[0]
        video = profile.board.get('xp4_video')
        if video is not None:
            # The video unit (Mali-V61 style host interface) with stand-in pictures of the declared codec.
            unit = dict(base=video['base'], irq=video['irq'], ticks=video['ticks'], queues=video['queues'],
                        go_state_change=True, stop_state_change=True)
            if video['encoder'] == 'h264':
                unit['h264'] = dict(width=3840, height=2160, level=51)
            else:
                unit['h265'] = True
            options['mali_v61'] = unit
        kb = profile.board.get('xp4_kb_engine')
        if kb is not None:
            options['kb_engine'] = dict(base=kb['base'], irq=kb['irq'], run_ticks=kb['run_ticks'])
        options['jpeg_encoder'] = jpeg_encoder(profile.soc, overrides)
        decoder = jpeg_decoder(profile.soc, overrides)
        if decoder is not None:
            options['jpeg_decoder'] = decoder
        develop = still_develop(profile.board)
        if develop is not None:
            options['imaging_still_scene'] = develop
        options['still_engines'] = still_engines(profile.soc, overrides, develop is not None,
                                                 (profile.board.get('xp4_still_develop') or {}).get('file_site'))
        if develop is not None:
            # The developing RECC owns the shared stage's page (RECC + 0x8000) and the 3D lookup table's pages
            # (RECC + 0xe000..+0x17000).
            recc = next(row['base'] for row in options['still_engines'] if row['engine'] == 'recc')
            options['register_banks'] = subtract(options['register_banks'],
                                                 [(recc + 0x8000, recc + 0x9000), (recc + 0xe000, recc + 0x17000)])
        options['dsp'] = still_dsp(profile.soc, overrides)
        options['face_detector'] = face_detector(profile.soc)
        options['filter_engine'] = filter_engine(profile.soc, overrides)
        options['usb_condition'] = usb_condition(profile.soc, overrides)
    if options['xpp_imaging_readout'] is None:
        # The published fujimod board schema does not carry this field yet: omission is
        # equivalent to null for the newer schema (whose default it is) and the only form
        # the pinned extension accepts.
        del options['xpp_imaging_readout']
    if stepper is not None:
        options['xpp_stepper'] = dict(
            port=number(stepper['port']), step_ticks=stepper['step_ticks'],
            motors=[dict(command=number(m['command']),
                         busy=None if m.get('busy') is None else tuple(m['busy']),
                         sensor=None if m.get('sensor') is None else tuple(m['sensor']))
                    for m in stepper['motors']])
    return options, backend, storage_image


XPP_ROM = 0xfff00000


def sd_boot_options(profile, cores):
    # X-Processor Pro ROM-to-card wiring (fujimod test_xpp_rom_sd.py, commit 5f8719a0).
    # Tick counts and the remap timing are declared, not measured.
    return dict(
        memory_regions=[dict(base=XPP_ROM, size=0x8000, permissions=5),
                        dict(base=0xfff0d000, size=0x1000, permissions=7)],
        initial_registers=[[[{'Arm32': {'R': 15}}, XPP_ROM]]] * cores,
        pmu_cycles_per_tick=64,
        xpp_boot=dict(card_strap=True, low_alias=XPP_ROM, options=dict(
            selector_base=0xfff0a000, clock_base=0xfff10000, ddr_base=0xfff0e000,
            remap_base=0xff000000, bus_bases=list(range(0xff242000, 0xff249000, 0x1000)),
            memory_port_bases=[0xff142000, 0xff143000, 0xff147000, 0xff148000],
            decoder=0, normal_selector=0x18, card_selector=0, settle_ticks=2,
            refresh_level=profile.board['dram_refresh']['level'])),
    )


def declared_profile_header(profile, requested):
    """The sixteen-byte profile header the firmware's settings layout builds for the requested settings.

    The flash-style start passes these bytes to the loader handoff block; the card start reads the same header from the
    power controller's configuration registers 48..55, so both starts declare one header from the same inputs.
    """
    from emulator.boards.browser_media import _layout
    layout = _layout(profile.firmware_id)
    if layout.get('bank') is not None or layout.get('profile') is None:
        raise ValueError('A declared profile header requires a located profile without a settings bank')
    header, _ = native_extension.emulator.settings_profile(
        json.dumps(layout), profile.flash_storage, dict(requested))
    return bytes(header)


def handoff_profile_header(profile, header):
    """The loader handoff writes, as (address, bytes), that carry a user profile's header.

    A body with a sub-CPU keeps the sixteen header bytes in its registers, and the
    stock loader copies them into the boot-info block with a validity byte four bytes
    ahead. A flash-style start runs no loader and its fixture holds that block at its
    located cold value, so the application would read a zero header and rebuild its own
    default (`0x12` on X-Pro2 5.11, which leaves the first-run setup flags clear). Only
    a firmware whose settings layout declares `loader_offset` reads the header there.
    """
    from emulator.boards.browser_media import _layout
    offset = _layout(profile.firmware_id).get('profile', {}).get('loader_offset')
    if offset is None:
        return []
    address = profile.firmware['loader_handoff']['address'] + offset
    return [(address - 4, b'\x01'), (address, header)]


def xp4_rom_boot_options(options, cores, rom_boot, card_profile_header=None, *, rom_base,
                         rom_size, sram_base, sram_size, pmu_cycles_per_tick):
    """XP4 boot ROM start: the ROM window and the SRAM are plain memory and every core starts at the ROM reset vector as it
    does out of reset. The imaging input buffer stays: its statistics banks lie in the SRAM the ROM executes the card's
    first stage from, so the board keeps them as plain guest memory that frame completion writes by DMA. The windows
    and the PMU timebase come from the processor emulation record, not from this module.

    `card_profile_header` is the stored settings header the power controller serves to the card's first stage, which reads
    registers 48..55 and writes them to the loader handoff block. Without it those registers read zero and the firmware
    builds its factory-default header, which starts the first-boot wizard."""
    # The whole SRAM is plain memory here, so the application board's region above the statistics banks is folded in.
    regions = [r for r in options.get('memory_regions', [])
               if not sram_base <= r['base'] < sram_base + sram_size]
    regions += [dict(base=rom_base, size=rom_size, permissions=5),
                dict(base=sram_base, size=sram_size, permissions=7)]
    # Every declared input below comes from the firmware's ROM start facts (`xp4_rom_start.board_inputs`), which carry
    # their basis: the boot strap word (the camera's boot buttons, `sd_boot_buttons_held`, default held), the last-write
    # banks the card's first stage writes, fixed DDR training words and power controller inputs.
    banks = list(options.get('register_banks', []))
    power_kind = 'power_spi' if options.get('power_spi') is not None else 'checksum_power_spi'
    power = options.get(power_kind)
    if card_profile_header is not None:
        if power is None:
            raise ValueError('A card profile header requires the power SPI peer')
        if not card_profile_header or len(card_profile_header) > 16 or len(card_profile_header) % 2:
            raise ValueError('A card profile header must contain one to eight whole 16-bit words')
        words = [int.from_bytes(card_profile_header[index:index + 2], 'little')
                 for index in range(0, len(card_profile_header), 2)]
        # Header words never replace a register the body declares: the X-T4 declares 48..50 from its running power
        # registers, and its stock loader reads the header from registers 31..34, which the profile already serves.
        header = {0x30 + index: word for index, word in enumerate(words) if 0x30 + index not in power[5]}
        power = (*power[:5], {**power[5], **header}, *power[6:])
    # Declared inputs (rom_boot keys; each is reported by the caller): further last-write register banks,
    # fixed register words of a catalog block {block base: [(offset, value)]}, and power controller inputs {register: value}.
    banks += [tuple(bank) for bank in rom_boot.get('extra_register_banks', [])]
    fixed = {base: [list(word) for word in words] for base, words in rom_boot.get('fixed_words', {}).items()}
    held = rom_boot.get('sd_boot_buttons_held', True)
    if type(held) is not bool:
        raise ValueError('sd_boot_buttons_held is a boolean input')
    declared = rom_boot.get('boot_strap')
    if declared is None:
        raise ValueError('The XP4 ROM start needs the declared boot strap word (rom_boot boot_strap)')
    if any(block['base'] == declared['base'] for block in options.get('xpp_register_blocks', [])):
        raise ValueError('The boot strap window is declared by the ROM start only')
    strap = dict(base=declared['base'], size=declared['size'], idle=[], frames=None, job=None, commands=[],
                 fixed=[(0, declared['sd_card_word'] if held else declared['serial_flash_word'])])
    blocks = [dict(block, fixed=list(block['fixed']) + fixed.pop(block['base'], [])) if block['base'] in fixed else block
              for block in [*options.get('xpp_register_blocks', []), strap]]
    if fixed:
        raise ValueError(f'fixed_words name no register block: {sorted(map(hex, fixed))}')
    if rom_boot.get('power_inputs'):
        if power is None:
            raise ValueError('power_inputs need a power controller')
        power = (*power[:5], {**power[5], **{int(k): v for k, v in rom_boot['power_inputs'].items()}}, *power[6:])
    if type(pmu_cycles_per_tick) is not int or pmu_cycles_per_tick <= 0:
        raise ValueError('The XP4 ROM start needs the processor emulation PMU cycles per tick')
    return dict(memory_regions=regions, register_banks=banks, pmu_cycles_per_tick=pmu_cycles_per_tick,
                xpp_register_blocks=blocks,
                **({'pl011_uarts': rom_boot['pl011_uarts']} if rom_boot.get('pl011_uarts') else {}),
                **({} if power is None else {power_kind: power}),
                initial_registers=[[[{'Arm32': {'R': 15}}, rom_base]]] * cores)


def _preload_card_files(card_files, card_start):
    if card_files is None:
        return [] if card_start is None else card_start['card_files']
    if card_start is not None:
        raise ValueError('Preboot card files cannot be combined with an SD or ROM boot start')
    if isinstance(card_files, Mapping):
        return normalize_preload_files(card_files)
    entries = list(card_files)
    if any(not isinstance(entry, tuple) or len(entry) != 2
           or type(entry[0]) is not str or type(entry[1]) is not bytes
           for entry in entries):
        raise ValueError('Preboot card files require (path, bytes) pairs')
    return sorted(normalize_files(entries))


def declared_countdown_dials(countdown_dials):
    """Native countdown-dial rows from a walkthrough's resolved inputs.dials."""
    dials = countdown_dials.get('dials') if isinstance(countdown_dials, dict) else None
    if (not isinstance(dials, list) or not dials
            or any(not isinstance(row, dict)
                   or not isinstance(row.get('control'), str) or not row['control']
                   or type(row.get('channel')) is not int or not 0 <= row['channel'] < 16
                   or type(row.get('phase_ticks')) is not int or row['phase_ticks'] <= 0
                   or type(row.get('rest_phase')) is not int or row['rest_phase'] not in range(4)
                   for row in dials)):
        raise ValueError('Countdown dial declaration requires named channels and phases')
    return [dict(name=row['control'], channel=row['channel'], phase_ticks=row['phase_ticks'],
                 rest_phase=row['rest_phase']) for row in dials]


MOVIE_RECORDING_KEYS = {'mali_v61', 'movdc_packed10', 'recc_movie_raw', 'storage_dma_audio', 'frame_start_pulse',
                        'basis'}


def _positive(value):
    return type(value) is int and value > 0


def movie_recording_options(declared, options, *, frame_start=None, cpu_tick=None):
    """Native movie-recording rows from a body's declaration (e.g. emulator/viewer/xt3_511/movie_recording.json).

    `mali_v61` is the video encoder (its native model writes flat grey H.264 pictures of the declared size);
    `movdc_packed10` lets the declared MOVDC outputs accept the 10-bit 4:2:2 format 1; `recc_movie_raw` is the RAW
    the RECC movie bands read. The audio is the catalog graph's `xp4_storage_dma_audio`, or the declaration's
    `storage_dma_audio` (paced at the processor's `cpu_tick`) for a body whose graph declares none; a movie needs
    one, and two refuse. `frame_start_pulse` passes the sensor command block's `frame-start` line (`frame_start`).
    Every value is the body declaration's or the graph's; nothing is inferred here."""
    if not isinstance(declared, dict) or 'mali_v61' not in declared or set(declared) - MOVIE_RECORDING_KEYS:
        raise ValueError('Movie recording requires a video encoder declaration')
    encoder = declared['mali_v61']
    h264 = encoder.get('h264') if isinstance(encoder, dict) else None
    if (not isinstance(encoder, dict) or set(encoder) - {'base', 'irq', 'ticks', 'queues', 'h264',
                                                          'stop_state_change', 'go_state_change', 'decode'}
            or not all(_positive(encoder.get(k)) for k in ('base', 'irq', 'ticks', 'queues'))
            or not isinstance(h264, dict) or set(h264) != {'width', 'height', 'level'}
            or not all(_positive(h264[k]) for k in ('width', 'height')) or not _positive(h264['level'])
            or h264['level'] > 255 or type(encoder.get('stop_state_change', False)) is not bool
            or type(encoder.get('go_state_change', False)) is not bool
            or type(encoder.get('decode', False)) is not bool):
        raise ValueError('The video encoder declaration requires a window, IRQ, pass delay, queues and an H.264 size')
    rows = dict(mali_v61=dict(base=encoder['base'], irq=encoder['irq'], ticks=encoder['ticks'],
                              queues=encoder['queues'], h264=dict(h264),
                              stop_state_change=encoder.get('stop_state_change', False)))
    # Playback opt-ins (a bench that plays movies back declares them; the recording
    # benches declare neither and keep the model's defaults).
    for key in ('go_state_change', 'decode'):
        if encoder.get(key):
            rows['mali_v61'][key] = True
    audio = declared.get('storage_dma_audio')
    if options.get('storage_dma_audio') is not None:
        if audio is not None:
            raise ValueError('The catalog graph already declares the movie audio DMA (xp4_storage_dma_audio)')
    elif audio is None:
        raise ValueError('Movie recording requires a movie audio DMA (xp4_storage_dma_audio or storage_dma_audio)')
    else:
        channels = audio.get('channels') if isinstance(audio, dict) else None
        if (not isinstance(audio, dict) or set(audio) != {'channels', 'bytes_per_second', 'irq_at_end'}
                or not isinstance(channels, list) or not channels
                or any(type(c) is not int or not 0 <= c < 16 for c in channels)
                or len(set(channels)) != len(channels) or not _positive(audio['bytes_per_second'])
                or type(audio['irq_at_end']) is not bool):
            raise ValueError('storage_dma_audio requires DMA channels, a byte rate and irq_at_end')
        if not _positive(cpu_tick):
            raise ValueError('storage_dma_audio requires the processor\'s cpu-tick frequency')
        rows['storage_dma_audio'] = dict(channels=list(channels), bytes_per_second=audio['bytes_per_second'],
                                         ticks_per_second=cpu_tick, irq_at_end=audio['irq_at_end'])
    packed10 = declared.get('movdc_packed10', False)
    if type(packed10) is not bool or packed10 and not options.get('movdc'):
        raise ValueError('movdc_packed10 requires declared MOVDC outputs')
    if packed10:
        rows['movdc_packed10'] = True
    pulse = declared.get('frame_start_pulse', False)
    if type(pulse) is not bool or pulse and not _positive(frame_start):
        raise ValueError('frame_start_pulse requires the sensor command block\'s frame-start line')
    if pulse:
        rows['imaging_frame_start_pulse'] = frame_start
    band = declared.get('recc_movie_raw')
    if band is not None:
        # The RAW the movie bands read (`recc_movie_raw`): it replaces the still geometry's on RECC, whose
        # bands would otherwise be refused as outside the declared RAW.
        if (not isinstance(band, dict) or set(band) != {'address', 'pitch', 'site'} or not _positive(band['address'])
                or not _positive(band['pitch']) or not isinstance(band['site'], list) or len(band['site']) != 2
                or not all(type(v) is int and v >= 0 for v in band['site'])):
            raise ValueError('recc_movie_raw requires an address, a pitch and a two-value site')
        engines = [dict(engine) for engine in options.get('still_engines', [])]
        reccs = [engine for engine in engines if engine['engine'] == 'recc']
        if len(reccs) != 1:
            raise ValueError('recc_movie_raw requires one declared RECC engine')
        reccs[0]['raw'] = dict(address=band['address'], pitch=band['pitch'], site=list(band['site']))
        rows['still_engines'] = engines
    return rows


class RustApplicationBoard:
    def __init__(self, *, firmware_profile, quantum=1000, discovery=False,
                 storage_profile=None, camera_settings=None, sd_boot=None, rom_boot=None,
                 card_media=(), serial_flash=None, card_files=None, storage_image=None,
                 countdown_dials=None, coherent_ranges=None, cpu_backend=None, parallel_windows=None,
                 movie_recording=None, translated_code_megabytes=None):
        """`cpu_backend` ('unicorn' or 'dynarmic') overrides FujiMod's choice of ARM engine for the board.
        `translated_code_megabytes` (8 to 128) bounds Dynarmic's translated code per Cortex-A7; None keeps its default.
        `parallel_windows` (window width in ticks) builds the board with FujiMod's parallel windows; see
        `continue_on_parallel_windows` for moving a booted board onto them.
        `movie_recording` is a body's movie declaration (`movie_recording_options`)."""
        self._touch_node = None
        self._constructor_arguments = dict(
            firmware_profile=firmware_profile, quantum=quantum, discovery=discovery, storage_profile=storage_profile,
            camera_settings=camera_settings, sd_boot=sd_boot, rom_boot=rom_boot, card_media=card_media,
            serial_flash=serial_flash, card_files=card_files, storage_image=storage_image,
            countdown_dials=countdown_dials, coherent_ranges=coherent_ranges, cpu_backend=cpu_backend,
            movie_recording=movie_recording, translated_code_megabytes=translated_code_megabytes)
        if sd_boot is not None and rom_boot is not None:
            raise ValueError('Choose one card start: the X-Processor Pro ROM wiring or the XP4 ROM start')
        if storage_image is not None and serial_flash is not None and rom_boot is None:
            # A NOR medium behind the strict serial-flash model is what the boot ROM reads at reset.
            raise ValueError('A storage image behind the serial-flash model requires a fresh XP4 ROM start')
        self.profile = profile = firmware_profile
        self.quantum = quantum
        options, self._backend, storage = constructor_options(
            profile, discovery=discovery, storage_profile=storage_profile, camera_settings=camera_settings)
        if storage_image is not None:
            # A NOR image from an earlier run (`xp4_serial_flash.modified_storage` or `nor_medium`) replaces the installed update's.
            if storage is None or type(storage_image) is not bytes or len(storage_image) < len(profile.flash_storage):
                raise ValueError('A storage image replaces the registered update image and is at least as long')
            storage = storage_image
            self._backend['storage_input'] = dict(self._backend['storage_input'], replaced_sha256=hashlib.sha256(storage).hexdigest())
        if countdown_dials is not None:
            # A walkthrough's resolved inputs.dials is the board's dial input set.
            options['countdown_dials'] = declared_countdown_dials(countdown_dials)
        if movie_recording is not None:
            # A body's declared video encoder, MOVDC format, movie RAW, audio and frame-start pulse.
            command = catalog_blocks.device(profile.soc, 'sensor_command', profile.board.get('block_overrides', ()))
            cpu_tick = next((c['frequency_hz'] for c in profile.soc.get('clocks', ()) if c.get('id') == 'cpu-tick'),
                            None)
            options.update(movie_recording_options(
                movie_recording, options, cpu_tick=cpu_tick,
                frame_start=None if command is None else command.interrupt('frame-start')))
            self._backend['movie_recording'] = thaw(movie_recording)
        if sd_boot is not None:
            options.update(sd_boot_options(profile, options['cores']))
        if rom_boot is not None:
            header = None
            if storage_profile == 'profile':
                header = declared_profile_header(profile, camera_settings or {})
            sram_base = min(number(region['base']) for region in profile.soc['memory_regions']
                            if region['kind'] == 'sram')
            sram_size = (number(profile.soc['boot_sram_address'])
                         + number(profile.soc['boot_sram_size']) - sram_base)
            options.update(xp4_rom_boot_options(
                options, options['cores'], rom_boot, header,
                rom_base=number(profile.soc['rom_address']), rom_size=number(profile.soc['rom_size']),
                sram_base=sram_base, sram_size=sram_size,
                pmu_cycles_per_tick=profile.soc['pmu_cycles_per_tick']))
        if serial_flash is not None:
            # Declared strict NOR model (tools/emulator/prepare/xp4_serial_flash.py); callers report it.
            options.update(serial_flash_options(serial_flash, storage_size=None if storage is None else len(storage)))
        if coherent_ranges is not None:
            # Declared data-cache coherence ranges: [begin, end) physical ranges the display and GPU masters read.
            options['coherent_ranges'] = dict(line_bytes=coherent_ranges['line_bytes'],
                                              ranges=[list(r) for r in coherent_ranges['ranges']])
        self._entry_labels = profile.entry_labels
        card_start = sd_boot if sd_boot is not None else rom_boot
        preload_files = _preload_card_files(card_files, card_start)
        self._storage = storage
        if cpu_backend is not None:
            options['cpu_backend'] = cpu_backend
        if translated_code_megabytes is not None:
            options['translated_code_megabytes'] = translated_code_megabytes
        if parallel_windows is not None:
            options['parallel_windows'] = parallel_windows
        self._board = Board.from_xp4(json.dumps(options), storage_image=storage, card_media=list(card_media),
                                     card_files=preload_files)
        self._native = self._board
        self._xp4 = self._board.xp4
        self.discovery = discovery
        self.cpus = [Processor(self, core) for core in range(profile.soc['cores'])]
        self.instruction_observer = None
        self.devices = []
        self.quiescent = False
        self._external_inputs = []
        if self._entry_labels:
            self._board.watch_pcs(sorted(self._entry_labels))
        if sd_boot is not None:
            # The ROM loads the card image itself; no sections, handoff or entry.
            self.write_memory(XPP_ROM, sd_boot['rom'][:0x8000])
            return
        if rom_boot is not None:
            # The boot ROM reads the card image itself; no sections, handoff or entry.
            rom_size = number(profile.soc['rom_size'])
            if len(rom_boot['rom']) != rom_size:
                raise ValueError(f'The XP4 boot ROM window is {rom_size} bytes')
            self.write_memory(number(profile.soc['rom_address']), rom_boot['rom'])
            return
        for section in profile.manifest['sections']:
            data = checked_bytes(profile.root, dict(path=section['file'],
                                 size=section['size'], sha256=section['sha256']))
            self.write_memory(section['address'], data)
        handoff = profile.firmware['loader_handoff']
        self.write_memory(handoff['address'], bytes.fromhex(handoff['data']))
        user_profile = self._backend.get('storage_input', {}).get('profile')
        if user_profile is not None and profile.board.get('sub_cpu') is None:
            self.write_memory(handoff['address'] + user_profile['header_position'],
                              bytes.fromhex(user_profile['header']))
        elif user_profile is not None:
            for address, data in handoff_profile_header(profile, bytes.fromhex(user_profile['header'])):
                self.write_memory(address, data)
        for core, cpu in enumerate(self.cpus):
            cpu.reg_write(registers.PC, profile.firmware['entry'])
            for name, value in profile.firmware['initial_registers'].items():
                cpu.reg_write(registers.NAMES[name], value)

    @property
    def native(self):
        return self._board

    def card_medium(self, host=0):
        """The SD card in the host-th SD slot (declaration order); refused mid-transfer."""
        return self._xp4.card_medium(host)

    def nor_medium(self):
        """Return retained NOR bytes with completed guest writes applied."""
        return self._xp4.nor_medium()

    @property
    def instructions(self):
        return sum(self._board.instructions)

    @property
    def virtual_ticks(self):
        return self._board.now

    @property
    def failure(self):
        message = json.loads(self._board.failure())
        return None if message is None else dict(message=message)

    @property
    def milestones(self):
        return {f"{row['core']}:{self._entry_labels.get(row['pc'], hex(row['pc']))}": row['instructions'][row['core']]
                for row in json.loads(self._board.pc_entries())}

    def instruction_points(self, core, addresses):
        self._board.instruction_points(core, list(addresses))

    def run_instructions(self, limit):
        """Run `limit` instructions, passing each instruction point to `instruction_observer`."""
        from fujimod.emulator.processor import InstructionAction
        end = self.instructions + limit
        while self.instructions < end:
            self._board.run_window(end, self.quantum)
            event = self._board.instruction_event()
            if event is None:
                break
            core, pc = event
            if self.instruction_observer is None:
                raise RuntimeError('Instruction points require an instruction_observer')
            if self.instruction_observer(self.cpus[core], core, pc) is InstructionAction.PAUSE:
                break
            self._board.instruction_resume(core, pc)
        self.quiescent = self._board.quiescent

    def run(self, limit):
        self.run_instructions(limit)
        return self.snapshot()

    def continue_on_parallel_windows(self, ticks=300_000):
        """Move this board onto FujiMod's parallel windows: each core then runs on its own host thread.

        The board's keyframe is restored into a twin built with `parallel_windows=ticks`, which runs in the
        interactive execution policy. Long runs get faster on a host with free cores, but they are no longer
        instruction-exact (interrupts can land some ticks earlier or later), so keep exact test suites on the
        board as built. Boot exactly first, then switch. Keyframes do not hold instruction points: set them
        after switching."""
        from fujimod._native.emulator import Checkpoint
        keyframe = self._board.checkpoint().to_bytes()
        twin = RustApplicationBoard(**self._constructor_arguments, parallel_windows=ticks)
        twin._board.restore_checkpoint(Checkpoint.from_bytes(keyframe))
        twin._board.set_execution_policy('interactive')
        self._board, self._native, self._xp4 = twin._board, twin._native, twin._xp4

    def read_memory(self, address, size, cpu_id=None):
        if cpu_id is None:
            return bytes(self._board.physical_read(address, size))
        return bytes(self._board.read_virtual(cpu_id, address, size))

    def write_memory(self, address, data):
        self._board.physical_write(address, bytes(data))

    def set_adc_input(self, channel, sample):
        if type(channel) is not int or type(sample) is not int or not 0 <= channel < 12 or not 0 <= sample <= 4095:
            raise ValueError('External ADC input requires a channel0..11 and a 12-bit sample')
        self._xp4.set_adc_input(channel, sample)
        self._external_inputs.append(dict(kind='adc', channel=channel, sample=sample,
                                         tick=self.virtual_ticks, instructions=self.instructions))

    def set_gpio_input(self, port, pin, high):
        if type(high) is not bool:
            raise ValueError('External GPIO level must be a boolean')
        self._xp4.set_gpio_input(port, pin, high)
        self._external_inputs.append(dict(kind='gpio', port=port, pin=pin, high=high,
                                         tick=self.virtual_ticks, instructions=self.instructions))

    def turn_dial(self, control, edges):
        """Turn a declared command dial by signed quadrature edges."""
        if type(edges) is not int or edges == 0:
            raise ValueError('Command dial turn must be a nonzero edge count')
        self._xp4.turn_dial(control, edges)
        self._external_inputs.append(dict(kind='dial', control=control, edges=edges,
                                         tick=self.virtual_ticks, instructions=self.instructions))

    def set_lens_aperture_ring(self, ring):
        """Move the XP4 X-mount lens aperture ring (0 for Auto, 1.. for manual stops)."""
        if type(ring) is not int or ring < 0:
            raise ValueError('Lens aperture ring index must be a non-negative integer')
        self._xp4.set_lens_aperture_ring(ring)
        self._external_inputs.append(dict(kind='lens-aperture-ring', ring=ring,
                                         tick=self.virtual_ticks, instructions=self.instructions))

    def _touch_panel(self):
        """The session node of the board's touch panel and its report period in virtual ticks. The panel is the
        byte I2C controller whose peer is a touch chip. The board names its byte I2C nodes `byte-i2c#n` in the
        order its state lists them, or `byte-i2c` when it has one."""
        if self._touch_node is None:
            buses = [device for device in json.loads(self._native.state())['bus']['devices']
                     if device.get('kind') == 'byte-i2c']
            for index, device in enumerate(buses):
                touch = device['state']['state']['transport'].get('touch')
                if touch is not None:
                    self._touch_node = ('byte-i2c' if len(buses) == 1 else f'byte-i2c#{index}',
                                        touch['controller']['period'])
                    break
            else:
                raise NotImplementedError('The board has no touch panel')
        return self._touch_node

    def touch_period(self):
        """Virtual ticks between touch reports of the board's touch panel."""
        return self._touch_panel()[1]

    def touch(self, phase, x, y):
        """One contact-0 input at raw 12-bit panel coordinates: phase is press, drag or release."""
        if phase not in ('press', 'drag', 'release') or any(type(v) is not int or not 0 <= v <= 4095 for v in (x, y)):
            raise ValueError('Touch input requires a press, drag or release at 12-bit raw coordinates')
        self._native.touch_script(self._touch_panel()[0], json.dumps([dict(
            tick=self.virtual_ticks, contact=0, phase=dict(press='Down', drag='Move', release='Up')[phase],
            x=x, y=y)]))
        self._external_inputs.append(dict(kind='touch', phase=phase, x=x, y=y,
                                         tick=self.virtual_ticks, instructions=self.instructions))

    def scanout_frames(self):
        """Observe images captured by the native LCDC at guest frame phases."""
        frames = self._native.scanout_frames()
        for frame in frames:
            frame['state'] = json.loads(frame.pop('state_json'))
        return frames

    def set_usb_connected(self, connected):
        if type(connected) is not bool:
            raise ValueError('USB link input must be boolean')
        self._xp4.set_usb_connected(connected)
        self._external_inputs.append(dict(kind='usb-link', connected=connected,
                                         tick=self.virtual_ticks, instructions=self.instructions))

    def set_usb_cable(self, connected):
        """Plug a host's cable into the body's USB port or pull it: VBUS on the declared GPIO pin and the DWC3 link."""
        cable = self.profile.board.get('usb_cable')
        if cable is None:
            raise ValueError('This body has no declared USB cable input')
        self.set_gpio_input(cable['vbus_bank'], cable['vbus_pin'], connected)
        self.set_usb_connected(connected)

    def scanout_frames(self):
        """The frame each scanning output shows, with that output's scanout status."""
        # Walkthroughs call this after every execution step, so read only the outputs: saving the whole board
        # here cost about a fifth of an X-T4 walkthrough's host time. Extensions older than the outputs read
        # save the board.
        read = getattr(self._board, 'outputs_state', None)
        outputs = self.state()['outputs'] if read is None else json.loads(read())
        return [dict(output=output, sequence=sequence, width=width, height=height, rgba=rgba,
                     state=outputs.get(str(output), {}))
                for output, sequence, width, height, rgba in self._board.display_frames()]

    def device_state(self, node):
        """The saved state of one device node (`kind`, or `kind#n` for the nth of a kind)."""
        kind, _, n = node.partition('#')
        return self.device_states(kind)[int(n or 0)]

    def device_states(self, kind):
        """Saved states of every device of a kind, in registration order."""
        return json.loads(self._board.device_states(kind))

    def usb_running(self):
        """True once the firmware has set the DWC3's DCTL.RUN_STOP."""
        return any(state['state']['running'] for state in self.device_states('dwc3'))

    def usb_bus_reset(self):
        self._xp4.usb_bus_reset()
        self._external_inputs.append(dict(kind='usb-reset', tick=self.virtual_ticks, instructions=self.instructions))

    def usb_transaction(self, physical_endpoint, *, setup=False, out=None):
        if (type(physical_endpoint) is not int or type(setup) is not bool
                or out is not None and not isinstance(out, bytes)):
            raise ValueError('USB transaction requires a physical endpoint, SETUP flag and optional bytes')
        ident = self._xp4.usb_transaction(physical_endpoint, setup, out)
        self._external_inputs.append(dict(kind='usb-transaction', physical_endpoint=physical_endpoint,
            setup=setup, out=None if out is None else out.hex(), ident=ident,
            tick=self.virtual_ticks, instructions=self.instructions))
        return ident

    def usb_reply(self, ident):
        value = self._xp4.usb_reply_json(ident)
        return None if value is None else json.loads(value)

    def usb_consume_reply(self, ident):
        self._xp4.usb_consume_reply(ident)
        self._external_inputs.append(dict(kind='usb-consume', ident=ident,
                                         tick=self.virtual_ticks, instructions=self.instructions))

    def checkpoint(self, previous=None):
        return self._board.checkpoint(previous)

    def restore_checkpoint(self, saved):
        self._board.restore_checkpoint(saved)

    def state(self):
        return json.loads(self._board.state())

    def device_state(self, name):
        """One modeled device's current state, by device node name (`kind` or
        `kind#n`, for example 'xpp-flash')."""
        kind, _, suffix = name.partition('#')
        seen = -1
        for device in self.state()['bus']['devices']:
            if device['kind'] != kind:
                continue
            seen += 1
            if seen == int(suffix or 0):
                return device['state']
        raise KeyError(name)

    def execution_boundary(self):
        from fujimod.emulator.processor import rprofile_boundary
        return rprofile_boundary(self)

    def _cp15(self, core, crn, crm, opc1, opc2):
        return self.cpus[core].cpr_read(15, opc1, crn, crm, opc2, 0, False)

    def translation_entries(self, core, addresses):
        """First-level descriptors for virtual addresses, from the core's TTBR0/TTBR1 (short-descriptor format)."""
        ttbr0 = self._cp15(core, 2, 0, 0, 0)
        ttbr1 = self._cp15(core, 2, 0, 0, 1)
        n = self._cp15(core, 2, 0, 0, 2) & 7
        entries = []
        for va in addresses:
            upper = n != 0 and va >> (32 - n) != 0
            base = ttbr1 & 0xffffc000 if upper else ttbr0 & (0xffffffff << (14 - n)) & 0xffffffff
            location = base | ((va >> 18) & 0x3ffc)
            try:
                descriptor = int.from_bytes(self.read_memory(location, 4), 'little')
            except Exception:
                descriptor = None
            entries.append(dict(address=hex(va), table=hex(location),
                                descriptor=None if descriptor is None else hex(descriptor)))
        return entries

    def snapshot(self):
        probes = tuple(getattr(self, 'translation_probes', ()))
        waiting = json.loads(self._board.inspection_observation())['waiting']

        def core_row(core, count):
            cpu = self.cpus[core]
            irq, undefined, data_aborts, prefetch_aborts = self._board.armv7a_exception_entries(core)
            row = dict(cpu=core, instructions=count,
                       r=[hex(cpu.reg_read(registers.NAMES[f'r{n}'])) for n in range(13)],
                       pc=hex(cpu.reg_read(registers.PC)), cpsr=hex(cpu.reg_read(registers.CPSR)),
                       cpacr=hex(self._cp15(core, 1, 0, 0, 2)), fpexc=hex(cpu.reg_read(registers.FPEXC)),
                       sctlr=hex(self._cp15(core, 1, 0, 0, 0)), ttbr0=hex(self._cp15(core, 2, 0, 0, 0)),
                       ttbr1=hex(self._cp15(core, 2, 0, 0, 1)), ttbcr=hex(self._cp15(core, 2, 0, 0, 2)),
                       waiting=waiting[core], irq_entries=irq, undefined_entries=undefined,
                       prefetch_aborts=prefetch_aborts, data_aborts=data_aborts,
                       ifsr=hex(self._cp15(core, 5, 0, 0, 1)), ifar=hex(self._cp15(core, 6, 0, 0, 2)),
                       dfsr=hex(self._cp15(core, 5, 0, 0, 0)), dfar=hex(self._cp15(core, 6, 0, 0, 0)))
            if probes:
                row['translation'] = self.translation_entries(core, probes)
            return row
        return dict(failure=self.failure,
                    cores=[core_row(core, count) for core, count in enumerate(self._board.instructions)])

    def discovery_report(self):
        state = self.state()
        words = {name: dict(address=address, value=int.from_bytes(self.read_memory(number(address), 4), 'little'))
                 for name, address in self.profile.firmware['diagnostic_words'].items()}
        return dict(external_inputs=list(self._external_inputs), execution_mode=state['execution_mode'],
                    counts_as_boot=state['counts_as_boot'], execution_backend=self._backend,
                    unmodeled_mmio=state['bus']['unmodeled'], intervention_frontier=state['bus']['frontier'],
                    worklist=[], memory_observations=words)
