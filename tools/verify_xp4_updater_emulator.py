#!/usr/bin/env python3
"""Verify an XP4 stock updater on a strict ROM board and reboot its retained NOR.

The card holds the unchanged registered DAT. The firmware's virtual inputs
(the held DISP/BACK key, the prompts and the keys that answer them, the
updater's programming peer, extra mapped-read states, the virtual erased
sector and the budgets) are declared, each with its basis, in the firmware's
`updater-emulator.json` and reported with the result; the firmware and its
fatal and native integrity stops stay intact. The updater status publisher is
an empirical error signal, not a fully located error routine: on the X-E4,
status 7 preceded the native error panel in a no-peer control.
"""
import argparse
import hashlib
import json
from pathlib import Path
from types import SimpleNamespace
from uuid import uuid4

ROOT = Path(__file__).resolve().parents[1]
from tools import stock_facts
from tools import firmware_registry as registry
from tools.bringup.xp4_fatal_guard import FatalGuard

STAGE = 'firmware-update-stock-installs-in-emulator'
CHUNK = 1_000_000
NOR_BASE = 0xf0000000
NOR_BYTES = 64 << 20
EXECUTABLE_NOR_RANGE = dict(offset=0x7000, bytes=0x1000)
PROGRESS_INTERVAL = 25_000_000
SMOKE_BUDGET = 1_000_000
INPUTS = 'updater-emulator.json'


def updater_inputs(entry):
    """The firmware's declared virtual updater inputs (`<firmware dir>/updater-emulator.json`)."""
    path = stock_facts.firmware_file(entry, INPUTS)
    if not path.is_file():
        raise ValueError(f'{entry["id"]} declares no XP4 updater inputs ({INPUTS})')
    inputs = json.loads(path.read_text())
    if inputs.get('schema') != 1 or inputs.get('firmware_id') != entry['id']:
        raise ValueError(f'{path} is not a schema 1 declaration for {entry["id"]}')
    return inputs

FRAME_LIMIT = 400


def dump_frame(frames, board, frame, kind, dialogue):
    """Save a scanned-out display frame when its pixels change: a PNG and a row of frames.json.

    The frame is the display device's scanout (`application_frame`), never a firmware global.
    Frames are capped at FRAME_LIMIT rows so an animated screen cannot fill the disk.
    """
    from PIL import Image
    rgba = bytes(frame['rgba'])
    digest = hashlib.sha256(rgba).hexdigest()
    if digest == frames['last'] or len(frames['log']) >= FRAME_LIMIT:
        return
    frames['last'] = digest
    name = f"{board.instructions:012d}-{digest[:12]}.png"
    Image.frombytes('RGBA', (frame['width'], frame['height']), rgba).save(frames['dir'] / name)
    frames['log'].append(dict(file=name, instructions=board.instructions, tick=board.virtual_ticks,
                              sha256=digest, prompt=kind, dialog_state=dialogue.state,
                              dialog_index=dialogue.index))


def resolve_key(entry, key, *, release_sample):
    """A declared updater key as (pad, pressed, released).

    An ADC key is `channel` and `sample`: the pad is the channel, the pressed value
    is the sample, and the released value is the dialog's release sample. A GPIO
    key is `debug_key`, the catalog control's row: its connection gives the pad
    (port, pin), its active level is the pressed level, and the released level is
    the body's declared idle level for that pad (`hardware.reset_inputs`).
    """
    kind = key.get('kind')
    if kind == 'adc':
        channel, sample = key['channel'], key['sample']
        if type(channel) is not int or type(sample) is not int or not 0 <= channel < 12 or not 0 <= sample <= 4095:
            raise ValueError('ADC key requires a channel 0..11 and a 12-bit sample')
        if type(release_sample) is not int:
            raise ValueError('ADC key requires an integer release sample')
        return channel, sample, release_sample
    if kind != 'gpio':
        raise ValueError(f'Unknown updater key kind: {kind!r}')
    from tools.bringup import reference_inputs as reference
    debug_key = key.get('debug_key')
    selected = reference._catalog_controls(entry, root=ROOT)
    if selected is None:
        raise ValueError('GPIO key requires checked catalog controls')
    rows = [row for row in selected['control_ids']['inputs'] if row.get('debug_key') == debug_key]
    if len(rows) != 1 or not isinstance(rows[0].get('electrical'), dict):
        raise ValueError(f'GPIO key {debug_key} requires one located electrical predicate')
    electrical = rows[0]['electrical']
    if electrical.get('kind') != 'gpio' or type(electrical.get('expected_level')) is not bool:
        raise ValueError(f'GPIO key {debug_key} requires a single GPIO level')
    signals = reference._connection(selected['body'], electrical['connection_id'], 'gpio')
    if len(signals) != 1 or signals[0]['active_level'] != electrical['expected_level']:
        raise ValueError(f'GPIO key {debug_key} wiring does not match its predicate')
    port, pin, pressed = signals[0]['port'], signals[0]['pin'], signals[0]['active_level']
    if type(port) is not int or type(pin) is not int or not 0 <= port < 16 or not 0 <= pin < 16:
        raise ValueError(f'GPIO key {debug_key} pad is out of range')
    levels = selected['body']['hardware']['reset_inputs']['gpio_input']['levels']
    released = bool(levels[port] >> pin & 1)
    if released == pressed:
        raise ValueError(f'GPIO key {debug_key} declares its idle level as its pressed level')
    return (port, pin), pressed, released


