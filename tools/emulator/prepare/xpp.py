"""X-Processor Pro bodies on FujiMod's XPP graph board.

`graph_definition` takes both graphs from FujiMod's XPP graph builder, which
reads the run configuration's SoC profile and body inputs. Devices without a
graph node stay unmapped, so a strict run stops at their first access. The
constructor options still supply the flash image, the sub-CPU profile-header
registers and the host-side inputs. `GraphUsb`,
`DebugGate` and `Ff80Endpoint` give a graph board the surfaces that
`tools.emulator.usb_host` and `emulator.boards.ff80_transport` drive on XP4.
"""
from copy import deepcopy
from dataclasses import replace
import hashlib
import json
from pathlib import Path

from fujimod import _native
from fujimod.emulator.definition import Asset, Definition, Image

from tools.emulator.prepare.armv7a import (
    RustApplicationBoard, checked_bytes, constructor_options, declared_profile_header, handoff_profile_header,
    sd_boot_options)
from tools.emulator.prepare.run_configuration import CONFIGURATION_ROOT
from tools.emulator.usb_host import physical_endpoint


GRAPH_QUANTUM = 1_000

# The captured Agate boot ROM and the windows it runs in on an XPP body: code
# and its translation table at `XPP_ROM`, workspace at `XPP_SRAM`, and the NOR
# array the body boots from at `XPP_FLASH`, which a card start reaches through
# its XIP backing.
XPP_ROM = 0xfff00000
XPP_ROM_BYTES = 0x8000
XPP_SRAM = 0xfff0d000
XPP_SRAM_BYTES = 0x1000
XPP_FLASH = 0xf0000000
XPP_FLASH_XIP_BACKING = 0xe0000000
XPP_FLASH_START_BYTES = 0x30000

# The nodes a card start keeps beside the boot controller: the ROM reads the
# card from its own SD driver and needs the NOR array and timer, but no body
# controls, lens or imaging hardware.
CARD_BOOT_NODES = ('gpio', 'clocks', 'flash', 'sd', 'timers', 'block0', 'block1', 'block2', 'block3')


def _normalized_card_files(files):
    if files is None:
        return []
    from tools.emulator.prepare.card import normalize_preload_files
    return normalize_preload_files(files)


def _add_card_file_assets(devices, assets, files):
    if not files:
        return
    sd_nodes = [node for node in devices['nodes'] if node['name'] == 'sd']
    if len(sd_nodes) != 1:
        raise ValueError('Preboot card files require one XPP SD node')
    card_assets = sd_nodes[0]['model']['files']
    if card_assets:
        raise ValueError('Preboot card files cannot replace existing declared SD files')
    card_assets = {}
    for path, data in files:
        identifier = 'preboot-card-' + hashlib.sha256(path.encode('ascii')).hexdigest()
        if identifier in assets:
            raise ValueError('Preboot card file asset identity collides')
        assets[identifier] = data
        card_assets[path] = identifier
    sd_nodes[0]['model']['files'] = card_assets


def _microphone_pcm(path):
    """Read a 48 kHz PCM scene, duplicating a mono input to both channels."""
    import wave

    with wave.open(str(path), 'rb') as wav:
        channels = wav.getnchannels()
        if wav.getframerate() != 48_000 or wav.getsampwidth() != 2 or channels not in (1, 2):
            raise ValueError('XPP microphone WAV must be 48 kHz S16 PCM, mono or stereo')
        frames = wav.getnframes()
        if not 0 < frames <= (128 << 20) // 4:
            raise ValueError('XPP microphone WAV has no frames or exceeds the scene size limit')
        pcm = wav.readframes(frames)
    if len(pcm) != frames * channels * 2:
        raise ValueError('XPP microphone WAV has truncated sample data')
    if channels == 1:
        stereo = bytearray(frames * 4)
        stereo[0::4] = stereo[2::4] = pcm[::2]
        stereo[1::4] = stereo[3::4] = pcm[1::2]
        return bytes(stereo)
    return pcm


def loader_handoff(profile, header=None):
    """The declared loader handoff block, holding a user profile's header where the firmware reads it."""
    handoff = profile.firmware['loader_handoff']
    data = bytearray.fromhex(handoff['data'])
    for address, value in () if header is None else handoff_profile_header(profile, header):
        at = address - handoff['address']
        if not 0 <= at <= len(data) - len(value):
            raise ValueError('The profile header lies outside the loader handoff')
        data[at:at + len(value)] = value
    return bytes(data)


