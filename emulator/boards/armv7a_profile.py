"""Checked application-profile kernel entry, without an assumed hero ROM."""
import hashlib
import re
import struct
from pathlib import Path
from tempfile import NamedTemporaryFile

from tools import firmware_registry as registry
from tools.sd_boot.image import load_facts, source_bytes
from tools.emulator.prepare.firmware_profile import ResolvedProfile
from tools.emulator.prepare import catalog_blocks
from .profile import ProfileError, freeze, number, relative_path


_RTC_OPTIONS = {'stage_readback', 'initial_staged_word', 'idempotent_retained_commit', 'retained_commit_group'}


def _valid_rtc_options(rtc):
    stage_readback = rtc.get('stage_readback', False)
    if type(stage_readback) is int:
        # Older staged stacks supplied a fixed read value instead of an enable.
        return (0 <= stage_readback <= 0xffff
                and not (rtc.keys() & {'initial_staged_word', 'idempotent_retained_commit'}))
    initial_staged_word = rtc.get('initial_staged_word', 0)
    group = rtc.get('retained_commit_group', [0])
    return (type(stage_readback) is bool
            and isinstance(group, (list, tuple)) and group and len(set(group)) == len(group)
            and all(type(r) is int and 0 <= r <= 127 for r in group)
            and type(initial_staged_word) is int and 0 <= initial_staged_word <= 0xffff
            and type(rtc.get('idempotent_retained_commit', False)) is bool)


def loader_section(root, entry, source, unit, name, *, executable):
    data = source_bytes(source, unit['source'])
    digest = hashlib.sha256(data).hexdigest()
    path = (root / '.tools' / 'firmware' / entry['id'] / 'loader-inputs'
            / digest / f'{name}.bin')
    path.parent.mkdir(parents=True, exist_ok=True)
    if path.exists() and path.read_bytes() != data:
        raise ProfileError('Existing loader input differs from the located update')
    if not path.exists():
        with NamedTemporaryFile(dir=path.parent, delete=False) as temporary:
            temporary.write(data)
            temporary_path = Path(temporary.name)
        temporary_path.replace(path)
    return dict(name=name, address=unit['address'], size=len(data),
                file=str(path.relative_to(root)), sha256=digest,
                DAT_offset=unit['source']['dat_offset'], executable=executable,
                compression=unit['source']['compression'])


def statistics_words(root, buffer):
    """The u32 words of a declared statistics buffer, from its configuration asset."""
    from tools.emulator.prepare.run_configuration import CONFIGURATION_ROOT
    data = (Path(root) / CONFIGURATION_ROOT / 'assets' / (buffer['asset'] + '.bin')).read_bytes()
    if not data or len(data) % 4:
        raise ProfileError('Statistics buffer asset extent is invalid')
    return list(struct.unpack(f'<{len(data) // 4}I', data))