def apply_input(board, pad, value):
    """Apply one key: an ADC sample on a channel, or a GPIO level on a (port, pin) pad."""
    if type(pad) is int:
        board.set_adc_input(pad, value)
    else:
        port, pin = pad
        board.set_gpio_input(port, pin, bool(value))


def compare_extents(medium, dat, load_map):
    """Compare all nonempty located loader and unit source extents to the DAT."""
    bias = load_map['flash_dat_bias']
    extents = [('loader', 'loader', load_map['loader_dat'] - bias, load_map['loader_dat'], load_map['loader_size'])]
    extents += [(str(unit['id']), unit['role'], unit['flash_offset'], unit['source']['dat_offset'], unit['source']['size'])
                for unit in load_map['units']]
    image = registry.invert(dat)
    rows = []
    for name, role, offset, start, size in extents:
        if size <= 0 or min(offset, start) < 0 or offset + size > len(medium) or start + size > len(image):
            raise ValueError(f'Invalid update extent {name}')
        if start - offset != bias:
            raise ValueError(f'Update extent {name} has an inconsistent flash offset')
        expected = image[start:start + size]
        rows.append(dict(name=name, role=role, offset=offset, bytes=size,
                         sha256=hashlib.sha256(expected).hexdigest(), matches=medium[offset:offset + size] == expected))
    if len(rows) < 2:
        raise ValueError('Update load map has no firmware units')
    return rows


def programmed_unit_bytes(records, extents, after_tick):
    """Count unique programmed bytes in located units after final confirmation.

    Multiple NOR page completions can overlap. Clip and merge their ranges so
    retries cannot inflate the coverage; unrelated startup/settings writes do
    not count. The comparison is still required for every located extent.
    """
    if after_tick is None:
        return 0
    spans = []
    for row in records:
        if row.get('name') != 'XP4 NOR program complete' or row.get('tick', -1) <= after_tick:
            continue
        address, size = row.get('address'), row.get('size')
        if type(address) is not int or type(size) is not int or size <= 0:
            raise ValueError('Invalid NOR program record')
        start, end = address - NOR_BASE, address - NOR_BASE + size
        for extent in extents:
            left = max(start, extent['offset'])
            right = min(end, extent['offset'] + extent['bytes'])
            if left < right:
                spans.append((left, right))
    merged = []
    for left, right in sorted(spans):
        if merged and left <= merged[-1][1]:
            merged[-1] = (merged[-1][0], max(merged[-1][1], right))
        else:
            merged.append((left, right))
    return sum(right - left for left, right in merged)


def card_contact_from_catalog(entry):
    """Resolve the checked CARD input without assuming a body-specific pin."""
    from tools.bringup.reference_inputs import _catalog_controls, _connection
    selected = _catalog_controls(entry, root=ROOT)
    if selected is None:
        raise ValueError('CARD input requires checked catalog controls')
    rows = [row for row in selected['control_ids']['inputs'] if row.get('debug_key') == 'CARD']
    if len(rows) != 1 or not isinstance(rows[0].get('electrical'), dict):
        raise ValueError('CARD input requires one located electrical predicate')
    electrical = rows[0]['electrical']
    if electrical.get('kind') != 'gpio' or type(electrical.get('expected_level')) is not bool:
        raise ValueError('CARD input requires a single GPIO level')
    signals = _connection(selected['body'], electrical['connection_id'], 'gpio')
    if len(signals) != 1:
        raise ValueError('CARD input requires one GPIO signal')
    port, pin = signals[0]['port'], signals[0]['pin']
    if type(port) is not int or type(pin) is not int or not 0 <= port < 16 or not 0 <= pin < 16:
        raise ValueError('CARD GPIO pin is out of range')
    return dict(port=port, pin=pin, level=int(electrical['expected_level']),
                connection_id=electrical['connection_id'], basis=(
                    'Virtual card-present input from the checked CARD GPIO predicate; '
                    'the physical camera input is unmeasured.'))


def with_card_contact(profile, contact):
    """Return a fresh profile with only the declared external GPIO bit changed."""
    from dataclasses import replace
    from emulator.boards.profile import freeze, thaw
    board = thaw(profile.board)
    levels = board['gpio_input']['levels']
    port, pin, level = contact['port'], contact['pin'], contact['level']
    mask = 1 << pin
    levels[port] = (levels[port] & ~mask) | (level << pin)
    return replace(profile, board=freeze(board))


def rom_start_facts(entry):
    """The ROM start facts this body declares, or its boot reference's when it declares none.

    A body with its own generated catalog document uses it. A body that names a
    `boot_reference` but has no document of its own follows the first firmware in
    that reference chain that declares one: the same XP4 boot ROM and the first
    stage's declared stand-in inputs. The X-T30 has no ROM or power-on read, so
    its `boot_reference` names the X-T3 and its ROM start facts.
    """
    from tools import firmware_registry as registry
    from tools.emulator.prepare import xp4_rom_start
    visited = set()
    current = entry
    while True:
        firmware_id = current['id']
        if firmware_id in visited:
            raise xp4_rom_start.RomStartError(f'boot reference cycle at {firmware_id}')
        visited.add(firmware_id)
        try:
            return firmware_id, xp4_rom_start.facts(firmware_id)
        except xp4_rom_start.RomStartError:
            reference = current.get('boot_reference')
            if reference is None:
                raise
            current = registry.load(reference)