def graph_definition(profile, *, storage_profile=None, camera_settings=None, quantum=GRAPH_QUANTUM,
                     sensor_image=None, sensor_light='rendered', card_files=None, microphone_wav=None):
    """The graph definition, its assets and the constructor options for a resolved boot profile.

    ``sensor_image`` is an optional caller-owned ``(width, height, rgb)`` picture the declared
    sensor frame writes instead of its virtual scene; it is never a catalog input.
    ``sensor_light`` names the light its bytes carry: ``rendered`` sRGB under the declared wall
    (the default), or ``camera-raw`` the camera's own per-site light. ``card_files``
    supplies relative FAT paths and caller-owned bytes present on the SD card before boot.
    ``microphone_wav`` is a path to the optional 48 kHz S16 PCM microphone scene."""
    inputs = profile.boot_inputs
    if inputs['private_overlays']:
        raise ValueError('The XPP graph builder reads only published run overlays')
    if sensor_image is None and sensor_light != 'rendered':
        raise ValueError('a sensor picture light needs a sensor picture')
    card_files = _normalized_card_files(card_files)
    o, _, storage = constructor_options(profile, discovery=False, storage_profile=storage_profile,
                                        camera_settings=camera_settings)
    assets, images = {}, []
    for i, section in enumerate(profile.manifest['sections']):
        name = f'section{i}'
        assets[name] = checked_bytes(profile.root, dict(path=section['file'], size=section['size'],
                                                        sha256=section['sha256']))
        images.append(Image(name, section['address']))
    handoff = profile.firmware['loader_handoff']
    header = declared_profile_header(profile, camera_settings or {}) if storage_profile == 'profile' else None
    assets['handoff'] = loader_handoff(profile, header)
    images.append(Image('handoff', handoff['address']))
    registers = [['Pc', profile.firmware['entry']], ['Pstate', 0xd3],
                 *([{'Arm32': {'R': int(name[1:])}}, value]
                   for name, value in profile.firmware['initial_registers'].items())]
    # Registers the sub-CPU profile header adds to the body's declared ones.
    sub_cpu = o.get('xpp_sub_cpu')
    declared = {r['register'] for r in (profile.board.get('sub_cpu') or {}).get('registers', [])}
    header = [] if sub_cpu is None else [tuple(r) for r in sub_cpu['registers'] if r[0] not in declared]
    buffers = (profile.board.get('zone_statistics') or {}).get('buffers', [])
    configuration_assets = {b['asset']: (Path(profile.root) / CONFIGURATION_ROOT / 'assets' / (b['asset'] + '.bin')).read_bytes()
                            for b in buffers}
    # Only a non-default light is named, so bindings without picture lights keep building the
    # default graph.
    light = {} if sensor_light == 'rendered' else {'sensor_light': sensor_light}
    graphs = json.loads(_native.emulator.xpp_definition(
        inputs['configuration_id'], json.dumps([registers] * o['cores']), overlays=list(inputs['overlays']),
        sub_cpu_registers=header, assets=configuration_assets, sensor_image=sensor_image, **light))
    assets[graphs['flash_asset']] = storage
    _add_card_file_assets(graphs['devices'], assets, card_files)
    if microphone_wav is not None:
        assets['microphone-pcm'] = _microphone_pcm(microphone_wav)
        graphs['devices']['microphone_pcm'] = 'microphone-pcm'
    # The VBUS GPIO, for GraphUsb; not a constructor option.
    o['usb_cable'] = profile.board.get('usb_cable')
    identity = tuple(Asset(n, len(b)) for n, b in assets.items())
    return (Definition(graphs['execution'], graphs['devices'], identity, images=tuple(images), quantum=quantum),
            assets, o)


# Where core 1 waits for its wake SGI in a card start: the top page of the
# first DRAM bank, above every card image and unused before stage 2 wakes it.
CARD_WAIT_ADDRESS = 0x3ffff000