def resolve(entry, soc, body, raw, refs, root):
    execution_clock = body.get('execution_clock')
    if execution_clock is not None:
        rate = execution_clock.get('instructions_per_tick') if isinstance(execution_clock, dict) else None
        if (not isinstance(rate, list) or len(rate) != 2
                or any(type(v) is not int or not 1 <= v <= 1 << 32 for v in rate)
                or rate[0] < rate[1]
                or not isinstance(execution_clock.get('basis'), str) or not execution_clock['basis'].strip()):
            raise ProfileError('A7 execution clock requires a bounded throughput ratio and its basis')
    if (soc['id'] != body['soc_id'] or entry['cpu']['arch'] != 'arm32'
            or soc['cpu_model'] != 'Cortex-A7' or not 1 <= soc['cores'] <= 4):
        raise ProfileError('Incompatible ARMv7-A processor/body/update')
    overrides = body.get('block_overrides', ())
    xpp = soc['id'] == 'xpp'
    serial_flash = catalog_blocks.device(soc, 'serial_flash', overrides)
    flash = None if xpp else serial_flash
    flash_controller = serial_flash if xpp else None
    if (flash is None) == (flash_controller is None):
        raise ProfileError('ARMv7-A discovery requires exactly one explicit flash map')
    timer = catalog_blocks.device(soc, 'interval_timer', overrides)
    if timer is not None and timer.device.get('layout') not in ('xp4', 'xpp'):
        raise ProfileError('Unsupported ARMv7-A interval-timer layout')
    # The decompressor sits at 0xfff79000 on XP4 and 0xfff80000 on the X-Processor Pro.
    for name, base in (('io_groups', 0xfff42000),
                       ('decompressor', 0xfff79000 if flash_controller is None else 0xfff80000)):
        model = catalog_blocks.device(soc, name, overrides)
        if model is not None and (number(model.base) != base
                or (name == 'decompressor' and not 32 <= number(model.interrupt()) < 512)):
            raise ProfileError(f'Unsupported XP4 {name} wiring')
    adc = catalog_blocks.device(soc, 'adc', overrides)
    adc_input = body.get('adc_input')
    # XP4: 12-bit samples at 0xfff40000; X-Processor Pro: 10-bit samples at 0xfff19000.
    xpp_adc = xpp
    if ((adc is None) != (adc_input is None)
            or (adc is not None and (number(adc.base) != (0xfff19000 if xpp_adc else 0xfff40000)
                or number(adc.size) != (0x40 if xpp_adc else 0x48) or type(adc.device['sample_ticks']) is not int
                or not 1 <= adc.device['sample_ticks'] <= 1024
                or len(adc_input['samples']) != 12
                or any(type(v) is not int or not 0 <= v <= (1023 if xpp_adc else 4095) for v in adc_input['samples'])))):
        raise ProfileError('Unsupported XP4 ADC wiring or external samples')
    gpio = catalog_blocks.device(soc, 'gpio', overrides)
    pins = body.get('gpio_input')
    pad_readback = None if pins is None else pins.get('pad_readback')
    if ((gpio is None) != (pins is None) or (gpio is not None and (
            # XP4 banks at 0xfff41000, X-Processor Pro banks at 0xfff0c000.
            number(gpio.base) != (0xfff41000 if flash_controller is None else 0xfff0c000)
            or number(gpio.size) != 0x400
            or len(pins['levels']) != 16
            or any(type(v) is not int or not 0 <= v <= 65535 for v in pins['levels'])
            or (pad_readback is not None and (
                not isinstance(pad_readback, (list, tuple)) or len(pad_readback) != 16
                or any(type(v) is not int or not 0 <= v <= 65535 for v in pad_readback)))))):
        raise ProfileError('Unsupported XP4 GPIO wiring or external levels')
    sd_clocks = catalog_blocks.with_device(soc, 'sd_host_clock', overrides)
    if sd_clocks and (
            {number(clock.base) for clock in sd_clocks} != {0xfffc622c, 0xfffca22c}
            or any(type(clock.device.get('settle_ticks')) is not int
                   or not 1 <= clock.device['settle_ticks'] <= 54000000 for clock in sd_clocks)):
        raise ProfileError('Unsupported XP4 SD host clock wiring or settling input')
    sensor = next((row for row in catalog_blocks.with_device(soc, 'adc', overrides)
                   if row.id == 'temperature'), None)
    ambient = body.get('temperature_input')
    if ((sensor is None) != (ambient is None) or (sensor is not None and (
            number(sensor.base) != 0xfff47810 or number(sensor.size) != 0x44
            or type(sensor.device['sample_ticks']) is not int or not 1 <= sensor.device['sample_ticks'] <= 54000000
            or type(ambient['millicelsius']) is not int or ambient['millicelsius'] % 125
            or not -256000 <= ambient['millicelsius'] <= 255875))):
        raise ProfileError('Unsupported XP4 temperature wiring or physical input')
    spi = {row.id.removeprefix('spi'): row for row in catalog_blocks.with_device(soc, 'spi', overrides)}
    command = catalog_blocks.device(soc, 'sensor_command', overrides)
    receiver = catalog_blocks.device(soc, 'imaging_receiver', overrides)
    ibuf = catalog_blocks.device(soc, 'imaging_input_buffer', overrides)
    sensor_input = body.get('sensor_input')
    if ((command is None) != (sensor_input is None) or (receiver is None) != (sensor_input is None)
            or (command is not None and (
            number(command.base) != 0xfff6c000
            or number(receiver.base) != 0xfff69000
            or [line['line'] for line in receiver.interrupts if line['output'].startswith('normal')] != [296, 298]
            or [line['line'] for line in receiver.interrupts if line['output'].startswith('error')] != [297, 297]
            or [line['line'] for line in command.interrupts if line['output'].startswith('timing')] != [102, 100]
            or [line['line'] for line in receiver.interrupts if line['output'].startswith('raw-dma')] != [97, 98]
            or any(type(line['line']) is not int or not 32 <= line['line'] < 512
                   for line in command.interrupts + receiver.interrupts)
            or any(type(command.device[k]) is not int or not 1 <= command.device[k] <= 54000000
                   for k in ('command_ticks','reset_ticks'))
            or any(type(sensor_input[k]) is not int for k in ('frame_period_ticks','frame_active_ticks'))
            or not 0 < sensor_input['frame_active_ticks'] < sensor_input['frame_period_ticks'] <= 54000000
            or type(sensor_input.get('single_read_descriptor', False)) is not bool
            or (read_gate := catalog_blocks.image_sensor_read_gate(body['id'], sensor_input)) is None
            or not 0 <= (read_gate['register'] if type(read_gate['register']) is int else number(read_gate['register'])) <= 65535
            or type(read_gate['mask']) is not int or not 1 <= read_gate['mask'] <= 255))):
        raise ProfileError('Unsupported XP4 imaging wiring or sensor inputs')
    if ibuf is not None and (
            number(ibuf.base) != 0xfff70000
            or number(next(region for region in soc['memory_regions']
                           if region['id'] == ibuf.device['sram_region_id'])['base']) != 0xfff10000
            or number(ibuf.device['bank_bytes']) != 0x7000
            or type(ibuf.interrupt()) is not int or not 32 <= ibuf.interrupt() < 512
            or type(ibuf.device.get('reset_ticks')) is not int or not 1 <= ibuf.device['reset_ticks'] <= 54000000
            or not isinstance(sensor_input.get('statistics_scene'), dict)):
        raise ProfileError('Unsupported XP4 input-buffer wiring or statistics scene')
    lcdc = [row for row in catalog_blocks.with_device(soc, 'display', overrides)
            if 'pixel_clock_ticks' in row.device]
    movdc = catalog_blocks.with_device(soc, 'movdc', overrides)
    frame_input = body.get('processed_frame_input')
    if ((bool(movdc) != (frame_input is not None)) or (movdc and (
            not isinstance(frame_input, dict)
            or type(frame_input['frame_period_ticks']) is not int
            or not 2 <= frame_input['frame_period_ticks'] <= 54000000
            or type(frame_input['luma']) is not int or not 16 <= frame_input['luma'] <= 235
            or len(movdc) > 2 or len({number(w.base) for w in movdc}) != len(movdc)
            or len({w.interrupt() for w in movdc}) != len(movdc)
            or any(number(w.base) not in (0xfff72000, 0xfff73000)
                   or type(w.interrupt()) is not int or not 32 <= w.interrupt() < 512
                   or type(w.device['reset_ticks']) is not int
                   or not 1 <= w.device['reset_ticks'] < frame_input['frame_period_ticks'] for w in movdc)))):
        raise ProfileError('Unsupported XP4 MOVDC wiring or processed-frame input')
    dmp = catalog_blocks.device(soc, 'dmp', overrides)
    # The DMP renderer sits at 0xfffd0000 on XP4 and 0xfff88000 on the X-Processor Pro.
    if dmp is not None and (number(dmp.base) != (0xfffd0000 if flash_controller is None else 0xfff88000)
            or number(dmp.size) != 0x3000 or not 32 <= number(dmp.interrupt()) < 512):
        raise ProfileError('Unsupported XP4 DMP wiring')
    frames = next((row for row in catalog_blocks.with_device(soc, 'display', overrides)
                   if 'period_ticks' in row.device), None)
    if frames is not None and (flash_controller is None
            or not frames.lines() or len(set(frames.lines())) != len(frames.lines())
            or any(type(i) is not int or not 32 <= i < 512 for i in frames.lines())
            or type(frames.device['period_ticks']) is not int or not 1 <= frames.device['period_ticks'] <= 1 << 32):
        raise ProfileError('Unsupported X-Processor Pro display frame interrupts')
    if frames is not None and 'timing' in frames.device:
        timing = frames.device['timing']
        if (len(frames.lines()) != 6 or any(n > 255 for n in frames.lines())
                or len(timing['bases']) != 2 or len(set(timing['bases'])) != 2
                or any(type(b) is not int or b & 0xfff or not 0xfff10000 <= b < 0xfff80000 for b in timing['bases'])
                or not 4 <= frames.device['period_ticks'] <= (2**63 - 1) // 3
                or type(timing['stop_ticks']) is not int or not 1 <= timing['stop_ticks'] < 2**63):
            raise ProfileError('Unsupported X-Processor Pro display timing banks')
    pll_clocks = catalog_blocks.device(soc, 'pll_clocks', overrides)
    if pll_clocks is not None and (flash_controller is None
            or number(pll_clocks.base) != 0xfff0b000 or number(pll_clocks.size) != 0x1000
            or type(pll_clocks.device['lock_ticks']) is not int or not 1 <= pll_clocks.device['lock_ticks'] <= 1 << 32):
        raise ProfileError('Unsupported X-Processor Pro clock bank')
    pll_input = body.get('pll_input')
    if pll_input is not None and (pll_clocks is None
            or len(set(pll_input['running'])) != len(pll_input['running'])
            or any(type(i) is not int or not 0 <= i < 5 for i in pll_input['running'])):
        raise ProfileError('Unsupported running PLLs')
    imaging_control = catalog_blocks.device(soc, 'imaging_control', overrides)
    if imaging_control is not None and (flash_controller is None
            or number(imaging_control.base) != 0xfff39000 or number(imaging_control.size) != 0x1000):
        raise ProfileError('Unsupported X-Processor Pro imaging control')
    hdmi_tx = catalog_blocks.device(soc, 'hdmi_tx', overrides)
    if hdmi_tx is not None and (flash_controller is None
            or number(hdmi_tx.base) != 0xf8000000 or number(hdmi_tx.size) != 0x20000):
        raise ProfileError('Unsupported HDMI transmitter')
    frame_sync = catalog_blocks.device(soc, 'frame_sync', overrides)
    if frame_sync is not None and (imaging_control is None
            or number(frame_sync.base) != 0xfff38000 or number(frame_sync.size) != 0x1000
            or number(frame_sync.device['interrupts']) != 0xfff39140
            or type(frame_sync.device['period_ticks']) is not int or not 1 <= frame_sync.device['period_ticks'] <= 1 << 32
            or len({s['status_bit'] for s in frame_sync.device['sources']}) != len(frame_sync.device['sources'])
            or any(s['status_bit'] not in (0, 8, 16)
                   or type(frame_sync.interrupt(f"frame-status-{s['status_bit']}")) is not int
                   or not 32 <= frame_sync.interrupt(f"frame-status-{s['status_bit']}") < 512
                   for s in frame_sync.device['sources'])):
        raise ProfileError('Unsupported X-Processor Pro frame sync')
    statistics = catalog_blocks.device(soc, 'imaging_statistics', overrides)
    if statistics is not None and (frame_sync is None
            or number(statistics.base) != 0xfff54000 or number(statistics.size) != 0x200
            or type(statistics.interrupt()) is not int or not 32 <= statistics.interrupt() < 512
            or statistics.device['period_ticks'] != frame_sync.device['period_ticks']):
        raise ProfileError('Unsupported X-Processor Pro imaging statistics')
    zone_statistics = body.get('zone_statistics')
    if zone_statistics is not None:
        zone_statistics = dict(zone_statistics, buffers=[
            dict(b, words=statistics_words(root, b)) for b in zone_statistics.get('buffers', [])])
        body = dict(body, zone_statistics=zone_statistics)
    if zone_statistics is not None and (statistics is None
            or len(zone_statistics['zone_sums']) != 3
            or any(type(v) is not int or not 0 <= v < 1 << 32 for v in zone_statistics['zone_sums'])
            or len({b['output'] for b in zone_statistics.get('buffers', [])}) != len(zone_statistics.get('buffers', []))
            or any(b['output'] not in range(0x1b8, 0x1e8, 4) or b['output'] == 0x1cc or not b['words']
                   or any(type(v) is not int or not 0 <= v < 1 << 32 for v in b['words'])
                   for b in zone_statistics.get('buffers', []))):
        raise ProfileError('Unsupported X-Processor Pro statistics scene')
    image = body.get('live_view_image')
    register_blocks = sorted(catalog_blocks.with_device(soc, 'register_block', overrides),
                             key=lambda row: (row.device.get('order') is None,
                                              row.device.get('order', 0)))
    if image is not None and (
            not any(number(b.base) == number(image['unit']) and b.device.get('frames')
                    for b in register_blocks)
            or type(image['lines']) is not int or not 1 <= image['lines'] <= 4096
            or len(image['ycbcr']) != 3 or any(type(v) is not int or not 0 <= v < 256 for v in image['ycbcr'])):
        raise ProfileError('Unsupported X-Processor Pro live-view image')
    face = catalog_blocks.device(soc, 'face_detection', overrides)
    # X-Processor Pro 0xfff71000 (X-T20 2.11), X-Processor 4 0xfff7c000 (X-T3 5.11).
    face_base = 0xfff7c000 if soc['id'] == 'xp4' else 0xfff71000
    if face is not None and (number(face.base) != face_base or number(face.size) != 0x1000
            or type(face.interrupt()) is not int or not 32 <= face.interrupt() < 512
            or type(face.device['run_ticks']) is not int or face.device['run_ticks'] <= 0):
        raise ProfileError('Unsupported face detection engine')
    register_spans = sorted((number(b.base), number(b.base) + number(b.size)) for b in register_blocks)
    if register_blocks and (
            any(left[1] > right[0] for left, right in zip(register_spans, register_spans[1:]))
            or not all(_register_block(b, frame_sync) for b in register_blocks)):
        raise ProfileError('Unsupported register blocks')
    reset_gates = catalog_blocks.device(soc, 'reset_gates', overrides)
    if reset_gates is not None and (flash_controller is None
            or number(reset_gates.base) != 0xfff0a000 or number(reset_gates.size) != 0x1000):
        raise ProfileError('Unsupported X-Processor Pro reset gates')
    # X-Processor Pro SD channel n is at 0xfff92000 + 0x1000 * n, its SDHCI bank at
    # +0x200 for channel 0 and +0x100 otherwise.
    xpp_sd_channels = catalog_blocks.with_device(soc, 'xpp_sd', overrides)
    if xpp_sd_channels and (flash_controller is None or reset_gates is None
            or len({c.device['reset_channel'] for c in xpp_sd_channels}) != len(xpp_sd_channels)
            or any(not 0 <= c.device['reset_channel'] <= 2
                   or number(c.base) != 0xfff92000 + 0x1000 * c.device['reset_channel']
                   or number(c.size) != 0x1000
                   or c.device['register_offset'] != (0x200 if c.device['reset_channel'] == 0 else 0x100)
                   or type(c.device['update_offset']) is not int
                   or type(c.interrupt()) is not int or not 32 <= c.interrupt() < 512
                   or any(type(c.device[k]) is not int or not 1 <= c.device[k] <= 1 << 32
                          for k in ('transfer_ticks', 'clock_ticks', 'reset_ticks'))
                   for c in xpp_sd_channels)):
        raise ProfileError('Unsupported X-Processor Pro SD channel')
    xpp_sd_bases = {number(c.base) for c in xpp_sd_channels}
    all_slot_cards = body.get('sd_cards') or []
    xpp_sd_cards = [c for c in all_slot_cards if number(c['host_base']) in xpp_sd_bases]
    if (any(number(c.base) == 0xfff92000 for c in xpp_sd_channels)
            and not any(number(c['host_base']) == 0xfff92000 for c in xpp_sd_cards)
            or any(c['card']['format']['filesystem'] != 'fat32' or type(c['card']['high_speed']) is not bool
                   or not 1 <= c['card']['rca'] < 1 << 16 or not 0x10000 <= c['card']['sectors'] < 1 << 32
                   or 'present' in c
                   for c in xpp_sd_cards)):
        raise ProfileError('Unsupported SD card input')
    sd_hosts = catalog_blocks.with_device(soc, 'sd_host', overrides)
    sd_slot_cards = [c for c in all_slot_cards if number(c['host_base']) not in xpp_sd_bases]
    sd_host_bases = [number(host.base) for host in sd_hosts]
    if (any(base not in (0xfffc4000, 0xfffc8000, 0xfffcc000) for base in sd_host_bases)
            or len(set(sd_host_bases)) != len(sd_host_bases)
            or any(number(host.size) != 0x1000
                   or any(type(host.device[k]) is not int or not 1 <= host.device[k] <= 1 << 32 for k in ('transfer_ticks', 'clock_ticks'))
                   or host.interrupt() is not None and (type(host.interrupt()) is not int or not 32 <= host.interrupt() < 512)
                   for host in sd_hosts)
            or len({number(c['host_base']) for c in sd_slot_cards}) != len(sd_slot_cards)
            or any(number(c['host_base']) not in sd_host_bases
                   or c['card']['format']['filesystem'] != 'fat32' or type(c['card']['high_speed']) is not bool
                   or not 1 <= c['card']['rca'] < 1 << 16 or not 0x10000 <= c['card']['sectors'] < 1 << 32
                   or type(c.get('present', True)) is not bool
                   for c in sd_slot_cards)):
        raise ProfileError('Unsupported SD host or slot card')
    xpp_i2c = catalog_blocks.with_device(soc, 'i2c', overrides)
    if xpp_i2c and (flash_controller is None
            or number(xpp_i2c[0].base) != 0xfff1f000
            or (len(xpp_i2c) > 1 and number(xpp_i2c[1].base - xpp_i2c[0].base) != 0x1000)
            or number(xpp_i2c[0].size) != 0x1000 or not 1 <= len(xpp_i2c) <= 8
            or any(type(bus.interrupt()) is not int or not 32 <= bus.interrupt() < 512 for bus in xpp_i2c)
            or not 1 <= xpp_i2c[0].device['fifo_depth'] <= 256
            or any(type(xpp_i2c[0].device[k]) is not int or not 1 <= xpp_i2c[0].device[k] <= 1 << 32
                   for k in ('clock_hz', 'tick_hz'))):
        raise ProfileError('Unsupported X-Processor Pro I2C buses')
    i2c_parts = body.get('i2c_parts') or []
    if i2c_parts and not xpp_i2c or len({(p['bus'], p['address']) for p in i2c_parts}) != len(i2c_parts) or any(
            not 0 <= p['bus'] < len(xpp_i2c) or not 0 <= p['address'] < 0x80 or p['width'] not in (1, 2)
            or type(p['little_endian']) is not bool or type(p['select_mask']) is not int or not 1 <= p['select_mask'] < 0x100
            or len({r for r, _ in p['registers']}) != len(p['registers'])
            or any(not 0 <= r < 0x100 or not 0 <= v < 1 << 8 * p['width'] for r, v in p['registers'])
            for p in i2c_parts):
        raise ProfileError('Unsupported I2C part input')
    dram_controller = catalog_blocks.device(soc, 'dram_controller', overrides)
    if dram_controller is not None and (flash_controller is None
            or number(dram_controller.base) != 0xfff0e000 or number(dram_controller.size) != 0x1000):
        raise ProfileError('Unsupported X-Processor Pro DRAM controller')
    power_control = catalog_blocks.device(soc, 'power_control', overrides)
    if power_control is not None and (flash_controller is None
            or number(power_control.base) != 0xfff10000 or number(power_control.size) != 0x1000):
        raise ProfileError('Unsupported X-Processor Pro power control')
    dram_alias = soc.get('dram_alias')
    if dram_alias is not None and (flash_controller is None or number(dram_alias) != 0x40000000):
        raise ProfileError('Unsupported X-Processor Pro DRAM alias')
    xpp_usb = catalog_blocks.device(soc, 'xpp_usb', overrides)
    # The X-Processor Pro controller sits at 0xffe00000 behind the flash controller; the
    # X-Processor 4 body places the same DesignWare device at its own base.
    if xpp_usb is not None and (
            (soc['id'] != 'xp4' and (flash_controller is None or number(xpp_usb.base) != 0xffe00000))
            or number(xpp_usb.size) != 0x10000
            or any(type(xpp_usb.device[k]) is not int or not 0 < xpp_usb.device[k] for k in ('command_ticks', 'transaction_ticks'))
            or type(xpp_usb.interrupt()) is not int or not 0 < xpp_usb.interrupt()):
        raise ProfileError('Unsupported USB controller')
    usb_cable = body.get('usb_cable')
    if usb_cable is not None and (xpp_usb is None or
            any(type(usb_cable[k]) is not int for k in ('vbus_bank', 'vbus_pin'))
            or not 0 <= usb_cable['vbus_bank'] < 16 or not 0 <= usb_cable['vbus_pin'] < 16
            or usb_cable['speed'] not in ('high', 'super')):
        raise ProfileError('Unsupported USB cable input')
    dram_refresh = body.get('dram_refresh')
    if (dram_refresh is None) != (dram_controller is None) or dram_refresh is not None and (
            type(dram_refresh['level']) is not int or not 0 <= dram_refresh['level'] < 8):
        raise ProfileError('Unsupported DRAM refresh input')
    outputs = [row for row in catalog_blocks.with_device(soc, 'display', overrides)
               if any(key in row.device for key in ('set_bits', 'clear_bits', 'scanout', 'handshake_ticks'))]
    outputs += catalog_blocks.with_device(soc, 'display_output', overrides)
    outputs.sort(key=lambda row: (row.device.get('order') is None, row.device.get('order', 0)))
    def status_bits(output, key):
        return [(number(b['offset']), number(b['mask'])) for b in output.device.get(key, ())]
    if outputs and (flash_controller is None
            or len({number(o.base) for o in outputs}) != len(outputs)
            or any(number(o.base) & 0xfff or not number(o.size) or number(o.size) & 0xfff
                   or number(o.size) > 0x10000
                   or any(off & 3 or off >= number(o.size) or not 0 < mask < 1 << 32
                          for key in ('set_bits', 'clear_bits') for off, mask in status_bits(o, key))
                   or ('handshake_ticks' in o.device and (type(o.device['handshake_ticks']) is not int
                       or not 1 <= o.device['handshake_ticks'] <= 1 << 32
                       or any(number(b['offset']) == 0 for key in ('set_bits', 'clear_bits')
                              for b in o.device.get(key, ()))))
                   or ('scanout' in o.device and (number(o.size) <= 0x23c
                       or type(o.device['scanout']['output']) is not int or not 0 <= o.device['scanout']['output'] < 4
                       or type(o.device['scanout']['period_ticks']) is not int or o.device['scanout']['period_ticks'] <= 0))
                   for o in outputs)
            or len({o.device['scanout']['output'] for o in outputs if 'scanout' in o.device})
               != sum('scanout' in o.device for o in outputs)):
        raise ProfileError('Unsupported X-Processor Pro display outputs')
    if (len(lcdc) > 2 or len({number(b.base) for b in lcdc}) != len(lcdc)
            or any(number(b.base) not in (0xfff7a000, 0xfffa9000)
                   or type(b.device['pixel_clock_ticks']) is not int or not 1 <= b.device['pixel_clock_ticks'] <= 1024
                   or b.device.get('picture_layout') not in (None, 'abgr8888-straight')
                   or b.device.get('video_layout') not in (None, 'yycbcr422')
                   or b.device.get('overlay_layout') not in (None, 'yycbcr422')
                   or len(b.lines()) != 2 or len(set(b.lines())) != 2
                   or any(type(i) is not int or not 32 <= i < 512 for i in b.lines())
                   for b in lcdc)):
        raise ProfileError('Unsupported XP4 LCDC timing wiring')
    pins = body.get('spi_inputs', {})
    def _unknown_spi_peer(pin):
        if 'unknown_peer' not in pin:
            return False
        if pin['unknown_peer'] is not True:
            return None
        if {'level', 'power_registers', 'power_checksum_registers', 'stabilizer_link'} & pin.keys():
            return None
        return True
    if set(spi) != set(pins) or any(
            port not in tuple(map(str, range(7)))
            or number(controller.base) != 0xfff32000 + int(port) * 0x1000
            or controller.device.get('parent_clock_ticks') != 1
            or (unknown := _unknown_spi_peer(pins[port])) is None
            or (not unknown and pins[port].get('level') not in ('low', 'high'))
            for port, controller in spi.items()):
        raise ProfileError('Unsupported XP4 SPI wiring or input pin')
    dotlcd = body.get('xp4_dotlcd')
    if dotlcd is not None and (
            flash is None
            or not isinstance(dotlcd, dict)
            or type(dotlcd.get('delay_ticks')) is not int or not 1 <= dotlcd['delay_ticks'] <= 54_000_000
            or type(dotlcd.get('transfer_bytes')) is not int
            or not 1 <= dotlcd['transfer_bytes'] <= 16 * 1024 * 1024
            or dotlcd['transfer_bytes'] % 4 != 0
            or type(dotlcd.get('never_complete', False)) is not bool
            or type(dotlcd.get('force_error', False)) is not bool):
        raise ProfileError('Unsupported XP4 dot-LCD input')
    bank_commands = catalog_blocks.with_device(soc, 'bank_command', overrides)
    if any(number(b.size) != 4 or number(b.base) & 3 for b in bank_commands):
        raise ProfileError('Unsupported XP4 bank command register')
    power = [(port, pin['power_registers']) for port,pin in pins.items() if 'power_registers' in pin]
    if (len(power) > 1 or any(gpio is None
            or type(peer['chip_select']['port']) is not int or not 0 <= peer['chip_select']['port'] < 16
            or type(peer['chip_select']['pin']) is not int or not 0 <= peer['chip_select']['pin'] < 16
            or type(peer['chip_select']['active_high']) is not bool
            or not {'0','1','2','3','32','34','35'} <= set(peer['inputs'])
            or peer['inputs'].get('32') not in (0,32768)
            or type(peer.get('rtc_ticks_per_second')) is not int or not 1 <= peer['rtc_ticks_per_second'] <= 1000000000
            or any(int(k) not in (*range(7),16,21,24,27,32,34,35) or type(v) is not int
                   or not 0 <= v <= (1023 if 3 <= int(k) <= 6 else 65535) for k,v in peer['inputs'].items())
            for port,peer in power)):
        raise ProfileError('Unsupported XP4 power SPI register inputs or GPIO wiring')

    checksum_power = [pin['power_checksum_registers'] for pin in pins.values()
                      if 'power_checksum_registers' in pin]
    if (len(power) + len(checksum_power) > 1 or any(gpio is None
            or type(peer['chip_select']['port']) is not int or not 0 <= peer['chip_select']['port'] < 16
            or type(peer['chip_select']['pin']) is not int or not 0 <= peer['chip_select']['pin'] < 16
            or type(peer['chip_select']['active_high']) is not bool
            or not isinstance(peer.get('disable_writes'), list)
            or any(not isinstance(row, dict) or set(row) != {'register', 'value'}
                   or type(row['register']) is not int or not 0 <= row['register'] <= 127
                   or type(row['value']) is not int or row['value'] != 0
                   for row in peer['disable_writes'])
            or len({row['register'] for row in peer['disable_writes']}) != len(peer['disable_writes'])
            or not isinstance(peer.get('retained_registers'), list)
            or any(type(r) is not int or not 0 <= r <= 127 for r in peer['retained_registers'])
            or len(set(peer['retained_registers'])) != len(peer['retained_registers'])
            or set(peer['retained_registers']) & {row['register'] for row in peer['disable_writes']}
            or any(not 0 <= int(k) <= 127 or type(v) is not int or not 0 <= v <= 65535
                   for k,v in peer['inputs'].items()) for peer in checksum_power)):
        raise ProfileError('Unsupported XP4 checksum power SPI inputs or GPIO wiring')
    for peer in checksum_power:
        if 'rtc' not in peer:
            continue
        rtc = peer['rtc']
        roles = ('control','read_low','read_high','stage_low','stage_high')
        keys = set(roles) | {'commit_value','valid_mask','retained_valid_mask','strobe','initial_control','initial_seconds','ticks_per_second'}
        if (not isinstance(rtc,dict) or set(rtc) - _RTC_OPTIONS != keys
                or any(type(rtc[key]) is not int for key in keys - {'strobe'})
                or not _valid_rtc_options(rtc)
                or not isinstance(rtc['strobe'],dict)
                or set(rtc['strobe'])!={'mask','set_through_ticks','clear_from_ticks'}
                or any(type(v) is not int for v in rtc['strobe'].values())
                or any(not 0<=rtc[k]<=127 for k in roles)
                or len({rtc[k] for k in roles})!=len(roles)
                or not 0<rtc['valid_mask']<=65535 or rtc['valid_mask'] & (rtc['valid_mask']-1)
                or not 0<rtc['retained_valid_mask']<=65535 or rtc['retained_valid_mask'] & (rtc['retained_valid_mask']-1)
                or rtc['retained_valid_mask'] & rtc['valid_mask']
                or not 0<rtc['strobe']['mask']<=65535 or rtc['strobe']['mask'] & (rtc['strobe']['mask']-1)
                or rtc['strobe']['mask'] & (rtc['valid_mask'] | rtc['retained_valid_mask'])
                or rtc['commit_value'] != rtc['valid_mask'] | rtc['strobe']['mask']
                or not 0<=rtc['strobe']['set_through_ticks']<rtc['strobe']['clear_from_ticks']<2**64
                or rtc['initial_control']!=0 or rtc['initial_seconds']!=0
                or not 1<=rtc['ticks_per_second']<=1_000_000_000
                or {rtc[k] for k in roles} & {int(k) for k in peer['inputs']}
                or {rtc[k] for k in roles} & {r['register'] for r in peer['disable_writes']}
                or {rtc[k] for k in roles} & set(peer['retained_registers'])
                or not set(rtc.get('retained_commit_group', ())) <= set(peer['retained_registers'])):
            raise ProfileError('Unsupported XP4 staged RTC law or overlapping input')

    # The in-body stabilizer controller: its GPIO wiring, a declared boot delay and command reply data by id.
    is_pad = lambda p: (isinstance(p, dict) and set(p) == {'port', 'pin'}
                        and all(type(p[k]) is int and 0 <= p[k] < 16 for k in ('port', 'pin')))
    for port, link in [(port, pin['stabilizer_link']) for port, pin in pins.items() if 'stabilizer_link' in pin]:
        select = link.get('select')
        if (gpio is None or {'power_registers', 'power_checksum_registers'} & pins[port].keys()
                or not isinstance(select, dict) or set(select) != {'port', 'pin', 'active_high'}
                or not is_pad({'port': select['port'], 'pin': select['pin']})
                or type(select['active_high']) is not bool
                or not isinstance(link.get('power'), list) or not 1 <= len(link['power']) <= 8
                or not all(is_pad(p) for p in (link.get('reset'), link.get('ready'), *link['power']))
                or len({(p['port'], p['pin']) for p in (select, link['reset'], link['ready'], *link['power'])})
                   != 3 + len(link['power'])
                or type(link.get('boot_ticks')) is not int or not 1 <= link['boot_ticks'] <= 1 << 38
                or any(not k.isdigit() or not 0 <= int(k) < 512 or type(v) is not int or not 0 <= v <= 0xffff
                       for k, v in (link.get('replies') or {}).items())
                or not isinstance(link.get('loader', {}), dict)):
            raise ProfileError('Unsupported XP4 stabilizer link wiring, boot delay or replies')

    if flash is not None:
        dma = catalog_blocks.device(soc, 'dma', overrides)
        chip = body.get('serial_flash', {})
        aperture = catalog_blocks.block(soc, flash.device['aperture_block_id'], overrides)
        aperture_size = flash.device.get('aperture_size', aperture.size)
        mux = dma and catalog_blocks.block(soc, dma.device['request_mux_block_id'], overrides)
        if (number(flash.base) != 0xfffd8000 or number(aperture.base) != 0xf0000000
                or number(aperture_size) != 0x08000000 or dma is None or number(dma.base) != 0xfffe0000
                or mux is None or number(mux.base) != 0xfff4a500 or dma.device.get('channels') != 16
                or len(dma.lines()) != 16 or chip.get('contents') != 'registered-update'):
            raise ProfileError('Unsupported XP4 storage wiring or backing input')
    if flash_controller is not None:
        aperture = catalog_blocks.block(soc, flash_controller.device['aperture_block_id'], overrides)
        aperture_size = flash_controller.device.get('aperture_size', aperture.size)
        pl330 = catalog_blocks.device(soc, 'pl330', overrides)
        routes = pl330.lines() if pl330 is not None else []
        if (number(flash_controller.base) != 0xfff14000
                or number(aperture.base) != 0xf0000000
                or number(aperture_size) != 0x08000000
                or catalog_blocks.device(soc, 'dma', overrides) is not None
                or pl330 is None or number(pl330.base) != 0xfff18000 or len(routes) != 8
                or any(type(r) is not int or not 32 <= r < 512 for r in routes)
                or any(type(pl330.device.get(k)) is not int or not 1 <= pl330.device[k] <= 1 << 20
                       for k in ('setup_ticks', 'bytes_per_tick'))
                or body.get('flash_aperture', {}).get('contents') != 'registered-update'):
            raise ProfileError('Unsupported X-Processor Pro storage wiring or backing input')
        irq, nor = flash_controller.interrupt(), body['flash_aperture'].get('nor')
        if ((irq is not None and (type(irq) is not int or not 32 <= irq < 512 or irq in routes))
                or (nor is not None and (
                    nor.get('chip_select') not in (0, 1)
                    or type(nor.get('enhanced_volatile_reset')) is not int
                    or not 0 <= nor['enhanced_volatile_reset'] <= 255
                    or nor.get('page_bytes') not in (1 << n for n in range(13))
                    or any(type(nor.get(k)) is not int or not 1 <= nor[k] <= 1 << 32
                           for k in ('register_write_ticks', 'erase_ticks', 'page_ticks'))))):
            raise ProfileError('Unsupported X-Processor Pro flash interrupt or NOR input')
    serial = catalog_blocks.with_device(soc, 'serial_port', overrides)
    if serial and (flash_controller is None or [number(b.base) for b in serial]
                               != [0xfff28000 + n * 0x1000 for n in range(7)]):
        raise ProfileError('Unsupported X-Processor Pro serial port wiring')
    sub_cpu = body.get('sub_cpu')
    if sub_cpu is not None:
        registers = sub_cpu['registers']
        numbers = [r['register'] for r in registers]
        if (not serial or number(sub_cpu['port']) not in [number(b.base) for b in serial]
                or any(type(r[k]) is not int for r in registers for k in ('register', 'value'))
                or any(not 0 <= r['register'] < 128 or not 0 <= r['value'] < 256 for r in registers)
                or len(set(numbers)) != len(numbers)):
            raise ProfileError('Unsupported X-Processor Pro sub-CPU input')
        header = sub_cpu.get('profile_header')
        if header is not None and (type(header) is not int or not 0 <= header <= 128 - 16
                                   or any(header <= n < header + 16 for n in numbers)):
            raise ProfileError('Unsupported X-Processor Pro sub-CPU profile header')
        clock = sub_cpu.get('clock')
        if clock is not None and (any(type(clock[k]) is not int for k in ('first', 'hold', 'seconds', 'ticks_per_second'))
                                  or not 0 <= clock['first'] <= 128 - 4 or not 0 <= clock['hold'] < 128
                                  or clock['first'] <= clock['hold'] < clock['first'] + 4
                                  or not 0 <= clock['seconds'] < 1 << 32 or clock['ticks_per_second'] <= 0
                                  or any(clock['first'] <= n < clock['first'] + 4 or n == clock['hold'] for n in numbers)):
            raise ProfileError('Unsupported X-Processor Pro sub-CPU clock')
    gauge = body.get('battery_gauge')
    if gauge is not None:
        registers = gauge['registers']
        numbers = [r['register'] for r in registers]
        if (not serial or number(gauge['port']) not in [number(b.base) for b in serial]
                or (sub_cpu is not None and number(gauge['port']) == number(sub_cpu['port']))
                or any(type(r[k]) is not int for r in registers for k in ('register', 'value'))
                or any(not 0 <= r['register'] < 256 or r['register'] & 1 or not 0 <= r['value'] < 0x10000
                       for r in registers)
                or len(set(numbers)) != len(numbers)):
            raise ProfileError('Unsupported X-Processor Pro battery gauge input')
    idle = [number(p['port']) for p in body.get('idle_serial_ports', [])]
    if idle and (not serial or len(set(idle)) != len(idle)
                 or any(p not in [number(b.base) for b in serial] for p in idle)
                 or any(p in idle for p in (sub_cpu and number(sub_cpu['port']), gauge and number(gauge['port'])))):
        raise ProfileError('Unsupported X-Processor Pro idle serial port')
    lens = body.get('lens')
    if lens is not None:
        page = bytes.fromhex(lens['page']) if isinstance(lens['page'], str) else b''
        sub_port = sub_cpu and number(sub_cpu['port'])
        if (not serial or reset_gates is None or gpio is None
                or number(lens['port']) not in [number(b.base) for b in serial]
                or number(lens['port']) in (sub_port, gauge and number(gauge['port']), *idle)
                or not 1 <= len(page) <= 0x80
                or len({c for c, _ in lens['replies']}) != len(lens['replies'])
                or any(not 0 <= c < 0x200 or not 0 <= d < 0x10000 for c, d in lens['replies'])
                or not (0 <= lens['power'][0] < 16 and 0 <= lens['power'][1] < 5 and 0 <= lens['power'][2] < 16)
                or not all(0 <= x < 16 for x in lens['ready']) or not 0 <= lens['line'] < 16
                or any(not (0 <= b < 16 and 0 <= p < 16 and type(h) is bool) for b, p, h in lens['contacts'])
                or any(type(lens[k]) is not int or lens[k] <= 0
                       for k in ('ready_ticks', 'release_ticks', 'drive_ticks', 'poll_ticks'))):
            raise ProfileError('Unsupported X-mount lens input')
        registration = lens.get('registration')
        if registration is not None:
            regions = sorted(registration['regions'])
            # Region starts follow the body's media-record layout, not flash erase
            # sectors: the X-Processor Pro media record areas place registration blocks
            # on 2 KiB boundaries, and the records are only ever copied verbatim.
            if (not re.fullmatch(r'[a-z0-9]+(?:-[a-z0-9]+)*', registration['asset'])
                    or not re.fullmatch(r'[0-9a-f]{64}', registration['sha256'])
                    or not regions or any(start & 0x1fff or size <= 0 for start, size in regions)
                    or any(a + n > b for (a, n), (b, _) in zip(regions, regions[1:]))):
                raise ProfileError('Unsupported X-mount lens registration')
    shutter = body.get('shutter')
    if shutter is not None:
        pin = lambda p: len(p) == 2 and all(type(x) is int and 0 <= x < 16 for x in p)
        if (gpio is None or (xpp and reset_gates is None) or not pin(shutter['mode']) or not 0 <= shutter['mode'][1] < 8
                or shutter['mode'][1] == 5 or not pin(shutter['motor']) or shutter['motor'][0] == shutter['motor'][1]
                or not shutter['sensors'] or not all(pin(p) for p in shutter['sensors'])
                or not 0 <= shutter['line'] < 16 or len(shutter['positions']) < 2
                or any(len(p) != len(shutter['sensors']) or not all(type(x) is bool for x in p)
                       for p in shutter['positions'])
                or any(type(shutter[k]) is not int or shutter[k] <= 0 for k in ('step_ticks', 'poll_ticks'))):
            raise ProfileError('Unsupported X-Processor Pro shutter input')
    stabilizer = body.get('stabilizer')
    if stabilizer is not None:
        pin = lambda p: len(p) == 2 and all(type(x) is int and 0 <= x < 16 for x in p)
        power = stabilizer['power']
        commands = [r[0] for r in stabilizer['replies']]
        if (gpio is None or reset_gates is None or len(power) != 3
                or not serial or number(stabilizer['port']) not in [number(b.base) for b in serial]
                or (lens is not None and number(lens['port']) == number(stabilizer['port']))
                or any(len(r) != 2 or not 0 <= r[0] < 0x200 or not 0 <= r[1] < 0x10000
                       for r in stabilizer['replies'])
                or len(set(commands)) != len(commands)
                or not pin([power[0], power[2]]) or not 0 <= power[1] < 5 or not pin(stabilizer['ready'])
                or not 0 <= stabilizer['line'] < 16
                or any(type(stabilizer[k]) is not int or stabilizer[k] <= 0
                       for k in ('ready_ticks', 'release_ticks', 'poll_ticks'))):
            raise ProfileError('Unsupported X-Processor Pro stabilizer input')
    stepper = body.get('stepper_driver')
    stepper_lines = []
    if stepper is not None:
        pad = lambda p: (type(p) is list and len(p) == 3 and all(type(x) is int and 0 <= x < 16 for x in p))
        motors = stepper.get('motors') or []
        commands = [number(m.get('command')) for m in motors]
        stepper_lines = [m[k][2] for m in motors for k in ('busy', 'sensor') if m.get(k) is not None]
        if (gpio is None or reset_gates is None or not motors or len(set(commands)) != len(commands)
                or any(c & 0x0fff or not 0 <= c <= 0xffff for c in commands)
                or any(m.get('busy') is not None and not pad(m['busy']) for m in motors)
                or any(m.get('sensor') is not None and not (pad(m['sensor'][:3]) and len(m['sensor']) == 4
                       and type(m['sensor'][3]) is int and m['sensor'][3] > 0) for m in motors)
                or len(set(stepper_lines)) != len(stepper_lines)
                or type(stepper.get('step_ticks')) is not int or stepper['step_ticks'] <= 0):
            raise ProfileError('Unsupported X-Processor Pro stepper driver input')
    key_lines = body.get('key_lines')
    if key_lines is not None:
        taken = ({body[k]['line'] for k in ('lens', 'shutter', 'stabilizer') if body.get(k) is not None}
                 | set(stepper_lines))
        lines = [k[0] for k in key_lines['lines']]
        if (gpio is None or reset_gates is None or not key_lines['lines']
                or any(len(k) != 3 or not all(type(x) is int and 0 <= x < 16 for x in k) for k in key_lines['lines'])
                or len(set(lines)) != len(lines) or taken & set(lines)
                or type(key_lines['poll_ticks']) is not int or key_lines['poll_ticks'] <= 0):
            raise ProfileError('Unsupported X-Processor Pro key lines input')
    gpio_interrupts = body.get('gpio_interrupts')
    if gpio_interrupts is not None:
        routes = gpio_interrupts['routes']
        # One pad may drive several lines (the X-T4 stabilizer's ready pad
        # raises one line while low and another while high); lines stay distinct.
        lines = [r['line'] for r in routes]
        if (gpio is None or not routes
                or any(not all(type(r[k]) is int for k in ('port', 'pin', 'line'))
                       or not (0 <= r['port'] < 16 and 0 <= r['pin'] < 16 and 32 <= r['line'])
                       or type(r['active_high']) is not bool for r in routes)
                or len(set(lines)) != len(lines)):
            raise ProfileError('Unsupported GPIO interrupt input')
    countdown_dials = body.get('countdown_dials')
    if countdown_dials is not None:
        dials = countdown_dials['dials']
        names = [d['control'] for d in dials]
        channels = [d['channel'] for d in dials]
        if (not dials or any(type(d['control']) is not str or not d['control']
                             or type(d['channel']) is not int or not 0 <= d['channel'] < 16
                             or type(d['phase_ticks']) is not int or d['phase_ticks'] <= 0
                             or type(d['rest_phase']) is not int or not 0 <= d['rest_phase'] <= 3 for d in dials)
                or len(set(names)) != len(names) or len(set(channels)) != len(channels)):
            raise ProfileError('Unsupported countdown timer dial input')
    adc_dials = body.get('adc_dials')
    if adc_dials is not None:
        dials = adc_dials['dials']
        names = [d['control'] for d in dials]
        channels = [channel for d in dials for channel in d['channels']]
        if (adc_input is None or xpp_adc or not dials
                or any(type(d['control']) is not str or not d['control']
                       or len(d['channels']) != 2
                       or any(type(channel) is not int or not 0 <= channel < 12 for channel in d['channels'])
                       or type(d['low']) is not int or type(d['high']) is not int or not 0 <= d['low'] < d['high'] <= 4095
                       or type(d['phase_ticks']) is not int or d['phase_ticks'] <= 0
                       or type(d['rest_phase']) is not int or not 0 <= d['rest_phase'] <= 3 for d in dials)
                or len(set(names)) != len(names) or len(set(channels)) != len(channels)
                or (countdown_dials is not None
                    and {d['control'] for d in countdown_dials['dials']} & set(names))):
            raise ProfileError('Unsupported ADC dial input')
    imaging_frames = body.get('imaging_frames')
    if imaging_frames is not None and (
            frame_sync is None or statistics is None
            or type(imaging_frames['period_ticks']) is not int or imaging_frames['period_ticks'] <= 0):
        raise ProfileError('Unsupported X-Processor Pro imaging frames input')
    unit = body['kernel_unit']
    specs = [s for s in entry['unpack'].get('raw_units', ()) if s['name'] == unit]
    # Locate the loader's physical images using update-authenticated facts.
    _, loader_facts, source = load_facts(entry['id'])
    load_map = loader_facts['facts']['load_map']['value']
    bias = number(entry['unpack'].get('flash_dat_bias', load_map['flash_dat_bias']))
    if load_map['flash_dat_bias'] != bias:
        raise ProfileError('Located loader and registry disagree on the flash/DAT bias')
    flash_block = flash if flash is not None else flash_controller
    aperture = catalog_blocks.block(soc, flash_block.device['aperture_block_id'], overrides)
    aperture_size = flash_block.device.get('aperture_size', aperture.size)
    if bias >= len(source) or len(source) - bias > number(aperture_size):
        raise ProfileError('Registered update exceeds declared NOR aperture')
    flash_image = source[bias:]
    if len(specs) == 1:
        spec, = specs
        records = registry.raw_records(entry, source)
        record = next(r for r in records if r['name'] == unit)
        # Unpacks a missing unit once, whichever processes ask for it together.
        kernel = registry.mapped_manifest(entry, unit=unit)
        if (len(kernel['sections']) != 1 or any(kernel['sections'][0][key] != expected
                for key, expected in [('address', record['address']), ('size', record['size']),
                                      ('sha256', spec['sha256'])])):
            raise ProfileError('Mapped kernel differs from registered update image')
    elif not specs and not entry['unpack'].get('raw_units'):
        kernels = [row for row in load_map['units'] if row['role'] == 'kernel']
        if len(kernels) != 1 or not kernels[0].get('entry'):
            raise ProfileError('Application-profile boot requires one located kernel entry')
        row, = kernels
        section = loader_section(root, entry, source, row, 'loader-kernel', executable=True)
        if not section['address'] <= row['entry'] < section['address'] + section['size']:
            raise ProfileError('Located kernel entry is outside the verified kernel image')
        spec = {'entry_point': hex(row['entry'])}
        kernel = {'sections': [section]}
    else:
        raise ProfileError('Declared kernel unit does not resolve uniquely')
    raw_regions = registry.resident_raw_records(entry, source)
    try:
        main = registry.mapped_manifest(entry)
    except registry.RegistryError:
        main = None
    if main is None or any(not any(s['name'] == r['name'] for s in main['sections']) for r in raw_regions):
        # The kernel unit unpacked above already wrote its raw unit; rewrite it with the rest.
        registry.unpack(entry, force=True)
        main = registry.mapped_manifest(entry)
    for record in raw_regions:
        matching = [s for s in main['sections'] if s['name'] == record['name']]
        if len(matching) != 1 or any(matching[0][key] != expected for key, expected in (
                ('address', record['address']), ('size', record['size']), ('sha256', record['sha256']))):
            raise ProfileError('Resident raw mapping differs from the registered update')
    # Match the stock loader's rooted overlay-group placement. Reuse the
    # SD transform's located source/decoder; never infer a destination from a
    # failed guest PC or add the arena row's repeated resident BSS a second time.
    arenas = [u for u in load_map['units'] if u['role'] == 'overlay-arena']
    if len(arenas) != 1:
        raise ProfileError('Application-profile loader requires one located overlay arena')
    overlay = loader_section(root, entry, source, arenas[0], 'loader-overlays', executable=True)
    # A full section map may already carry the banks of that arena (the X-T20
    # maps section 7 by bank). Keep the loader's copy once its bytes agree.
    arena = relative_path(root, overlay['file']).read_bytes()
    banks = [s for s in main['sections']
             if overlay['address'] <= s['address'] < overlay['address'] + overlay['size']]
    for bank in banks:
        offset = bank['address'] - overlay['address']
        if offset + bank['size'] > overlay['size']:
            raise ProfileError('Mapped overlay bank differs from the located overlay arena')
        if relative_path(root, bank['file']).read_bytes() != arena[offset:offset + bank['size']]:
            raise ProfileError('Mapped overlay bank differs from the located overlay arena')
    sections = kernel['sections'] + [s for s in main['sections'] if s not in banks] + [overlay]
    # Headerless compressed resources are loader inputs too. They need not be
    # executable corpus mappings, but the kernel-entry fixture must retain the
    # same resident bytes as the located stock load map.
    for unit in load_map['units']:
        if unit['role'] not in ('kernel', 'resident', 'resident-module'):
            continue
        data = source_bytes(source, unit['source'])
        address = unit['address']
        if any(s['address'] == address and s['size'] == len(data)
               and relative_path(root, s['file']).read_bytes() == data for s in sections):
            continue
        sections.append(loader_section(root, entry, source, unit, f"loader-section-{unit['id']}",
                                       executable=False))
    # XP4 normally copies the update's section table before entering the
    # kernel. Where the stock application dereferences its descriptor
    # pointer, the kernel-entry inputs declare the loader's original bytes,
    # including the table's original preload flag.
    if body['loader_handoff'].get('section_table'):
        if load_map.get('table_address') is None:
            raise ProfileError('Declared section table has no located loader table address')
        table_address = load_map['table_address']
        table_dat = load_map['table_dat']
        regions = loader_facts['facts']['ram_plans']['value']['full']['regions']
        tables = [row for row in regions if row['name'] == 'section table'
                  and row['address'] == table_address and row['source']['dat_offset'] == table_dat]
        if len(tables) != 1:
            raise ProfileError('Located XP4 section table differs from the stock loader map')
        table = loader_section(root, entry, source, tables[0], 'loader-section-table', executable=False)
        # Some mappings already contain the same stock descriptor table.
        if not any(s['address'] == table['address'] and s['size'] == table['size']
                   and not s['executable']
                   and relative_path(root, s['file']).read_bytes() == relative_path(root, table['file']).read_bytes()
                   for s in sections):
            sections.append(table)
    for section in sections:
        if section['address'] + section['size'] > number(body['dram_address_space']['limit_bytes']):
            raise ProfileError('Registered image exceeds the selected DRAM address space')
    spans = sorted((s['address'], s['address'] + s['size']) for s in sections)
    if any(a[1] > b[0] for a, b in zip(spans, spans[1:])):
        raise ProfileError('Overlapping ARMv7-A images')
    handoff = body['loader_handoff']
    if not specs:
        located = loader_facts['facts']['handoff']['value']
        boot_info = located.get('boot_info') or {}
        if boot_info.get('source') != located.get('r1') or not boot_info.get('size'):
            raise ProfileError('Located kernel entry lacks a verified boot-info address')
        handoff = {**handoff, 'address': boot_info['source'], 'size': boot_info['size'],
                   'basis': 'Synthetic cold input at the located stock loader boot-info pointer.'}
    address, size = number(handoff['address']), number(handoff['size'])
    if (address & 3 or size & 3 or not 0 < size <= 65536 or address == 0
            or address + size > number(body['dram_address_space']['limit_bytes'])
            or any(address < hi and lo < address + size for lo, hi in spans)
            or type(handoff['fill']) is not int or not 0 <= handoff['fill'] <= 255):
        raise ProfileError('Loader handoff exceeds the selected DRAM address space')
    block = bytearray([handoff['fill']]) * size
    written = set()
    for word in handoff['words']:
        offset, value = number(word['offset']), number(word['value'])
        if offset & 3 or offset < 0 or offset + 4 > size or offset in written or not 0 <= value <= 0xffffffff:
            raise ProfileError('Invalid or overlapping loader input word')
        written.add(offset)
        struct.pack_into('<I', block, offset, value)
    loader = dict(handoff, address=address, size=size,
                  sha256=hashlib.sha256(block).hexdigest(), data=block.hex())
    # The application callback is the first resident stream's own inner-header
    # entry. This is an explicit synthetic loader handoff, not a ROM claim.
    first = main['sections'][0]
    data = relative_path(root, first['file']).read_bytes()
    app_entry = struct.unpack_from('<I', data, 12)[0]
    if not first['address'] <= app_entry < first['address'] + first['size']:
        raise ProfileError('Resident application entry outside its mapped stream')
    firmware = dict(rom=None, entry=number(spec['entry_point']),
                    entry_labels={spec['entry_point']: 'kernel entry', hex(app_entry): 'application callback',
                                  **spec.get('diagnostic_entry_labels', {})},
                    initial_registers={'r0': app_entry, 'r1': address},
                    loader_handoff=loader,
                    diagnostic_words=spec.get('diagnostic_words', {}),
                    limits=['Boot ROM bypassed; body declares loader input; all declared cores enter the kernel.',
                            'Physical RAM extent is synthetic; CBAR inferred from absolute driver accesses.'])
    if any(number(address) + 4 > number(body['dram_address_space']['limit_bytes'])
           for address in firmware['diagnostic_words'].values()):
        raise ProfileError('Passive diagnostic word outside physical RAM')
    return ResolvedProfile(entry['id'], None, freeze(soc), freeze(body), freeze(firmware),
                           freeze({**main, 'sections': sections,
                                   'overlay_banks': load_map['overlay_banks']}), flash_image, root,
                           boot_inputs=freeze(dict(reference_files=refs)))