def check_boot_rom_digest(rom, declared):
    """Refuse the boot ROM bytes unless they match the digest the ROM start facts declare."""
    from tools.emulator.prepare import xp4_rom_start
    actual = hashlib.sha256(rom).hexdigest()
    expected = declared['boot_rom']['sha256']
    if actual != expected:
        raise xp4_rom_start.RomStartError(
            f'boot ROM sha256 {actual} does not match the declared {expected}')
    return actual


def make_board(entry, inputs, *, dat=None, retained=None, card_contact=None, rl78_peer=False):
    from emulator.boards.boot_profile import resolve_boot
    from tools.bringup.emulator_target import APPLICATION_RECIPES
    from tools.emulator.prepare.armv7a import RustApplicationBoard
    from tools.emulator.prepare.xp4_serial_flash import updater_mapped_read_gate
    fid = entry['id']
    recipe = APPLICATION_RECIPES[fid]
    profile = resolve_boot(fid, configuration_id=recipe.configuration_id)
    if card_contact is not None:
        if dat is None:
            raise ValueError('Card-contact hypothesis applies only to the install board')
        profile = with_card_contact(profile, card_contact)
    from tools.emulator.prepare import xp4_rom_start
    # Every declared ROM start input comes from the firmware's ROM start facts, or from the boot
    # reference's when it declares none.
    facts_id, declared = rom_start_facts(entry)
    rom_inputs = xp4_rom_start.board_inputs(facts_id)
    rom = registry.boot_rom_path(entry).read_bytes()
    check_boot_rom_digest(rom, declared)
    if inputs['serial_flash_word'] is not None:
        # A declared virtual serial-flash selection for this stock updater.
        rom_inputs['boot_strap']['serial_flash_word'] = inputs['serial_flash_word']['value']
    files = [] if dat is None else [(entry['source']['filename'], dat)]
    peer = inputs['updater_peer']
    ports = [dict(base=int(peer['uart_base'], 0), irq=peer['irq'])]
    if rl78_peer:
        ports[0]['rl78'] = dict(flash_bytes=peer['rl78_flash_bytes'])
    # Unicorn: the executable NOR range is mapped and unmapped page by page as the updater
    # programs it, and FujiMod's Dynarmic XP4 default (fujimod 605b70e5e) can only unmap
    # a whole mapped range.
    return RustApplicationBoard(
        cpu_backend='unicorn',
        firmware_profile=profile, storage_profile=recipe.storage_profile,
        camera_settings=dict(recipe.camera_settings), storage_image=retained,
        serial_flash=dict(mapped_read=updater_mapped_read_gate(inputs['mapped_read_states']),
                          executable_range=EXECUTABLE_NOR_RANGE, media_bytes=NOR_BYTES),
        rom_boot=dict(rom=rom, sd_boot_buttons_held=False, card_files=files,
                      pl011_uarts=ports, **rom_inputs))




def live_word(board, core, pc):
    """The ARM word at `pc` through `core`'s current translation, read while the core stops at that point."""
    data = board.read_memory(pc, 4, cpu_id=core)
    if len(data) != 4:
        raise ValueError('Fetched instruction identity is unavailable')
    return int.from_bytes(data, 'little')


class PublisherObserver:
    """Collect bounded raw updater publisher observations without guest mutation."""
    def __init__(self, board, rows, limit=128):
        self.board = board
        self.rows = {row['address']: row for row in rows}
        self.events = []
        self.first = {}
        self.last_after_confirmation = {}
        self.first_by_value = {}
        self.first_after_confirmation_by_value = {}
        self.confirmation_tick = None
        self.omitted = 0
        self.limit = limit
        self.failure = None
        self.writer = None

    def observe(self, cpu, core, pc):
        row = self.rows[pc]
        try:
            from fujimod.emulator import registers
            if live_word(self.board, core, pc) != row['word']:
                raise RuntimeError('Publisher observation differs from checked source')
            event = dict(point=row['name'], core=core, instructions=self.board.instructions,
                         tick=self.board.virtual_ticks, r0=cpu.reg_read(registers.NAMES['r0']))
            if self.writer is not None and row['name'] in self.writer.points:
                self.writer.observe(cpu, core, row['name'])
            self.first.setdefault(row['name'], event)
            values = self.first_by_value.setdefault(row['name'], {})
            if len(values) < 256:
                values.setdefault(str(event['r0']), event)
            if self.confirmation_tick is not None and event['tick'] > self.confirmation_tick:
                self.last_after_confirmation[row['name']] = event
                values = self.first_after_confirmation_by_value.setdefault(row['name'], {})
                if len(values) < 256:
                    values.setdefault(str(event['r0']), event)
            if len(self.events) == self.limit:
                self.events.pop(0)
                self.omitted += 1
            self.events.append(event)
        except Exception as error:
            self.failure = f'{type(error).__name__}: {error}'
            raise