def card_wait_code(cpu_interface):
    """Core 1's wait for a card start: enable its GIC CPU interface (priority
    mask 0xff, then CTLR 1), WFI until the stage-2 wake SGI is pending, then
    run from RAM 0 with the SGI still pending.

    The boot ROM does this on the camera but has not been captured, so this
    stands in for the ROM's wait. Stage 2 of X-T20 2.11 sends the SGI at
    0x584, after it clears its BSS. A core 1 that started at RAM 0 with core 0
    would write the handoff block (power-on cause, profile header, ADC
    readings) before that clear erases it.
    """
    import struct
    def wide(opcode, value):  # movw/movt r0, #value
        return opcode | (value & 0xf000) << 4 | value & 0xfff
    return struct.pack('<8I', wide(0xe3000000, cpu_interface & 0xffff), wide(0xe3400000, cpu_interface >> 16),
                       0xe3a010ff, 0xe5801004,   # mov r1, #0xff; str r1, [r0, #4] (GICC_PMR)
                       0xe3a01001, 0xe5801000,   # mov r1, #1; str r1, [r0] (GICC_CTLR)
                       0xe320f003, 0xe3a0f000)   # wfi; mov pc, #0


# Processor slice of an SD card start, in instructions. The graph board runs its two Cortex-A7 cores
# in turn: while both are runnable one core runs a whole slice ahead, and a device access by the
# other forfeits that lead (timeline.synchronize), so every peripheral access costs the trailing core
# up to one slice of guest time. Real cores run concurrently and lose nothing. With 1000-instruction
# slices the x100f-212 iris step interrupt (GIC 154, one edge per 18.75 us PWM period) could not keep
# up whenever core 1 was busy (cache maintenance during lens start-up): about 25% of its edges
# merged, and the equal-priority focus move-done interrupt (GIC 158, higher ID, so it loses
# arbitration) waited about 640 us, long enough for two focus moves to finish into one latched edge.
# The focus task then never reached its move count and REC start-up stalled with keys ignored (stock
# 0 of 10, an SD card build 2 of 20 instant-SD boots stalled). At 100 instructions the lead is about
# 0.5 us: every iris edge is counted and the stall is gone (20 of 20). Pass quantum= to reproduce
# older runs.
CARD_QUANTUM = 100


def card_quantum(firmware_id):
    """Select the slice qualified through REC and native controls for this firmware."""
    if firmware_id == 'xe3-132':
        return 8_000
    if firmware_id == 'xt20-211':
        return GRAPH_QUANTUM
    return CARD_QUANTUM


def card_definition(profile, ffboot, *, storage_profile=None, camera_settings=None, quantum=None,
                    card_files=None, sensor_image=None, sensor_light='rendered', mask_rom=None,
                    microphone_wav=None):
    """The graph definition of a card (F+D) start: the boot ROM has loaded
    `ffboot.bin` to RAM 0, core 0 runs from 0 and core 1 waits for its SGI.

    The firmware sections, the captured loader handoff and the kernel entry
    of `graph_definition` are not used: stage 2 of the card image builds its
    own handoff. Everything else (devices, flash backing, sub-CPU registers,
    settings) is the same as in a flash start.

    Supplying a mask ROM starts both processors at reset and loads the card
    through the SD device. In that case card_files must contain the startup files.
    """
    if quantum is None:
        quantum = card_quantum(profile.firmware_id)
    definition, assets, options = graph_definition(profile, storage_profile=storage_profile,
                                                   camera_settings=camera_settings, quantum=quantum,
                                                   card_files=card_files, sensor_image=sensor_image,
                                                   sensor_light=sensor_light, microphone_wav=microphone_wav)
    if len(ffboot) > CARD_WAIT_ADDRESS:
        raise ValueError('The card image overlaps the core 1 wait')
    assets = {name: data for name, data in assets.items()
              if not name.startswith('section') and name != 'handoff'}
    if mask_rom is not None:
        definition, assets = _mask_rom_card_definition(profile, definition, assets, options, mask_rom)
        return definition, assets, options
    assets['ffboot'] = bytes(ffboot)
    assets['card-wait'] = card_wait_code(definition.devices['gic']['cpu_interface'])
    execution = json.loads(json.dumps(_with_boot_sram(definition.execution)))
    for core, processor in enumerate(execution['processors']):
        processor['registers'] = [['Pc', CARD_WAIT_ADDRESS if core else 0], ['Pstate', 0xd3]]
    identity = tuple(Asset(n, len(b)) for n, b in assets.items())
    return (Definition(execution, definition.devices, identity, quantum=quantum,
                       images=(Image('ffboot', 0), Image('card-wait', CARD_WAIT_ADDRESS))),
            assets, options)