def _register_block(block, frame_sync):
    """One register block of the SoC catalog, as emulator-xpp accepts it."""
    # The X-Processor Pro peripheral window reaches the core configuration area at
    # 0xffff0000; X-T20 2.11 drives a recording-pipeline block at 0xfffd4000 (0x155d16c).
    device = block.device
    idle_bits = device.get('idle_bits', [])
    base, size = number(block.base), number(block.size)
    if (not 0xf0000000 <= base < 0xffff0000 or base & 3
            or size <= 0 or size & 3 or (base & 0xfff) + size > 0x1000):
        return False

    def valid_bits(bits):
        offset, mask = bits['offset'], bits['mask']
        return (type(offset) is int and not offset & 3 and 0 <= offset < size
                and type(mask) is int and 0 < mask < 1 << 32)

    if not all(map(valid_bits, idle_bits)):
        return False
    frames, job = device.get('frames'), device.get('job')
    frame_irq = block.interrupt('frame') or block.interrupt()
    job_irq = block.interrupt('interrupt') or block.interrupt()
    if frames is not None and (frame_sync is None or job is not None
            or not valid_bits(frames['start']) or not valid_bits(frames['stopped'])
            or frames['period_ticks'] != frame_sync.device['period_ticks']
            or type(frame_irq) is not int or not 32 <= frame_irq < 512
            or frames['stopped'] in idle_bits):
        return False
    if job is not None:
        status, stop = job.get('status'), job.get('stop')
        if (not valid_bits(job['start']) or not all(map(valid_bits, filter(None, (status, stop))))
                or type(job_irq) is not int or not 32 <= job_irq < 512
                or type(job['ticks']) is not int or job['ticks'] <= 0
                or status is not None and (job['start']['offset'] == status['offset']
                    or any(i['offset'] == status['offset'] and i['mask'] & status['mask']
                           for i in idle_bits))):
            return False
    idle = {i['offset'] for i in idle_bits}
    fixed = device.get('fixed_words', [])
    if any(type(w['offset']) is not int or w['offset'] & 3 or not 0 <= w['offset'] < size
           or type(w['value']) is not int or not 0 <= w['value'] < 1 << 32 or w['offset'] in idle
           for w in fixed):
        return False
    # A command may poll its own word: FujiMod clears a self-clearing command's bits at once
    # (X-T3 5.11 0xfff78000 +0x1c).
    commands = device.get('commands', [])
    # As the Rust block accepts them: a command may wait on its own word, but
    # neither word may be one the block's idle, fixed, job or frame law owns.
    special = idle | {w['offset'] for w in fixed}
    special |= {b['offset'] for b in (job or {}).values() if isinstance(b, dict)}
    special |= {b['offset'] for b in (frames or {}).values() if isinstance(b, dict)}
    return not any(type(c[k]) is not int for c in commands
                   for k in ('word', 'value', 'status', 'mask', 'state')) and all(
        not c['word'] & 3 and not c['status'] & 3
        and 0 <= c['word'] < size and 0 <= c['status'] < size and c['mask'] and not c['state'] & ~c['mask']
        and c['word'] not in special and c['status'] not in special
        for c in commands)