class LiveFatalGuard(FatalGuard):
    """Stop on fatal targets and passively observe separate publisher points."""
    def __init__(self, board, targets, publisher=None):
        self.rows = {row['address']: row for row in targets}
        self.publisher = publisher
        watched = targets + (list(publisher.rows.values()) if publisher else [])
        super().__init__(board, {'union': watched})

    def observe(self, cpu, core, pc):
        if self.phase != 'union':
            raise RuntimeError('Unexpected instruction observation while fatal guard is active')
        if pc not in self.rows:
            if self.publisher is not None and pc in self.publisher.rows:
                self.publisher.observe(cpu, core, pc)
                return
            raise RuntimeError('Unexpected instruction observation while fatal guard is active')
        row = self.rows[pc]
        self.failure = dict(phase='union', source_phase=row['source_phase'], core=core, pc=pc,
                            instructions=self.board.instructions, tick=self.board.virtual_ticks,
                            expected_word=row['word'])
        try:
            if row['size'] != 4:
                raise ValueError('Fetched instruction must be one ARM word')
            word = live_word(self.board, core, pc)
            self.failure['live_word'] = word
            self.failure['live_matches'] = word == row['word']
        except Exception as error:
            self.failure['live_read_error'] = f'{type(error).__name__}: {error}'
        raise RuntimeError(f'Firmware fatal guard stop in {row["source_phase"]} on core {core} at {pc:#x}')


class UnionGuardedExecution:
    """Keep all supplied, source-verified phase targets armed from reset.

    Every fatal target is terminal, even if its live bytes differ from the
    source. Publisher points are separate and passive. The scope reports phases
    with no established fatal targets.
    """
    def __init__(self, board, targets, publisher_rows=()):
        if board.instructions != 0:
            raise ValueError('Fatal guard must be armed before the first instruction')
        if set(targets) != {'rom', 'loader', 'application'} or not any(targets.values()):
            raise ValueError('Fatal guard needs a nonempty target set and explicit phase scope')
        owners, rows = {}, []
        for phase, phase_rows in targets.items():
            for row in phase_rows:
                address = row['address']
                if address in owners:
                    raise ValueError('Fatal target address is shared across phases')
                owners[address] = phase
                rows.append(dict(row, source_phase=phase))
        names = set()
        for row in publisher_rows:
            address, name = row['address'], row['name']
            if address in owners or not isinstance(name, str) or not name or name in names:
                raise ValueError('Duplicate or invalid publisher point')
            owners[address] = 'application'
            names.add(name)
        self.publisher = PublisherObserver(board, publisher_rows) if publisher_rows else None
        self.board = board
        self.armed_at_instruction = board.instructions
        self.armed_cores = len(board.cpus)
        self.scope = {phase: len(phase_rows) for phase, phase_rows in targets.items()}
        self.fatal_guard = LiveFatalGuard(board, rows, self.publisher)
        self.fatal_guard.set_phase('union')

    def run(self, limit):
        require_armed_guard(self.board, self)
        self.board.run(limit)
        require_armed_guard(self.board, self)


def decode_sources(entry, dat, load_map):
    """Decode the located loader and resident units from the registered DAT."""
    if load_map.get('firmware_id') != entry['id'] or load_map.get('firmware_sha256') != entry['source']['sha256']:
        raise ValueError('Load map does not match the registered DAT')
    if len(dat) != entry['source']['size'] or registry.sha256(dat) != entry['source']['sha256']:
        raise ValueError('Source does not match the registered DAT')
    located = load_map['facts']['load_map']['value']
    inverted = registry.invert(dat)
    start, size = located['loader_dat'], located['loader_size']
    if start < 0 or size <= 0 or start + size > len(inverted):
        raise ValueError('Invalid loader source extent')
    units = []
    for unit in located['units']:
        if unit['role'] != 'resident' or unit.get('entry') is None:
            continue
        source = unit['source']
        begin, length = source['dat_offset'], source['size']
        if begin < 0 or begin + length > len(inverted):
            raise ValueError('Invalid unit source extent')
        data = inverted[begin:begin + length]
        if source['compression'] != 'raw':
            data, _ = registry._decoder().decompress(data)
        if len(data) != source['decoded_size'] or registry.sha256(data) != source['sha256']:
            raise ValueError('Decoded unit does not match load map')
        units.append(dict(id=unit['id'], address=unit['address'], role=unit['role'], entry=unit['entry'], data=data))
    return dict(firmware_id=entry['id'], loader=inverted[start:start + size], units=units)


def locate_points(sources):
    """Locate fatal loops and publisher setters in the decoded sources and bind their source words."""
    from tools.bringup.locators.xp4_updater_points import locate
    points = locate(sources['loader'], sources['units'])
    units = {unit['id']: unit for unit in sources['units']}
    rows = [(phase, row) for phase, phase_rows in points['phases'].items() for row in phase_rows]
    rows += [('application', row) for row in points['publishers']]
    for phase, row in rows:
        spec, offset = row['source'], row['source']['offset']
        if spec['kind'] == 'loader' and phase == 'loader' and row['address'] == offset:
            data = sources['loader']
        elif spec['kind'] == 'unit' and phase == 'application' and \
                row['address'] == units[spec['unit']]['address'] + offset:
            data = units[spec['unit']]['data']
        else:
            raise ValueError('Located point is not bound to its decoded source')
        if row['size'] != 4 or offset % 4 or offset + 4 > len(data):
            raise ValueError('Invalid located point extent')
        row['word'] = int.from_bytes(data[offset:offset + 4], 'little')
    return dict(points, firmware_id=sources['firmware_id'])


def make_guarded_execution(board, entry, *, points, publishers=False):
    """Arm the located fatal loops, and optionally the publisher setters, from reset."""
    if points.get('firmware_id') != entry['id']:
        raise ValueError('Located points belong to another firmware')
    publisher_rows = points['publishers'] if publishers else []
    if publishers and not 0 < len(publisher_rows) <= 16:
        raise ValueError('Publisher points need 1 to 16 rows')
    return UnionGuardedExecution(board, points['phases'], publisher_rows)