def _without_memory_windows(peripherals, memory):
    for region in memory:
        begin, end = region['base'], region['base'] + region['size']
        remaining = []
        for mapping in peripherals:
            start, stop = mapping['address'], mapping['address'] + mapping['size']
            if begin >= stop or end <= start:
                remaining.append(mapping)
                continue
            if start < begin:
                remaining.append(dict(mapping, size=begin - start))
            if end < stop:
                remaining.append(dict(mapping, address=end, physical=mapping['physical'] + end - start,
                                      size=stop - end))
        peripherals = remaining
    return peripherals


# The on-chip SRAM a card start is staged in: `ffsys.bin` is read to
# `0xfff0d000` and the mount object follows it at `0xfff0df0c`. The ROM start declares this page beside its
# ROM window (sd_boot_options); a card start that skips the ROM's own read must
# still provide the page, because a loader may keep its card state there. The
# X-T20 2.11 exFAT loader reads `0xfff0df78` 40,601 instructions in.
BOOT_SRAM = dict(base=0xfff0d000, size=0x1000, permissions=7)


def _with_boot_sram(execution, region=BOOT_SRAM):
    """The execution graph with the boot SRAM page mapped as plain memory."""
    if any(r['base'] <= region['base'] < r['base'] + r['size'] for r in execution['ram']):
        return execution
    execution = deepcopy(execution)
    map_ram(execution, region['base'], region['size'], region['base'], region['permissions'])
    return execution


def _mask_rom_card_definition(profile, definition, assets, options, mask_rom):
    execution = deepcopy(definition.execution)
    devices = deepcopy(definition.devices)
    processors = execution['processors']
    reset = sd_boot_options(profile, len(processors))
    boot = reset['xpp_boot']['options']
    boot['refresh_level'] = 0
    memory = reset['memory_regions']
    rom_base, rom_size = memory[0]['base'], memory[0]['size']
    if len(mask_rom) != rom_size:
        raise ValueError('XPP mask ROM does not fit its declared reset window')

    execution['ram'].extend({key: region[key] for key in ('base', 'size')} for region in memory)
    execution['peripherals'] = _without_memory_windows(execution['peripherals'], memory)
    low = dict(address=0, physical=rom_base, size=rom_size)
    cpu_low = [dict(low, core=core, permissions=5) for core in range(len(processors))]
    dma_low = dict(low, permissions=1)
    # Address zero sees the ROM until the boot controller selects DRAM. The
    # high DRAM alias stays available to the card loader throughout reset.
    for mappings in (execution['mappings'], execution['dma_mappings']):
        for mapping in mappings:
            if mapping['address'] == 0:
                mapping.update(address=rom_size, physical=rom_size, size=mapping['size'] - rom_size)
    execution['mappings'].extend(cpu_low)
    execution['dma_mappings'].extend((dma_low, dict(address=options['dram_alias'], physical=0,
                                                  size=options['ram_size'], permissions=3)))
    for region in memory:
        mapping = dict(address=region['base'], physical=region['base'], size=region['size'],
                       permissions=region['permissions'])
        execution['mappings'].extend(dict(mapping, core=core) for core in range(len(processors)))
        execution['dma_mappings'].append(dict(mapping, permissions=mapping['permissions'] & 3))
    execution['decoders'] = [dict(initial=0, choices=[
        dict(processors=cpu_low, dma=[dma_low]),
        dict(processors=[dict(mapping, physical=0, permissions=7) for mapping in cpu_low],
             dma=[dict(dma_low, physical=0, permissions=3)]),
    ])]
    for processor in processors:
        processor['registers'] = [['Pc', rom_base], ['Pstate', 0xd3]]

    # The boot controller owns the reset gates, power, and DDR control windows.
    boot_windows = {boot[key] for key in ('selector_base', 'clock_base', 'ddr_base', 'remap_base')}
    boot_windows.update(boot['bus_bases'] + boot['memory_port_bases'])
    nodes = [dict(name='mask-rom-boot', model=dict(kind='boot', keys=['sd-strap'], options=boot))]
    for node in devices['nodes']:
        model = node['model']
        if model.get('base') in boot_windows:
            continue
        if model['kind'] == 'clock-control':
            model['options']['running'] = []
        if model['kind'] == 'sd':
            if not {'FFSYS.BIN', 'FFBOOT.BIN'} <= set(model['files']):
                raise ValueError('XPP mask-ROM boot requires ffboot.bin and ffsys.bin on SD')
            # Fixture timing and card geometry used by the strict ROM replay.
            model['options'].update(transfer_ticks=16, clock_ticks=2, reset_ticks=2, rca=1)
            model['format'] = dict(sectors=0x800000, max_dirty_sectors=524288, partition_start=2048,
                                   sectors_per_cluster=64, label='RECOVERY', read_only_files=[])
        nodes.append(node)
    devices['nodes'] = nodes
    assets['mask-rom'] = bytes(mask_rom)
    return replace(definition, execution=execution, devices=devices,
                   assets=tuple(Asset(name, len(body)) for name, body in assets.items()),
                   images=(Image('mask-rom', rom_base),)), assets


class GraphUsb:
    """The board surface `UsbHost` drives on XP4, on a graph board's DWC3 node."""

    def __init__(self, board, options, node='usb', gpio='gpio', run=None):
        self.board, self.node, self.gpio = board, node, gpio
        self.cable = options['usb_cable']
        self._run = run or board.run

    def run(self, instructions):
        self._run(instructions)

    @property
    def failure(self):
        return self.board.failure

    @property
    def instructions(self):
        return self.board.instructions

    @property
    def virtual_ticks(self):
        return self.board.virtual_ticks

    def usb_transaction(self, endpoint, *, setup=False, out=None):
        return self.board.native.xpp_usb_transaction(self.node, endpoint, setup, out)

    def usb_reply(self, ident):
        reply = self.board.native.xpp_usb_reply(self.node, ident)
        return None if reply is None else json.loads(reply)

    def usb_consume_reply(self, ident):
        self.board.native.xpp_usb_consume(self.node, ident)

    # Cable and bus inputs, as RustApplicationBoard applies them.
    def set_usb_cable(self, connected):
        self.board.native.xpp_gpio_input(self.gpio, self.cable['vbus_bank'], self.cable['vbus_pin'], connected)
        self.board.native.xpp_usb_link(self.node, connected)

    def usb_bus_reset(self):
        self.board.native.xpp_usb_bus_reset(self.node)

    def usb_running(self):
        return json.loads(self.board.native.xpp_usb_state(self.node))['state']['running']


class GraphApplicationBoard(GraphUsb, RustApplicationBoard):
    """The strict XPP graph with the application probe's ARM and display observations.

    Use the graph's own USB and input nodes. The legacy XP4 constructor omits
    the fixed lens's home contacts, timer feedback and shutter sensor pulses.
    """

    def __init__(self, profile, *, storage_profile, camera_settings, quantum):
        from fujimod.emulator.board import make_board
        definition, assets, options = graph_definition(
            profile, storage_profile=storage_profile, camera_settings=camera_settings, quantum=quantum)
        board = make_board(definition, assets)
        board.set_execution_policy('exact')
        super().__init__(board, options)
        self.profile = profile
        self.quantum = quantum
        self._native = self._board = board.native
        self.cpus = board.cpus
        self.instruction_observer = None
        self._external_inputs = []
        self._entry_labels = profile.entry_labels
        if self._entry_labels:
            self._board.watch_pcs(sorted(self._entry_labels))

    def run(self, instructions):
        self.run_instructions(instructions)

    def set_gpio_input(self, port, pin, high):
        self.native.xpp_gpio_input(self.gpio, port, pin, high)

    def set_adc_input(self, channel, sample):
        self.native.xpp_adc_input('adc', channel, sample)

    def close(self):
        self.board.close()


R0 = json.dumps({'Arm32': {'R': 0}})