def require_armed_guard(board, execution):
    """Reject an absent, detached, failed or wrong-board fatal guard."""
    guard = getattr(execution, 'fatal_guard', None)
    if not isinstance(guard, FatalGuard) or guard.board is not board:
        raise RuntimeError('Guarded execution needs the board fatal guard')
    if guard.failure is not None:
        raise RuntimeError(f'Firmware fatal guard is terminal: {guard.failure}')
    publisher = getattr(execution, 'publisher', None)
    if publisher is not None and publisher.failure is not None:
        raise RuntimeError(f'Publisher observer is terminal: {publisher.failure}')
    if guard.phase is None or board.instruction_observer != guard.observe:
        raise RuntimeError('Firmware fatal guard is not armed')
    return guard


def advance(board, budget, execution, observe=None):
    """Advance only through an execution controller that guards transitions.

    The controller owns the guard and must stop at each phase boundary before
    guest execution enters the next phase. No such controller is available
    until the transition evidence has been reviewed.
    """
    require_armed_guard(board, execution)
    while board.instructions < budget and board.failure is None:
        require_armed_guard(board, execution)
        before = board.instructions, board.virtual_ticks
        execution.run(min(CHUNK, budget - board.instructions))
        require_armed_guard(board, execution)
        if board.failure is not None:
            break
        if observe and observe(board):
            break
        if before == (board.instructions, board.virtual_ticks):
            break


def apply_dialog_action(board, dialogue, action):
    """Start a fresh program-coverage epoch just before the final press."""
    epoch = dialogue.final_press()
    if epoch:
        board._native.xp4.reset_nor_program_coverage()
    apply_input(board, *action)
    return epoch


def nor_program_coverage(board):
    """Read the controller's completed-program coverage for the current epoch."""
    candidates = json.loads(board._native.device_states('xp4-serial-flash'))
    if len(candidates) != 1 or 'nor' not in candidates[0]:
        raise ValueError('Expected one XP4 serial-flash device snapshot')
    nor = candidates[0]['nor']
    return dict(program_count=nor['program_count'], programmed_ranges=nor['programmed_ranges'])


def emit_progress(board, dialogue, epoch_started):
    """Emit sparse passive counters to distinguish slow work from a stall."""
    progress = dict(event='progress', instructions=board.instructions, tick=board.virtual_ticks,
                    dialogue_state=dialogue.state, dialogue_index=dialogue.index,
                    final_press_epoch=epoch_started)
    try:
        cores = board.snapshot()['cores']
        progress['cores'] = [dict(cpu=c['cpu'], instructions=c['instructions'], pc=c['pc'],
                                  waiting=c['waiting']) for c in cores]
        hosts = []
        for saved in json.loads(board._native.device_states('xp4-sd')):
            host = saved.get('host') if isinstance(saved, dict) else None
            if isinstance(host, dict) and 'reads' in host and 'card' in host:
                reads = host['reads']
                hosts.append(dict(read_bytes=reads['bytes'],
                                  unique_read_bytes=sum(end - start for start, end in reads['ranges'])))
        progress['sd_hosts'] = hosts
        progress['nor_program_coverage'] = nor_program_coverage(board)
    except Exception as error:
        progress['observation_error'] = f'{type(error).__name__}: {error}'
    print(json.dumps(progress, default=str), flush=True)


def modified_extents(medium, dat, load_map, receipt):
    """The flash a modified update's receipt changes outside the located source extents.

    The section table (the grown host descriptor), the host unit's grown tail
    and any erased flash after another unit that stores mod bytes, compared
    with the DAT like every located extent.
    """
    bias = load_map['flash_dat_bias']
    image = registry.invert(dat)
    extension = receipt.get('extension')
    rows = [('section-table', load_map['table_dat'] - bias, 0x400)]
    if extension is not None:
        host = next(unit for unit in load_map['units'] if unit['id'] == extension['host_unit'])
        rows.append(('host-tail', host['flash_offset'] + extension['old_flash_size'],
                     extension['flash_size'] - extension['old_flash_size']))
        rows += [(f'storage-after-unit-{row["unit"]}', row['flash_offset'], row['bytes'])
                 for row in extension.get('storage', []) if row['unit'] != host['id'] and row['used']]
    return [dict(name=name, offset=offset, bytes=size,
                 sha256=hashlib.sha256(image[bias + offset:bias + offset + size]).hexdigest(),
                 matches=medium[offset:offset + size] == image[bias + offset:bias + offset + size])
            for name, offset, size in rows]