class DebugGate:
    """Write 1 to cfgdata byte `debug_gate` whenever the cfgdata reader is asked for it, so a
    plugged board enumerates as 04cb:ff80 (as `tools/bringup/application_menu.py` does on XP4).

    With `once`, the reader stops being observed after the first substitution:
    each observed call costs a host round trip, the reader runs constantly
    after REC, and the firmware does not rewrite the byte (`value` checks it).
    """

    def __init__(self, board, facts, cores, *, once=False):
        self.board, self.cores, self.once = board, cores, once
        self.reader = facts['cfgdata_reader']['value']
        self.gate = facts['debug_gate']['value']
        self.location = facts['cfgdata_location']['value']['address']
        self.substitutions = []
        for core in range(cores):
            board.native.instruction_points(core, [self.reader])

    def run(self, instructions):
        """Run `instructions`, answering reader calls on the way."""
        b, n = self.board, self.board.native
        target = b.instructions + instructions
        while b.instructions < target and b.failure is None:
            b.run(target - b.instructions)
            while (event := n.instruction_event()) is not None:
                core, pc = event
                if n.reg_read(core, R0) == self.gate:
                    pointer = int.from_bytes(b.read_memory(self.location, 4, core), 'little')
                    b.write_memory(pointer + self.gate, b'\x01', core)
                    self.substitutions.append((b.instructions, core, pointer + self.gate))
                n.instruction_resume(core, pc)
                if self.once and self.substitutions:
                    for c in range(self.cores):
                        n.instruction_points(c, [])
                    break

    def value(self):
        pointer = int.from_bytes(self.board.read_memory(self.location, 4), 'little')
        return self.board.read_memory(pointer + self.gate, 1)[0]


class Ff80Endpoint:
    """The endpoint protocol of `ff80_transport.endpoint_session` on an emulated USB host."""

    def __init__(self, host, *, packet=512):
        self.host, self.packet = host, packet

    def claim_interface(self, interface):
        pass

    def release_interface(self, interface):
        pass

    def control_write(self, request_type, request, value, index, data, *, timeout_ms):
        self.host.control(request_type, request, value, index, data=bytes(data))
        return len(data)

    def bulk_write(self, endpoint, data, *, timeout_ms):
        data = bytes(data)
        for offset in range(0, max(len(data), 1), self.packet):
            if self.host.transaction(physical_endpoint(endpoint), out=data[offset:offset + self.packet]) != 'Ack':
                raise RuntimeError('ff80 bulk OUT not acknowledged')
        return len(data)

    def bulk_read(self, endpoint, length, *, timeout_ms):
        received = b''
        while len(received) < length:
            chunk = self.host.transaction(physical_endpoint(endpoint))
            if not isinstance(chunk, bytes):
                raise RuntimeError(f'ff80 bulk IN: {chunk}')
            received += chunk
            if len(chunk) < self.packet:
                break
        if len(received) > length:
            raise RuntimeError(f'ff80 bulk IN overflow: {len(received)} bytes for {length}')
        return received


def map_ram(execution, start, size, physical, permissions):
    """Map `size` bytes at `start` onto plain RAM at `physical` for every core.

    A peripheral window that the region overlaps is clipped around it, so the
    boot ROM's own SRAM and NOR windows replace the firmware's drivers there.
    """
    execution['ram'].append(dict(base=physical, size=size))
    end = start + size
    execution['peripherals'] = [
        dict(row, address=low, physical=row['physical'] + low - row['address'], size=high - low)
        for row in execution['peripherals']
        for low, high in ((row['address'], min(start, row['address'] + row['size'])),
                          (max(end, row['address']), row['address'] + row['size']))
        if low < high]
    for core in range(len(execution['processors'])):
        execution['mappings'].append(dict(core=core, address=start, physical=physical,
                                          size=size, permissions=permissions))
    execution['dma_mappings'].append(dict(address=physical, physical=physical, size=size,
                                          permissions=permissions & 3))


def _sd_card_detect(devices, present):
    gpio = next(node['model'] for node in devices['nodes'] if node['name'] == 'gpio')
    levels = gpio['options']['input_levels']
    levels[10] = levels[10] & ~0x10 if present else levels[10] | 0x10


def cold_card_definition(profile, card_files, *, block=None, quantum=CARD_QUANTUM,
                         sd_transfer_ticks=None, medium=False, full=False, boot_node=True,
                         card_detect=None):
    """Reset graph that runs the captured Agate ROM over an SD card.

    Both cores start at the ROM reset vector with the card strap selected, so
    the ROM itself configures the card, reads `ffsys.bin` into its workspace and
    loads `ffboot.bin`, instead of `card_definition`'s start that begins after
    that read. `block` replaces the leading NOR bytes with a body's own block,
    `medium` attaches a card medium the caller inserts after reset, and
    `card_detect` overrides the contact input the ROM polls at reset.
    """
    from tools import firmware_registry as registry

    definition, all_assets, _ = graph_definition(
        profile, storage_profile='profile', quantum=quantum,
        camera_settings={'setup': 'done', 'language': 'en'},
        card_files=None if medium else card_files)
    assets = {name: data for name, data in all_assets.items()
              if not name.startswith('section') and name != 'handoff'}
    if block is not None:
        assets['flash'] = bytes(block) + assets['flash'][len(block):]
    assets['flash-xip'] = assets['flash'][:XPP_FLASH_START_BYTES]
    assets['mask-rom'] = registry.boot_rom_path(registry.load(profile.firmware_id)).read_bytes()[:XPP_ROM_BYTES]
    execution = dict(definition.execution)
    devices = dict(definition.devices)

    original_nodes = devices['nodes']
    refresh = next(node['model']['refresh_level'] for node in original_nodes if node['name'] == 'dram')
    boot = dict(name='boot', model=dict(kind='boot', keys=['sd-strap'],
        options=dict(selector_base=0xfff0a000, clock_base=0xfff10000, ddr_base=0xfff0e000,
                     remap_base=0xff000000, bus_bases=list(range(0xff242000, 0xff249000, 0x1000)),
                     memory_port_bases=[], decoder=0, normal_selector=0x18, card_selector=0,
                     settle_ticks=2, refresh_level=refresh)))
    if full and not boot_node:
        devices['nodes'] = list(original_nodes)
    elif full:
        devices['nodes'] = [boot, *[node for node in original_nodes if node['name'] not in (
            'resets', 'power', 'dram', 'lens', 'shutter', 'controls-encoder-front', 'controls-encoder-rear')]]
    else:
        devices['nodes'] = [boot, *[node for node in original_nodes if node['name'] in CARD_BOOT_NODES]]
    sd = next(node['model'] for node in devices['nodes'] if node['name'] == 'sd')
    del sd['reset_channel']
    sd['irq'] = None
    if sd_transfer_ticks is not None:
        sd['options']['transfer_ticks'] = sd_transfer_ticks
    present = bool(medium or card_files is not None) if card_detect is None else card_detect
    _sd_card_detect(devices, present)
    map_ram(execution, XPP_FLASH, XPP_FLASH_START_BYTES, XPP_FLASH_XIP_BACKING, 5)
    map_ram(execution, XPP_ROM, XPP_ROM_BYTES, XPP_ROM, 5)
    map_ram(execution, XPP_SRAM, XPP_SRAM_BYTES, XPP_SRAM, 7)

    initial = []
    for core, processor in enumerate(execution['processors']):
        processor['registers'] = [['Pc', XPP_ROM], ['Pstate', 0xd3]]
        initial.append(dict(core=core, address=0, physical=XPP_ROM, size=XPP_ROM_BYTES, permissions=5))
    for row in list(execution['mappings']):
        if row['address'] == 0:
            execution['mappings'].remove(row)
            execution['mappings'].append(dict(row, address=XPP_ROM_BYTES, physical=XPP_ROM_BYTES,
                                               size=row['size'] - XPP_ROM_BYTES))
            execution['mappings'].append(initial[row['core']])
        if row['address'] == 0x40000000:
            row['permissions'] = 7
            if row['core'] == 0:
                execution['dma_mappings'].append(
                    {key: row[key] for key in ('address', 'physical', 'size')} | {'permissions': 3})
    initial_dma = dict(address=0, physical=XPP_ROM, size=XPP_ROM_BYTES, permissions=1)
    original_dma = next(row for row in execution['dma_mappings'] if row['address'] == 0)
    execution['dma_mappings'].remove(original_dma)
    execution['dma_mappings'].extend([initial_dma, dict(original_dma, address=XPP_ROM_BYTES,
        physical=XPP_ROM_BYTES, size=original_dma['size'] - XPP_ROM_BYTES)])
    execution['decoders'] = [dict(initial=0, choices=[
        dict(processors=initial, dma=[initial_dma]),
        dict(processors=[dict(row, physical=0, permissions=7) for row in initial],
             dma=[dict(initial_dma, physical=0, permissions=3)])])]
    return (replace(definition, execution=execution, devices=devices,
                    assets=tuple(Asset(name, len(data)) for name, data in assets.items()),
                    images=(Image('mask-rom', XPP_ROM), Image('flash-xip', XPP_FLASH_XIP_BACKING))),
            assets)