def cold_boot(entry, inputs, retained, plan, budget, *, points, memory=()):
    from tools.bringup.emulator_target import APPLICATION_RECIPES
    from tools.bringup.execution_stage import application_frame, application_scanout
    from tools.bringup.state_value import read_field
    from types import SimpleNamespace
    board = make_board(entry, inputs, retained=retained)
    guard = make_guarded_execution(board, entry, points=points)
    recipe = APPLICATION_RECIPES[entry['id']]
    trajectory, sequences, captured = [], [], []
    last_progress = 0
    cold_dialogue = SimpleNamespace(state='cold-boot', index=0)
    # Each asked range, with the instruction count at which it first read as its expected bytes.
    # A region the running mods write reads as built only between the loader and their first write.
    watched = [dict(address=address, bytes=size, expected_sha256=expected, first_match_instruction=None)
               for address, size, expected in memory]
    def observe(current):
        nonlocal last_progress
        for row in watched:
            if row['first_match_instruction'] is None and row['expected_sha256'] is not None and hashlib.sha256(
                    bytes(current.read_memory(row['address'], row['bytes']))).hexdigest() == row['expected_sha256']:
                row['first_match_instruction'] = current.instructions
        if current.instructions - last_progress >= PROGRESS_INTERVAL:
            emit_progress(current, cold_dialogue, False)
            last_progress = current.instructions
        mode = (read_field(current.read_memory, plan, 'ui_mode'), read_field(current.read_memory, plan, 'system_mode'))
        if not trajectory or trajectory[-1][1:] != mode:
            trajectory.append((current.instructions, *mode))
        if mode != (plan['ui_modes']['rec'], 1):
            sequences.clear()
            return False
        frame = application_frame(current)
        sequence = frame[0].get('sequence') if frame[0].get('layers', 0) >= recipe.rec_layers else None
        sequences.append(sequence)
        if sequence is not None and sequences[-2:] == [sequence, sequence]:
            captured.append(frame)
            return True
        return False
    try:
        advance(board, budget, guard, observe)
    except RuntimeError:
        if guard.fatal_guard.failure is None:
            raise
    emit_progress(board, cold_dialogue, False)
    result = dict(instructions=board.instructions, failure=board.failure, trajectory=trajectory,
                  fatal_guard_failure=guard.fatal_guard.failure, fatal_guard_scope=guard.scope,
                  guard_armed_at_instruction=guard.armed_at_instruction, guard_armed_cores=guard.armed_cores,
                  milestones=board.milestones, settled_rec=False)
    # RAM the caller asks about, read at the end of the run through core 0.
    result['memory'] = [dict(row, sha256=hashlib.sha256(bytes(board.read_memory(row['address'],
                                                                                 row['bytes']))).hexdigest())
                        for row in watched]
    png = None
    if captured:
        framebuffer, png = application_scanout(board, captured[0])
        result['scanout'] = framebuffer['value']
        result['settled_rec'] = (bool(png) and
                                 framebuffer['value'].get('layers', 0) >= recipe.rec_layers)
    return result, png




def mod_region_checks(regions, loaded):
    """Every mod region read as built once the loader had run; the read-only ones still do at REC.

    `regions` are the receipt's rows and `loaded` the cold boot's memory rows,
    which begin with one row per region. A region the receipt marks writable
    holds the mods' data, so only its first match is required.
    """
    rows = None if loaded is None else loaded[:len(regions)]
    return dict(
        mod_regions_in_ram_after_loader=bool(regions) and rows is not None and all(
            row['first_match_instruction'] is not None for row in rows),
        mod_regions_in_ram_at_rec=bool(regions) and rows is not None and all(
            row['sha256'] == region['sha256'] for row, region in zip(rows, regions)
            if not region.get('writable')))


def mod_activity(regions, zeroed, loaded):
    """What the mods wrote by the end of the run: an observation, not a pass condition.

    A writable region that no longer reads as built, and a range the preload
    routine zeroed (and stored no region in) that no longer reads zero, were
    written after the loader.
    """
    rows, rest = loaded[:len(regions)], loaded[len(regions):]
    zero = lambda size: hashlib.sha256(bytes(size)).hexdigest()
    return dict(
        writable_regions_changed=[hex(region['address']) for row, region in zip(rows, regions)
                                  if region.get('writable') and row['sha256'] != region['sha256']],
        zeroed_ranges_written=[hex(row['address']) for row in rest if row['sha256'] != zero(row['bytes'])
                               and not any(row['address'] <= region['address'] < row['address'] + row['bytes']
                                           for region in regions)])


def assess(result):
    """Require a completed stock update, observed programming and a fresh boot."""
    install = result['install']
    progress = install['progress']
    cold = result.get('cold', {})
    return dict(
        confirmation=install['confirmed'],
        final_progress=bool(progress) and progress[-1] == 4,
        no_status_calls=not install['status'],
        no_error_panel=not install['error_panel'],
        native_integrity=install['failure'] is None and cold.get('failure') is None,
        fatal_guards=install['fatal_guard_failure'] is None and cold.get('fatal_guard_failure') is None,
        completed_program=install['program_count'] > 0 and install['programmed_extent_bytes'] > 0,
        dat_extents_match=bool(result['post_extents']) and all(row['matches'] for row in result['post_extents']),
        fresh_no_card_rec=cold.get('settled_rec') is True,
    )


def declared_firmwares():
    """Firmware ids whose directory declares XP4 updater inputs."""
    return sorted(fid for fid, entry in registry.entries().items() if stock_facts.firmware_file(entry, INPUTS).is_file())


def card_contact(entry, inputs):
    """The declared card-present input, or None when the firmware declares none."""
    if inputs['card_contact'] is None:
        return None
    if inputs['card_contact'].get('source') != 'catalog':
        raise ValueError('Only a catalog card-contact source is supported')
    return card_contact_from_catalog(entry)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--firmware', required=True, choices=declared_firmwares())
    parser.add_argument('--record', action='store_true')
    parser.add_argument('--smoke', action='store_true', help='run the same boards for one million instructions')
    parser.add_argument('--out', type=Path, help='fresh result directory')
    parser.add_argument('--budget', type=int, help='instruction budget for an observation run (cannot record)')
    parser.add_argument('--frames', type=Path, help='fresh directory: scanned-out frames as PNG at each change, and frames.json')
    parser.add_argument('--update', type=Path,
                        help='install this modified DAT (tools.firmware_update output, with its .json receipt '
                             'beside it) instead of the registered one; an observation that cannot record')
    parser.add_argument('--index', type=Path,
                        help='explicit corpus index for the cold-boot probe plan (default: the committed locator facts)')
    args = parser.parse_args(argv)
    if args.budget is not None and args.record:
        parser.error('--budget is a reduced observation and cannot record')
    if args.update is not None and (args.record or args.smoke):
        parser.error('--update qualifies a modified DAT; it cannot record the stock stage or run as a smoke')
    from tools.bringup.probe_plan import prepare
    from tools.bringup.xp4_updater_dialog import Dialog, classify
    from tools.bringup.execution_stage import application_frame
    from PIL import Image
    entry = registry.load(args.firmware)
    rom_start_firmware, _declared_rom_start = rom_start_facts(entry)
    inputs = updater_inputs(entry)
    contact = card_contact(entry, inputs)
    dat = registry.source_path(entry).read_bytes()
    if len(dat) != entry['source']['size'] or registry.sha256(dat) != entry['source']['sha256']:
        raise ValueError('The DAT does not match the registered stock update')
    load_map = json.loads(stock_facts.firmware_file(entry, 'update-load-map.json').read_text())
    located = load_map['facts']['load_map']['value']
    points = locate_points(decode_sources(entry, dat, load_map))
    # Compiled before the install so a missing corpus index stops the run at once, not after it.
    cold_plan = None if args.smoke else prepare(args.firmware, None, args.index)
    receipt = None
    if args.update is not None:
        # The guard points come from the stock decode above; the card holds the modified update.
        from tools.firmware_update import validate_container
        stock, dat = dat, args.update.read_bytes()
        validate_container(dat, stock)
        receipt = json.loads(args.update.with_suffix('.json').read_text())
        # Units a mod's stock words changed are compared with this DAT like every located extent.
        if receipt['sha256'] != registry.sha256(dat) or receipt['source_sha256'] != entry['source']['sha256']:
            raise ValueError('The modified DAT differs from its receipt')
    out = args.out or ROOT / 'tools/bringup/build' / args.firmware / ('xp4-updater-' + uuid4().hex[:12])
    out.mkdir(parents=True, exist_ok=False)
    budget = args.budget if args.budget is not None else (SMOKE_BUDGET if args.smoke else inputs['install_budget'])
    frames = None
    if args.frames is not None:
        args.frames.mkdir(parents=True, exist_ok=False)
        frames = dict(dir=args.frames, last=None, log=[])
    board = make_board(entry, inputs, dat=dat, card_contact=contact, rl78_peer=True)
    before = board.nor_medium()
    # The board's NOR starts as the registered firmware, whichever DAT the card holds.
    pre = compare_extents(before, dat if receipt is None else stock, located)
    # A declared virtual erased sector ensures that a same-version update has
    # firmware bytes to restore; this is not a claim about physical flash.
    unit = next(row for row in pre if row['name'] == inputs['erased_unit'])
    sector = board.profile.board['serial_flash']['geometry']['erase_bytes']
    end = unit['offset'] + unit['bytes']
    if sector <= 0 or end % sector or unit['bytes'] < sector or not all(row['matches'] for row in pre):
        raise ValueError('The virtual erased sector must be aligned in a matching update extent')
    initial = before[:end-sector] + bytes([255]) * sector + before[end:]
    if initial == before:
        raise ValueError('The declared erased sector was already erased')
    del board
    board = make_board(entry, inputs, dat=dat, retained=initial, card_contact=contact, rl78_peer=True)
    if board.nor_medium() != initial:
        raise ValueError('Install board did not retain the declared medium')
    pre = compare_extents(initial, dat, located)
    guard = make_guarded_execution(board, entry, points=points, publishers=True)
    dialog = inputs['dialog']

    def resolve(key):
        return resolve_key(entry, key, release_sample=dialog['release_sample'])
    held_pad, held_pressed, _ = resolve(inputs['held_key'])
    dialogue = Dialog(dialog, inputs['held_key'], resolve=resolve)
    apply_input(board, held_pad, held_pressed)
    epoch = False
    last_log = 0
    error_panel = False
    def interact(current):
        nonlocal epoch, last_log, error_panel
        state, frame = application_frame(current)
        kind = None
        if frame is not None:
            image = Image.frombytes('RGBA', (frame['width'], frame['height']), bytes(frame['rgba']))
            kind = classify(image, dialog)
            if frames is not None:
                dump_frame(frames, current, frame, kind, dialogue)
            # A declared whole-frame fingerprint is an independently observed
            # error panel, separate from the status publisher.
            if inputs['error_frame_sha256'] is not None:
                error_panel |= (hashlib.sha256(image.convert('RGB').tobytes()).hexdigest()
                                == inputs['error_frame_sha256'])
        action = dialogue.observe(kind, current.virtual_ticks)
        guard.publisher.confirmation_tick = dialogue.confirmation_tick
        if action is not None:
            epoch |= apply_dialog_action(current, dialogue, action)
        if current.instructions - last_log >= PROGRESS_INTERVAL:
            emit_progress(current, dialogue, epoch)
            last_log = current.instructions
        after = guard.publisher.first_after_confirmation_by_value
        return error_panel or bool(after.get('status'))
    try:
        advance(board, budget, guard, interact)
    except RuntimeError:
        if guard.fatal_guard.failure is None:
            raise
    finally:
        # Written even when the run raises, so a refused run keeps its frame log.
        if frames is not None:
            (frames['dir'] / 'frames.json').write_text(json.dumps(frames['log'], indent=2) + '\n')
    coverage = nor_program_coverage(board)
    retained = board.nor_medium()
    post = compare_extents(retained, dat, located)
    modified = None
    if receipt is not None:
        modified = dict(update_sha256=receipt['sha256'], before=modified_extents(initial, dat, located, receipt),
                        after=modified_extents(retained, dat, located, receipt))
    publisher = guard.publisher
    progress = [publisher.last_after_confirmation['progress']] if 'progress' in publisher.last_after_confirmation else []
    status = sorted((event for event in publisher.first_by_value.get('status', {}).values()), key=lambda x: x['tick'])
    records = [dict(name='XP4 NOR program complete', address=NOR_BASE+lo, size=hi-lo, tick=1)
               for lo, hi in coverage['programmed_ranges']]
    install = dict(instructions=board.instructions, failure=board.failure,
                   fatal_guard_failure=guard.fatal_guard.failure, guard_scope=guard.scope,
                   confirmed=dialogue.confirmation_tick is not None and epoch,
                   progress=[event['r0'] for event in progress], status=[event['r0'] for event in status],
                   error_panel=error_panel, program_count=coverage['program_count'],
                   programmed_extent_bytes=programmed_unit_bytes(records, post, 0))
    # The held key is applied before the first tick, then each dialog action in order.
    install['applied_inputs'] = [dict(pad=held_pad, value=held_pressed, tick=0)] + dialogue.actions
    result = dict(firmware_id=args.firmware, stage=STAGE, rom_start_firmware=rom_start_firmware,
                  install=install, pre_extents=pre,
                  post_extents=post, **({} if modified is None else dict(modified_update=modified)),
                  declared_inputs=dict(
                      rom='rom-start.generated.json', updater=str(stock_facts.firmware_file(entry, INPUTS).relative_to(ROOT)),
                      serial_flash_strap=inputs['serial_flash_word'],
                      serial_flash_gate=inputs['mapped_read_states'],
                      initial_nor=dict(unit=inputs['erased_unit'], state='final sector erased', bytes=sector,
                          basis='Virtual same-version update fixture; physical state unmeasured.'),
                      card_contact=contact if contact is not None else inputs.get('card_contact_basis'),
                      held_key=dict(inputs['held_key'], pad=held_pad, pressed=held_pressed),
                      dialog=dict(steps=dialog['steps'], basis=dialog.get('basis')),
                      updater_peer=dict(protocol='RL78 Protocol A', **inputs['updater_peer'])))
    if args.smoke:
        fresh = make_board(entry, inputs, retained=retained)
        fresh_guard = make_guarded_execution(fresh, entry, points=points)
        advance(fresh, SMOKE_BUDGET, fresh_guard)
        result['cold'] = dict(instructions=fresh.instructions, failure=fresh.failure,
                              fatal_guard_failure=fresh_guard.fatal_guard.failure,
                              retained_nor_unchanged=fresh.nor_medium() == retained)
        result['smoke_passed'] = (board.instructions == SMOKE_BUDGET and fresh.instructions == SMOKE_BUDGET and
                                  board.failure is None and fresh.failure is None and guard.fatal_guard.failure is None and
                                  fresh_guard.fatal_guard.failure is None and result['cold']['retained_nor_unchanged'])
        passed = result['smoke_passed']
    else:
        regions = [] if receipt is None or receipt.get('extension') is None else receipt['extension']['regions']
        zeroed = [] if not regions else receipt['extension'].get('zero', [])
        preliminary = assess(result)
        ready = all(passed for name, passed in preliminary.items()
                    if name not in ('fresh_no_card_rec',))
        if ready:
            cold, png = cold_boot(entry, inputs, retained, cold_plan, inputs['cold_budget'], points=points,
                                  memory=[(row['address'], row['bytes'], row['sha256']) for row in regions]
                                  + [(row['address'], row['end'] - row['address'], None) for row in zeroed])
            result['cold'] = cold
            if png:
                # The settled cold-boot REC scanout, for review beside the result.
                (out / 'cold-rec.png').write_bytes(png)
        result['checks'] = assess(result)
        if modified is not None:
            # The modified flash was really written, and the stock loader put every mod region in RAM.
            result['checks']['modified_flash_written'] = (
                all(row['matches'] for row in modified['after'])
                and any(not row['matches'] for row in modified['before']))
            loaded = result.get('cold', {}).get('memory')
            result['checks'].update(mod_region_checks(regions, loaded))
            if loaded is not None:
                result['cold']['mod_activity'] = mod_activity(regions, zeroed, loaded)
        passed = all(result['checks'].values())
    result['passed'] = passed
    (out / 'result.json').write_text(json.dumps(result, indent=2, default=str) + '\n')
    if args.record and not args.smoke and passed:
        from tools.bringup import progress as records
        records.record(entry, STAGE, 'pass', source=(
            f'tools/verify_xp4_updater_emulator.py: updater progress 4, no status calls, '
            f'{coverage["program_count"]} post-confirmation programs; {len(post)} DAT extents match; '
            f'fresh no-card REC at {cold["instructions"]} instructions. Virtual inputs declared in {INPUTS}.'))
    print(json.dumps(dict(output=str(out), passed=passed, checks=result.get('checks')), default=str))
    return 0 if passed else 1


if __name__ == '__main__':
    raise SystemExit(main())
