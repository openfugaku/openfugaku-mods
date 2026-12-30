"""Build an X-Processor 4 stock-updater DAT (outer type 6) from an image mod.

The XP4 stock loader copies a raw unit from mapped serial flash to RAM with
one read of the `flash_size` bytes its section-table descriptor names. Both
packaging policies use that copy: a raw unit (the host) is followed by erased
flash, and its descriptor's `flash_size` grows to cover bytes stored there.

- `xp4-type6-raw-unit-tail` adds no code. The initialized mod regions are
  stored where the grown copy puts them at the RAM addresses the mod build
  linked them at. It fits a body whose mod regions all follow one host unit.
- `xp4-type6-preload` stores a small routine (`xp4_preload.S`, written for
  this purpose) in the host's grown copy and points the loader's call of its
  application load routine at it. The routine zeroes the listed RAM, reads the
  mod regions from the erased flash after the loader's raw modules to wherever
  they are linked, and continues at the stock routine. It fits a body whose
  mod regions lie outside any grown copy.

Stock words a mod patches are re-encoded into the unit that holds them.
`fujimod.firmware` recomputes the five type-6 integrity words.

Everything firmware-specific is located from the registered update and its
`update-load-map.json`; `locate_policy` checks the loader and application code
the policy depends on, and the mod target carries its result.
"""
import json
from pathlib import Path
import struct

ROOT = Path(__file__).resolve().parents[1]

FORMAT = 'xp4-type6-raw-unit-tail'
PRELOAD_FORMAT = 'xp4-type6-preload'
FORMATS = (FORMAT, PRELOAD_FORMAT)
# The preload routine and the most RAM it and its configuration words may take.
PRELOAD_SOURCE = ROOT / 'decomp/mods/lib/flash-preload/xp4_preload.S'
PRELOAD_CAPACITY = 0x400
# The least RAM worth reserving when the grown copy has no free page: the routine and about a dozen pieces.
PRELOAD_MINIMUM = 0x180
# A runtime-zero range starts and ends on a 32-byte boundary, the size of a data cache maintenance step.
RUNTIME_ZERO_ALIGNMENT = 32
# Everything the stock loader itself reads lies below 16 MiB; its reader is not shown to work above that.
LOADER_FLASH_LIMIT = 1 << 24
PRELOAD_TOOLCHAIN = 'arm-embedded-7.3.1-armv7a'
PAGE = 0x1000
# The loader's reader hands whole blocks to a DMA transfer whose mode it picks from the RAM address
# (128-byte aligned or not) and copies any remainder more slowly. Stock only gives it aligned
# addresses and lengths, so every stored piece is whole 128-byte blocks at such addresses.
PIECE_ALIGNMENT = 0x80
OUTER_TYPE = 6
# DAT offsets of the type-6 header (fujimod/crates/firmware/src/sums.rs).
HEADER_BYTES = 0x274
IMAGE_SUM_WORD = 0x20c
# Section-table descriptor: nine little-endian words.
DESCRIPTOR_BYTES = 0x24
ID, ADDRESS, DECLARED, BSS, BSS_SIZE, FLASH_OFFSET, FLASH_SIZE, HEADER, COMPRESSED = range(9)
ERASED = 0xff


def word(data, offset):
    return struct.unpack_from('<I', data, offset)[0]


def number(value):
    return int(value, 0) if isinstance(value, str) else value


def sums(source):
    from fujimod import firmware
    return firmware.update_sums(bytes(source))


def validate_container(source, stock):
    """A type-6 update that differs from stock only inside the flash image and its integrity word."""
    if len(source) != len(stock) or len(source) < HEADER_BYTES or word(source, 0) != OUTER_TYPE:
        raise ValueError('Update container type or size differs from stock')
    rows = sums(source)
    if any(row['stored'] != row['computed'] for row in rows):
        raise ValueError('Update integrity word differs: '
                         + ', '.join(row['name'] for row in rows if row['stored'] != row['computed']))
    image = next(row for row in rows if row['name'] == 'image')
    if image['stored_at'] != IMAGE_SUM_WORD or image['start'] != HEADER_BYTES:
        raise ValueError('Unexpected type-6 image extent')
    end = image['start'] + image['size']
    header = bytearray(source[:HEADER_BYTES])
    header[IMAGE_SUM_WORD:IMAGE_SUM_WORD + 4] = stock[IMAGE_SUM_WORD:IMAGE_SUM_WORD + 4]
    if bytes(header) != stock[:HEADER_BYTES] or source[end:] != stock[end:]:
        raise ValueError('Update identity, version, extents, table or trailing segments changed')
    return rows


def descriptors(inverted, mapping):
    """The stock section table's descriptors, each with the DAT offset it is stored at."""
    table, address = mapping['table_dat'], mapping['table_address']
    at = table + word(inverted, table) - address
    rows = []
    while struct.unpack_from('<b', inverted, at)[0] != -1:
        if at + DESCRIPTOR_BYTES > table + 0x400 or len(rows) > 32:
            raise ValueError('Section table has no terminator')
        rows.append(dict(dat=at, words=list(struct.unpack_from('<9I', inverted, at))))
        at += DESCRIPTOR_BYTES
    return rows


# --- Code evidence: who reads a descriptor, and how much the loader copies. ---

def _arm():
    import capstone
    disassembler = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_ARM)
    disassembler.detail = True
    return disassembler


def _instructions(code, start, end, base=0):
    disassembler = _arm()
    for offset in range(start, end, 4):
        yield offset, next(disassembler.disasm(code[offset - base:offset - base + 4], offset), None)


def _branch_target(instruction):
    import capstone.arm as arm
    if instruction is None or instruction.mnemonic != 'bl' or instruction.operands[0].type != arm.ARM_OP_IMM:
        return None
    return instruction.operands[0].imm & 0xffffffff


def _memory_read(instruction, displacement):
    """(destination register, base register) of `ldr rD, [rB, #displacement]`, or None."""
    import capstone.arm as arm
    if instruction is None or instruction.mnemonic != 'ldr' or len(instruction.operands) != 2:
        return None
    destination, memory = instruction.operands
    if (memory.type != arm.ARM_OP_MEM or memory.mem.disp != displacement or memory.mem.index
            or instruction.writeback):
        return None
    return instruction.reg_name(destination.reg), instruction.reg_name(memory.mem.base)


def _move_immediate(instruction):
    """(register, value) of `mov rD, #value`, or None."""
    import capstone.arm as arm
    if instruction is None or instruction.mnemonic != 'mov' or len(instruction.operands) != 2:
        return None
    destination, value = instruction.operands
    if value.type != arm.ARM_OP_IMM:
        return None
    return instruction.reg_name(destination.reg), value.imm


def host_copy(loader, routine, lookup, host):
    """The reader the loader routine calls with the host descriptor's `flash_size` as its length.

    Follows `mov r0, #host; bl lookup`, the register the result is kept in, and
    that register's `ldr r2, [reg, #0x18]` before a `bl`: the stock raw copy.
    Returns (lookup call address, reader address).
    """
    kept, call = None, None
    pending = False
    previous = None
    size_from = None
    for offset, instruction in _instructions(loader, routine, min(routine + 0x200, len(loader))):
        if instruction is None:
            break
        target = _branch_target(instruction)
        if target == lookup:
            pending = _move_immediate(previous) == ('r0', host)
            if pending:
                call, kept = offset, None
        elif pending and kept is None and instruction.mnemonic in ('mov', 'subs', 'movs'):
            operands = instruction.op_str.replace(' ', '').split(',')
            if operands[1:] in (['r0'], ['r0', '#0']) and operands[0] != 'r0':
                kept = operands[0]
        elif kept is not None:
            read = _memory_read(instruction, 4 * FLASH_SIZE)
            if read == ('r2', kept):
                size_from = offset
            elif target is not None and size_from is not None:
                return call, target
            elif size_from is not None and instruction.op_str.replace(' ', '').startswith('r2,'):
                size_from = None
        if instruction.mnemonic == 'pop' and 'pc' in instruction.op_str and call is not None and kept is not None:
            break
        previous = instruction
    raise ValueError(f'Stock loader routine at {routine:#x} does not copy unit {host} by its descriptor size')


def descriptor_lookups(image, skip=()):
    """Every call of a section-table lookup in a RAM image: [(call address, unit id or None)].

    A lookup steps signed id bytes `DESCRIPTOR_BYTES` apart (`ldrsb rT, [rB, #0x24]!`).
    The id is the immediate of the `mov r0, #id` before the call; None when it is not one.
    """
    import numpy as np
    words = np.frombuffer(image[:len(image) // 4 * 4], dtype='<u4')
    steps = np.nonzero((words & 0xfff00fff) == 0xe1f002d4)[0] * 4
    steps = [int(at) for at in steps if not any(low <= at < high for low, high in skip)]
    if not steps:
        return []
    calls = np.nonzero((words & 0xff000000) == 0xeb000000)[0]
    offsets = (words[calls] & 0xffffff).astype(np.int64)
    offsets = np.where(offsets & 0x800000, offsets - 0x1000000, offsets)
    targets = calls.astype(np.int64) * 4 + 8 + offsets * 4
    rows = []
    for step in steps:
        for index in np.nonzero((targets > step - 0x40) & (targets <= step))[0]:
            at = int(calls[index]) * 4
            if any(low <= at < high for low, high in skip):
                continue
            previous = int(words[at // 4 - 1])
            rows.append((at, previous & 0xff if previous & 0xfffff000 == 0xe3a00000
                         and not previous & 0xf00 else None))
    return sorted(set(rows))


def ranges_overlap(low, high, other_low, other_high):
    return low < other_high and other_low < high


def check_extension(mapping, plan, reservations, host, capacity):
    """The RAM the grown copy also writes must belong to nobody but the host's own BSS."""
    low, high = host['address'] + host['flash_size'], host['address'] + capacity
    owners = [(region['name'], region['address'],
               region['address'] + max(region['source']['decoded_size'], region['source']['size']))
              for region in plan['regions']]
    owners += [(row['name'] + ' BSS', row['address'], row['address'] + row['size']) for row in plan['bss']
               if row['address'] != host['bss']]
    owners += [(row['name'], row['address'], row['address'] + row['size']) for row in reservations]
    for name, start, end in owners:
        if start == host['address']:
            continue
        if ranges_overlap(low, high, start, end):
            raise ValueError(f'Grown copy of unit {host["id"]} would overwrite {name}')
    if any(unit['id'] != host['id'] and unit['flash_size']
           and ranges_overlap(host['flash_offset'], host['flash_offset'] + capacity,
                              unit['flash_offset'], unit['flash_offset'] + unit['flash_size'])
           for unit in mapping['units']):
        raise ValueError(f'Flash after unit {host["id"]} belongs to another unit')


def _survey(inverted, mapping, preloaded, image):
    """What both policies read from the update: descriptors, units, block size and who looks units up."""
    table = descriptors(inverted, mapping)
    by_id = {row['words'][ID]: row for row in table}
    units = {unit['id']: unit for unit in mapping['units']}
    for unit_id, unit in units.items():
        row = by_id.get(unit_id)
        if row is None or (row['words'][FLASH_OFFSET], row['words'][FLASH_SIZE]) != (unit['flash_offset'],
                                                                                     unit['flash_size']):
            raise ValueError(f'Section table and load map disagree on unit {unit_id}')
    sizes = [unit['flash_size'] for unit in units.values() if unit['flash_size']]
    loader = image[:mapping['loader_size']]
    return dict(by_id=by_id, units=units, alignment=min(size & -size for size in sizes), loader=loader,
                lookup=preloaded['descriptor_lookup'],
                loader_ids={unit_id for _, unit_id in descriptor_lookups(loader)})


def _copied_raw(survey, unit):
    """A unit the loader could copy raw to its own RAM address."""
    row = survey['by_id'][unit['id']]['words']
    return unit['source']['compression'] == 'raw' and unit['address'] and not row[COMPRESSED] and not row[HEADER]


def _following(survey, unit):
    """The flash offset of the next unit, which bounds what `unit` may grow into."""
    return min((other['flash_offset'] for other in survey['units'].values()
                if other['flash_offset'] > unit['flash_offset']), default=None)


def routine_end(loader, routine):
    """The address of a loader routine's first return."""
    end = routine
    for end, instruction in _instructions(loader, routine, min(routine + 0x400, len(loader))):
        if instruction is None or (instruction.mnemonic == 'pop' and 'pc' in instruction.op_str) \
                or (instruction.mnemonic == 'bx' and instruction.op_str == 'lr'):
            break
    return end


def routine_lookups(loader, routine):
    """Unit ids a loader routine looks up before its first return (None for a computed id)."""
    end = routine_end(loader, routine)
    return {unit_id for at, unit_id in descriptor_lookups(loader) if routine <= at < end}


def _host_copy(survey, preloaded, host_id):
    """The loader routine that copies unit `host_id` by its descriptor size: (routine, lookup call, reader)."""
    loader = survey['loader']
    for call in preloaded['normal_load_calls']:
        try:
            lookup_call, reader = host_copy(loader, call['target'], survey['lookup'], host_id)
        except ValueError:
            continue
        if lookup_call >= routine_end(loader, call['target']):
            # The scan ran on into a later routine; that routine's own call will match.
            continue
        table_copy = preloaded['normal_table_copy']
        if reader not in [_branch_target(instruction)
                          for _, instruction in _instructions(loader, table_copy, table_copy + 0x30)]:
            raise ValueError('Host unit reader is not the loader routine that reads the section table')
        return call, lookup_call, reader
    raise ValueError(f'No stock loader routine copies unit {host_id} by its descriptor size')


def _application_lookups(mapping, image, host_id):
    """Unit ids looked up after the loader. None of them may be the host: its size no longer names the unit."""
    lookups = descriptor_lookups(image, skip=[(0, mapping['loader_size'])])
    if any(unit_id is None for _, unit_id in lookups):
        raise ValueError('A section-table lookup outside the loader takes a computed unit id')
    application_ids = sorted({unit_id for _, unit_id in lookups})
    if host_id in application_ids:
        raise ValueError(f'Code outside the loader looks up unit {host_id}')
    return application_ids


def _check_host_flash(inverted, mapping, host, capacity, alignment):
    bias, flash = mapping['flash_dat_bias'], host['flash_offset']
    stored = inverted[bias + flash:bias + flash + host['flash_size']]
    if any(stored[host['source']['size']:]):
        raise ValueError('Stock host unit is not zero padded to its flash size')
    tail = inverted[bias + flash + host['flash_size']:bias + flash + capacity]
    if tail != bytes([ERASED]) * len(tail):
        raise ValueError('Flash after the host unit is not erased')
    if capacity % alignment:
        raise ValueError('Host flash capacity is not block aligned')


def locate(inverted, mapping, plan, preloaded, image, card_regions, reservations=()):
    """Locate and check the raw-unit-tail policy from the update's own bytes and located facts.

    `image` is the stock RAM image of `plan` (loader at 0), `preloaded` the
    located XP4 loader fact, `card_regions` the mod target's regions.
    """
    survey = _survey(inverted, mapping, preloaded, image)
    by_id, units, alignment = survey['by_id'], survey['units'], survey['alignment']
    regions = sorted((number(row['address']), number(row['address']) + number(row['size'])) for row in card_regions)
    if not regions:
        raise ValueError('Mod target has no SD card region to package')
    candidates = []
    for unit in units.values():
        if not _copied_raw(survey, unit) or unit['address'] + unit['flash_size'] > regions[0][0]:
            continue
        following = _following(survey, unit)
        if following is None:
            continue
        capacity = following - unit['flash_offset']
        if unit['address'] + capacity >= regions[-1][1]:
            candidates.append((unit['address'], unit, capacity))
    if not candidates:
        raise ValueError('No raw unit the stock loader copies has erased flash that reaches the mod regions')
    _, host, capacity = max(candidates, key=lambda row: row[0])
    host_id = host['id']
    if host_id not in survey['loader_ids']:
        raise ValueError(f'Stock loader never looks up unit {host_id}')
    _check_host_flash(inverted, mapping, host, capacity, alignment)
    # The loader copies `flash_size` bytes of the host with its section-table reader.
    _, lookup_call, reader = _host_copy(survey, preloaded, host_id)
    application_ids = _application_lookups(mapping, image, host_id)
    bss = (host['bss'], host['bss'] + host['bss_size'])
    for low, high in regions:
        if low < host['address'] + host['flash_size'] or ranges_overlap(low, high, *bss):
            raise ValueError('Mod region lies in RAM the stock host copy or its BSS clear owns')
    check_extension(mapping, plan, reservations, host, capacity)
    return dict(format=FORMAT, alignment=alignment, host_unit=host_id, host_address=host['address'],
                host_flash_offset=host['flash_offset'], host_flash_size=host['flash_size'],
                flash_capacity=capacity, descriptor_dat=by_id[host_id]['dat'],
                loader=dict(lookup=survey['lookup'], lookup_call=lookup_call, reader=reader),
                application_lookups=application_ids)


# --- The preload policy: a routine in the host's grown copy places the regions. ---

def flash_aperture(loader, routine, reader):
    """The address the loader adds to a flash offset before its reader call in `routine`.

    The loader passes the reader `translate(descriptor flash offset)`; the
    translation is one `add r0, r0, #aperture`.
    """
    import capstone.arm as arm
    previous = None
    for offset, instruction in _instructions(loader, routine, min(routine + 0x200, len(loader))):
        target = _branch_target(instruction)
        if target == reader and previous is not None:
            for _, step in _instructions(loader, previous, min(previous + 0x20, len(loader))):
                if (step is not None and step.mnemonic == 'add' and len(step.operands) == 3
                        and [step.reg_name(operand.reg) for operand in step.operands[:2]] == ['r0', 'r0']
                        and step.operands[2].type == arm.ARM_OP_IMM):
                    return step.operands[2].imm & 0xffffffff
            break
        if target is not None:
            previous = target
    raise ValueError('Stock loader does not translate a flash offset before its reader call')


def preload_hook(survey, preloaded, routine_call, host_id):
    """The loader's call of the routine that runs next after the host's: (call address, word, routine).

    The loader calls its load routines one after another; the call that
    follows the host routine's is the one the preload replaces. Its routine
    must look up a unit of its own by immediate id (the application), so a
    body whose loader orders the calls differently is refused.
    """
    loader = survey['loader']
    calls = preloaded['normal_load_calls']
    index = calls.index(routine_call)
    if index + 1 >= len(calls) or calls[index + 1]['address'] != routine_call['address'] + 4:
        raise ValueError('No stock loader call follows the host unit copy')
    following = calls[index + 1]
    address, routine = following['address'], following['target']
    instruction = next(_instructions(loader, address, address + 4))[1]
    if _branch_target(instruction) != routine:
        raise ValueError('Stock loader call after the host unit copy is not a direct call')
    ids = routine_lookups(loader, routine)
    if not ids or None in ids or host_id in ids or not ids <= set(survey['units']):
        raise ValueError('Stock loader routine after the host unit copy does not load a unit of its own')
    return address, word(loader, address), routine


def free_address(low, high, size, owners, step=PAGE):
    """The lowest `step`-aligned address in [low, high) with `size` bytes that no owner range overlaps."""
    address = (low + step - 1) // step * step
    while address + size <= high:
        blocker = max((end for start, end in owners if ranges_overlap(address, address + size, start, end)),
                      default=None)
        if blocker is None:
            return address
        address = (blocker + step - 1) // step * step
    return None


def routine_place(low, high, owners):
    """(address, capacity) for the preload routine in [low, high), or None.

    A free page when there is one. Otherwise the first gap between owners that
    holds `PRELOAD_MINIMUM` bytes from a 128-byte boundary, with the bytes up
    to the next owner as its capacity.
    """
    address = free_address(low, high, PRELOAD_CAPACITY, owners)
    if address is not None:
        return address, PRELOAD_CAPACITY
    address = free_address(low, high, PRELOAD_MINIMUM, owners, PIECE_ALIGNMENT)
    if address is None:
        return None
    end = min([start for start, _ in owners if start >= address + PRELOAD_MINIMUM] + [high])
    return address, min(PRELOAD_CAPACITY, end - address) // 4 * 4


def spare_storage(inverted, mapping, survey, skip, measured_end):
    """Erased flash between another unit and the next one, as storage rows in flash order.

    An erased range in the update does not show that a camera leaves it erased,
    so only flash below `measured_end` counts: the end of the flash a camera's
    NOR backup matched the update in (None: no such backup, no spare storage).
    """
    bias, rows = mapping['flash_dat_bias'], []
    for unit in sorted(survey['units'].values(), key=lambda unit: unit['flash_offset']):
        following = _following(survey, unit)
        if unit['id'] in skip or following is None or measured_end is None:
            continue
        start, end = unit['flash_offset'] + unit['flash_size'], min(following, LOADER_FLASH_LIMIT, measured_end)
        if start < end and inverted[bias + start:bias + following] == bytes([ERASED]) * (following - start):
            rows.append(dict(unit=unit['id'], flash_offset=start, bytes=end - start))
    return rows


def locate_preload(inverted, mapping, plan, preloaded, image, card_regions, reservations=(), spare=(),
                   boot_header=None, measured_end=None):
    """Locate and check the preload policy from the update's own bytes and located facts.

    As `locate`; `spare` holds the target's spare-memory ranges as (start, end)
    and `boot_header` the located boot header fact, which says how much of the
    loader the first stage copies to RAM. `measured_end` bounds the storage
    beyond the raw modules' own tails (see `spare_storage`).
    """
    survey = _survey(inverted, mapping, preloaded, image)
    by_id, units, alignment = survey['by_id'], survey['units'], survey['alignment']
    loader, bias = survey['loader'], mapping['flash_dat_bias']
    regions = sorted((number(row['address']), number(row['address']) + number(row['size'])) for row in card_regions)
    if not regions:
        raise ValueError('Mod target has no SD card region to package')
    # RAM the routine may not take: mod regions, spare-memory leases, every unit and BSS, reservations.
    owners = regions + sorted(spare)
    owners += [(region['address'], region['address'] + max(region['source']['decoded_size'],
                                                              region['source']['size']))
               for region in plan['regions']]
    owners += [(row['address'], row['address'] + row['size']) for row in plan['bss']]
    owners += [(row['address'], row['address'] + row['size']) for row in reservations]
    refusals = []
    for unit in sorted(units.values(), key=lambda unit: -unit['address']):
        host_id = unit['id']
        following = _following(survey, unit)
        if not _copied_raw(survey, unit) or host_id not in survey['loader_ids'] or following is None:
            continue
        capacity = following - unit['flash_offset']
        try:
            _check_host_flash(inverted, mapping, unit, capacity, alignment)
            routine_call, lookup_call, reader = _host_copy(survey, preloaded, host_id)
            application_ids = _application_lookups(mapping, image, host_id)
            check_extension(mapping, plan, reservations, unit, capacity)
            place = routine_place(unit['address'] + unit['flash_size'], unit['address'] + capacity, owners)
            if place is None:
                raise ValueError(f'Grown copy of unit {host_id} has no free RAM for the preload routine')
            address, reserved = place
        except ValueError as error:
            refusals.append(str(error))
            continue
        host = unit
        break
    else:
        raise ValueError('No raw unit the stock loader copies can hold the preload routine: '
                         + ('; '.join(refusals) or 'none is copied by its descriptor size'))
    routine = routine_call['target']
    hook, hook_word, continuation = preload_hook(survey, preloaded, routine_call, host_id)
    copied = None if boot_header is None else boot_header['continuation']
    aperture = flash_aperture(loader, routine, reader)
    if copied is not None and (
            boot_header['flash_aperture'] != aperture or copied['copy_destination'] != 0
            or copied['copy_source'] != aperture + mapping['loader_dat'] - bias
            or not max(hook, reader, continuation) < copied['copy_size'] <= mapping['loader_size']):
        raise ValueError('Loader call, reader or flash aperture is outside the loader copy the boot header makes')
    if abs(address - hook - 8) >= 1 << 25 or abs(continuation - address) >= 1 << 25:
        raise ValueError('Preload routine is out of branch range of the stock loader')
    # Storage: the erased flash after each raw unit the host's routine copies, less the routine's own bytes.
    storage = []
    stub_flash = host['flash_offset'] + address - host['address']
    module_ids = sorted(unit_id for unit_id in routine_lookups(loader, routine) if unit_id is not None)
    for unit_id in module_ids:
        unit, end = units.get(unit_id), None if unit_id not in units else _following(survey, units[unit_id])
        if unit is None or end is None or not _copied_raw(survey, unit) or unit_id in application_ids:
            continue
        start = unit['flash_offset'] + unit['flash_size']
        if inverted[bias + start:bias + end] != bytes([ERASED]) * (end - start):
            continue
        pieces = [(start, end)] if unit_id != host_id else [(start, stub_flash),
                                                              (stub_flash + reserved, end)]
        storage += [dict(unit=unit_id, flash_offset=low, bytes=high - low) for low, high in pieces if high > low]
    storage.sort(key=lambda row: row['flash_offset'])
    storage += spare_storage(inverted, mapping, survey, module_ids, measured_end)
    return dict(format=PRELOAD_FORMAT, alignment=alignment, host_unit=host_id, host_address=host['address'],
                host_flash_offset=host['flash_offset'], host_flash_size=host['flash_size'],
                flash_capacity=capacity, descriptor_dat=by_id[host_id]['dat'],
                routine=dict(address=address, capacity=reserved, flash_offset=stub_flash),
                storage=storage,
                loader=dict(lookup=survey['lookup'], lookup_call=lookup_call, reader=reader, aperture=aperture,
                            hook=hook, hook_word=hook_word, continuation=continuation),
                application_lookups=application_ids)


def assemble_preload():
    """The preload routine's position-independent code, assembled from its source."""
    import subprocess
    import tempfile
    from decomp.tools.build_toolchain import resolve
    tools = resolve(PRELOAD_TOOLCHAIN, ROOT, None)
    if not tools.cc.is_file() or not tools.objcopy.is_file():
        raise ValueError(f'Preload routine needs the {PRELOAD_TOOLCHAIN} toolchain ({tools.setup})')
    with tempfile.TemporaryDirectory() as directory:
        elf, binary = Path(directory) / 'preload.o', Path(directory) / 'preload.bin'
        subprocess.run([str(tools.cc), '-c', '-marm', '-mcpu=cortex-a7', str(PRELOAD_SOURCE), '-o', str(elf)],
                       check=True, capture_output=True)
        relocations = subprocess.run([str(tools.objcopy.with_name(tools.objcopy.name.replace('objcopy', 'objdump'))),
                                      '-r', str(elf)], check=True, capture_output=True, text=True).stdout
        if 'R_ARM' in relocations:
            raise ValueError('Preload routine is not position independent')
        subprocess.run([str(tools.objcopy), '-O', 'binary', '-j', '.text', str(elf), str(binary)],
                       check=True, capture_output=True)
        code = binary.read_bytes()
    if not code or len(code) % 4:
        raise ValueError('Preload routine did not assemble to whole words')
    return code


def merge_ranges(ranges):
    """Sorted, disjoint ranges covering the same addresses."""
    merged = []
    for low, high in sorted(ranges):
        if low >= high:
            continue
        if merged and low <= merged[-1][1]:
            merged[-1] = (merged[-1][0], max(merged[-1][1], high))
        else:
            merged.append((low, high))
    return merged


def subtract_range(ranges, low, high):
    """`ranges` without [low, high)."""
    rows = []
    for start, end in ranges:
        if not ranges_overlap(start, end, low, high):
            rows.append((start, end))
            continue
        rows += [(start, low)] if start < low else []
        rows += [(high, end)] if high < end else []
    return rows


def preload_image(code, policy, zero, pieces):
    """The routine followed by its configuration words (see `xp4_preload.S`)."""
    loader = policy['loader']
    values = [loader['reader'], loader['continuation'], len(zero)]
    values += [value for row in zero for value in row]
    values += [len(pieces)]
    values += [value for address, size, flash in pieces for value in (address, loader['aperture'] + flash, size)]
    if any(value & 3 for row in list(zero) + list(pieces) for value in row):
        raise ValueError('Preload range or piece is not word aligned')
    image = code + struct.pack(f'<{len(values)}I', *values)
    if len(image) > policy['routine']['capacity']:
        raise ValueError(f'Preload routine and its {len(zero)} ranges and {len(pieces)} pieces need '
                         f'{len(image):#x} bytes; {policy["routine"]["capacity"]:#x} are reserved')
    return image


def check_zero(plan, reservations, policy, zero, allowed):
    """Each range the routine zeroes lies in RAM the mods or the grown copy own, and in nobody else's."""
    host = policy['host_address']
    owners = [(region['name'], region['address'],
               region['address'] + max(region['source']['decoded_size'], region['source']['size']))
              for region in plan['regions']]
    owners += [(row['name'] + ' BSS', row['address'], row['address'] + row['size']) for row in plan['bss']
               if not host <= row['address'] < host + policy['flash_capacity']]
    owners += [(row['name'], row['address'], row['address'] + row['size']) for row in reservations]
    routine = policy['routine']
    owners.append(('the preload routine', routine['address'], routine['address'] + routine['capacity']))
    for low, high in zero:
        if low & 3 or high & 3:
            raise ValueError(f'Zero range {low:#x}..{high:#x} is not word aligned')
        for name, start, end in owners:
            if ranges_overlap(low, high, start, end):
                raise ValueError(f'Zero range {low:#x}..{high:#x} would clear {name}')
        if not any(start <= low and high <= end for start, end in allowed):
            raise ValueError(f'Zero range {low:#x}..{high:#x} is outside the mod regions and the grown copy')


def pack_preload(inverted, result, mapping, plan, policy, composed, regions, zero, allowed, code, reservations=()):
    """Store the regions, the routine and the loader call in `result`. Returns the receipt's extension.

    `zero` holds the RAM ranges the routine clears before it reads the regions
    and `allowed` the RAM they may lie in (the target's regions and leases);
    `code` is the assembled routine.
    """
    from tools.sd_boot import image as sd_image
    bias = mapping['flash_dat_bias']
    host, stock_size = policy['host_address'], policy['host_flash_size']
    alignment, capacity, flash = policy['alignment'], policy['flash_capacity'], policy['host_flash_offset']
    descriptor, loader, routine = policy['descriptor_dat'], policy['loader'], policy['routine']
    if (word(inverted, descriptor + 4 * ID) & 0xff != policy['host_unit']
            or word(inverted, descriptor + 4 * ADDRESS) != host
            or word(inverted, descriptor + 4 * FLASH_OFFSET) != flash
            or word(inverted, descriptor + 4 * FLASH_SIZE) != stock_size):
        raise ValueError('Host descriptor differs from the packaging policy')
    hook_dat = mapping['loader_dat'] + loader['hook']
    if (word(inverted, hook_dat) != loader['hook_word']
            or routine['flash_offset'] != flash + routine['address'] - host
            or not host + stock_size <= routine['address'] <= host + capacity - routine['capacity']):
        raise ValueError('Stock loader call or routine address differs from the packaging policy')
    for row in policy['storage'] + [dict(flash_offset=routine['flash_offset'], bytes=routine['capacity'])]:
        at = bias + row['flash_offset']
        if bytes(result[at:at + row['bytes']]) != bytes([ERASED]) * row['bytes']:
            raise ValueError('Mod storage allocation is occupied')
    # Whole regions in address order, each split where a storage extent ends.
    # Each extent as [next free offset, end], the offset kept block aligned.
    align = lambda value: (value + PIECE_ALIGNMENT - 1) // PIECE_ALIGNMENT * PIECE_ALIGNMENT
    extents = [[align(row['flash_offset']), (row['flash_offset'] + row['bytes']) // PIECE_ALIGNMENT * PIECE_ALIGNMENT]
               for row in policy['storage']]
    capacity_bytes = sum(max(0, end - start) for start, end in extents)
    pieces, placed = [], []
    for address, length in sorted(regions):
        if address % PIECE_ALIGNMENT or any(ranges_overlap(address, address + length, other, other + size)
                                            for other, size in placed):
            raise ValueError(f'Mod region {address:#x} is not block aligned or overlaps another')
        placed.append((address, length))
        # Trailing zeros are not stored: the routine clears the whole region before it reads.
        data = bytes(composed[address:address + length]).rstrip(b'\0')
        data = data.ljust(align(len(data)), b'\0')
        done = 0
        while done < len(data):
            extent = next((row for row in extents if row[0] < row[1]), None)
            if extent is None:
                needed = sum(align(len(bytes(composed[at:at + size]).rstrip(b'\0'))) for at, size in regions)
                raise ValueError(f'Mod regions need {needed:#x} bytes of flash; the erased flash the '
                                 f'policy may use holds {capacity_bytes:#x}')
            # A region that runs past an extent splits on a block, so its next piece starts on one too.
            size = min(len(data) - done, extent[1] - extent[0])
            result[bias + extent[0]:bias + extent[0] + size] = data[done:done + size]
            pieces.append((address + done, size, extent[0]))
            extent[0], done = align(extent[0] + size), done + size
    # The loader copies the grown host tail to RAM: the routine, and stored bytes as stray data.
    grown = (routine['address'] + routine['capacity'] - host + alignment - 1) // alignment * alignment
    if grown > capacity:
        raise ValueError('Preload routine lies beyond the erased flash after the host unit')
    tail = (host + stock_size, host + grown)
    zero = subtract_range(merge_ranges(list(zero) + [tail]), routine['address'],
                          routine['address'] + routine['capacity'])
    allowed = merge_ranges(list(allowed) + [tail])
    check_zero(plan, reservations, policy, zero, allowed)
    for address, length in placed:
        # A piece is padded to whole blocks, so the routine may write zeros up to a block past the region.
        if not any(low <= address and address + align(length) <= high for low, high in zero):
            raise ValueError(f'Mod region {address:#x} is not in RAM the routine clears first')
    image = preload_image(code, policy, zero, pieces)
    # Stock units are zero padded to their flash size; so is the grown one, where it stores nothing.
    unused = [(flash + stock_size, flash + grown)]
    for start, end in ([(at, at + size) for _, size, at in pieces]
                       + [(routine['flash_offset'], routine['flash_offset'] + len(image))]):
        unused = subtract_range(unused, start, end)
    for start, end in unused:
        result[bias + start:bias + end] = bytes(end - start)
    at = bias + routine['flash_offset']
    result[at:at + len(image)] = image
    struct.pack_into('<I', result, descriptor + 4 * FLASH_SIZE, grown)
    branch = 0xeb000000 | ((routine['address'] - loader['hook'] - 8) >> 2) & 0xffffff
    struct.pack_into('<I', result, hook_dat, branch)
    regions_out = []
    for address, length in placed:
        regions_out.append(dict(address=address, bytes=length,
                                sha256=sd_image.sha(composed[address:address + length]),
                                pieces=[dict(address=ram, bytes=size, flash_offset=offset)
                                        for ram, size, offset in pieces if address <= ram < address + length]))
    return dict(host_unit=policy['host_unit'], descriptor_dat=descriptor, old_flash_size=stock_size,
                flash_size=grown, ram_end=host + grown, regions=regions_out,
                routine=dict(address=routine['address'], flash_offset=routine['flash_offset'], bytes=len(image),
                             code_bytes=len(code), sha256=sd_image.sha(image),
                             source_sha256=sd_image.sha(PRELOAD_SOURCE.read_bytes())),
                loader_call=dict(address=loader['hook'], flash_offset=hook_dat - bias, old=loader['hook_word'],
                                 new=branch, continuation=loader['continuation']),
                zero=[dict(address=low, end=high) for low, high in zero],
                storage=[dict(row, used=sum(size for _, size, at in pieces
                                            if row['flash_offset'] <= at < row['flash_offset'] + row['bytes']))
                         for row in policy['storage']])


def pack(inverted, mapping, plan, policy, base, composed, regions, preload=None):
    """Apply a composed mod image to the inverted update. Returns (inverted update, receipt parts).

    `base` and `composed` are RAM images of `plan` without and with the mods;
    `regions` the initialized mod regions as (address, size). The preload
    policy also takes `preload`: `zero` and `allowed` ranges, the assembled
    `code` and the firmware's `reservations` (see `pack_preload`).
    """
    from fujimod import firmware
    from tools.sd_boot import image as sd_image
    bias = mapping['flash_dat_bias']
    result = bytearray(inverted)
    changes = []
    for region in plan['regions']:
        source = region['source']
        address, offset = region['address'], source['dat_offset']
        original = base[address:address + source['decoded_size']]
        desired = composed[address:address + source['decoded_size']]
        if desired == original:
            continue
        capacity = source['size']
        if source['compression'] == 'method4':
            payload = firmware.recompress(inverted[offset:offset + capacity], desired)
            if len(payload) > capacity:
                raise ValueError(f'Updated stream {region["name"]} exceeds its flash allocation')
        else:
            payload = desired
        result[offset:offset + len(payload)] = payload
        actual = (firmware.decompress(bytes(result[offset:offset + capacity]))[0]
                  if source['compression'] == 'method4' else bytes(result[offset:offset + len(payload)]))
        if actual != desired:
            raise ValueError('Updated unit does not decode to the compiled bytes')
        changes.append(dict(name=region['name'], address=address, dat_offset=offset,
                            bytes=len(payload), sha256=sd_image.sha(desired)))
    extension = None
    if regions and policy.get('format') == PRELOAD_FORMAT:
        extension = pack_preload(inverted, result, mapping, plan, policy, composed, regions, **preload)
    elif regions:
        if policy.get('format') != FORMAT:
            raise ValueError('No checked XP4 flash-update packaging policy')
        host, stock_size = policy['host_address'], policy['host_flash_size']
        alignment, capacity = policy['alignment'], policy['flash_capacity']
        flash = policy['host_flash_offset']
        descriptor = policy['descriptor_dat']
        if (word(inverted, descriptor + 4 * ID) & 0xff != policy['host_unit']
                or word(inverted, descriptor + 4 * ADDRESS) != host
                or word(inverted, descriptor + 4 * FLASH_OFFSET) != flash
                or word(inverted, descriptor + 4 * FLASH_SIZE) != stock_size):
            raise ValueError('Host descriptor differs from the packaging policy')
        bss = (word(inverted, descriptor + 4 * BSS), word(inverted, descriptor + 4 * BSS)
               + word(inverted, descriptor + 4 * BSS_SIZE))
        end = max(address + size for address, size in regions)
        size = (end - host + alignment - 1) // alignment * alignment
        if size > capacity:
            raise ValueError('Mod regions exceed the erased flash after the host unit')
        tail = slice(bias + flash + stock_size, bias + flash + size)
        if bytes(result[tail]) != bytes([ERASED]) * (size - stock_size):
            raise ValueError('Mod storage allocation is occupied')
        # Stock units are zero padded to their flash size; so is the grown one.
        result[tail] = bytes(size - stock_size)
        placements = []
        for address, length in sorted(regions):
            if (address < host + stock_size or ranges_overlap(address, address + length, *bss)
                    or any(address < other + other_length and other < address + length
                           for other, other_length, _ in placements)):
                raise ValueError(f'Mod region {address:#x} is outside the grown host copy')
            data = composed[address:address + length]
            at = bias + flash + address - host
            result[at:at + length] = data
            placements.append((address, length, at - bias))
        struct.pack_into('<I', result, descriptor + 4 * FLASH_SIZE, size)
        extension = dict(host_unit=policy['host_unit'], descriptor_dat=descriptor, old_flash_size=stock_size,
                         flash_size=size, ram_end=host + size,
                         regions=[dict(address=address, bytes=length, flash_offset=at,
                                       sha256=sd_image.sha(composed[address:address + length]))
                                  for address, length, at in placements])
    return bytes(result), changes, extension


def seal(inverted):
    """The update with its integrity words recomputed."""
    from fujimod import firmware
    from tools import firmware_registry as registry
    sealed, _ = firmware.reseal_update_sums(registry.invert(inverted))
    return bytes(sealed)


def facts(firmware_id):
    from fujimod import recovery
    from tools.sd_boot import image as sd_image
    entry, document, inverted = sd_image.load_facts(firmware_id)
    if entry['source'].get('outer_type') != OUTER_TYPE:
        raise ValueError(f'{firmware_id} is not a type-6 update')
    values = document['facts']
    mapping = values['load_map']['value']
    if mapping['flash_dat_bias'] != HEADER_BYTES:
        raise ValueError('XP4 flash-update policy requires a type-6 payload')
    if 'xp4_preloaded' not in values:
        raise ValueError(f'{firmware_id}: no located XP4 loader fact')
    # The stock RAM image, without the SD loader's preloaded-RAM edits.
    plan = dict(values['ram_plans']['value']['full'], edits=[])
    base = recovery.transform(inverted, plan)
    # The boot header fact rides with the loader fact: the preload policy reads the loader copy from it.
    preloaded = dict(values['xp4_preloaded']['value'], boot_header=values.get('boot_header', {}).get('value'))
    return entry, inverted, mapping, plan, preloaded, base


def reservations(firmware_id):
    """The firmware's published memory reservations (language font bank), if it has any."""
    from tools import firmware_registry as registry
    entry = registry.load(firmware_id)
    path = (ROOT / 'fujimod/catalog/firmware' / entry['model_slug'].replace('-', '') / entry['version']
            / 'memory-reservations.generated.json')
    return json.loads(path.read_text())['reservations'] if path.is_file() else []


def measured_flash_end(firmware_id):
    """The end of the NOR a camera backup matched the update in (`flash-profile.json`), or None."""
    from tools import firmware_registry as registry, stock_facts
    path = stock_facts.firmware_file(registry.load(firmware_id), 'flash-profile.json')
    if not path.is_file():
        return None
    value = json.loads(path.read_text()).get('update_backed_end')
    return None if value is None else number(value['value'])


def target_of(firmware_id):
    from tools.sd_boot import xp4_mods
    return xp4_mods.load_target(firmware_id)


def spare_ranges(target):
    """The target's spare-memory leases as (start, end)."""
    values = [number(value) for value in target.get('spare_memory_ranges', [])]
    return list(zip(values[::2], values[1::2]))


def locate_policy(firmware_id):
    """The policy that fits this body: the copy-only one, else the preload. Refuses with both reasons."""
    entry, inverted, mapping, plan, preloaded, base = facts(firmware_id)
    target = target_of(firmware_id)
    reserved = reservations(firmware_id)
    try:
        return locate(inverted, mapping, plan, preloaded, base.data, target['card_regions'], reserved)
    except ValueError as error:
        tail = str(error)
    try:
        return locate_preload(inverted, mapping, plan, preloaded, base.data, target['card_regions'], reserved,
                              spare_ranges(target), preloaded['boot_header'], measured_flash_end(firmware_id))
    except ValueError as error:
        raise ValueError(f'{firmware_id}: no XP4 flash-update policy fits. {FORMAT}: {tail}. '
                         f'{PRELOAD_FORMAT}: {error}') from error


def preload_inputs(target, runtime_zero, regions, reserved):
    """What the preload routine clears, and where it may: `pack_preload`'s `zero`, `allowed`, `code`.

    A flash boot starts with whatever DRAM holds. The routine therefore clears
    what an SD card boot delivers as zeros: the whole target region of every
    initialized mod region (the card image is zero around the mod bytes), the
    spare-memory leases, and the runtime-zero ranges. `runtime_zero` holds the
    composer's rows (`address`, `end`), the rows the SD card builder hands
    FFINIT (`xp4_mods.runtime_zero_ranges`), under the same rule: 32-byte
    aligned and inside a target region that declares runtime-zero.
    Uninitialized regions stay as they are.
    """
    windows = [(number(row['address']), number(row['address']) + number(row['size']), row)
               for row in target['card_regions']]
    zero = [(low, high) for low, high, _ in windows
            if any(low <= address and address + size <= high for address, size in regions)]
    # The target's free windows (the X-S10's module 4 image) are an SD card allowance only: a flash boot loads
    # those sections, the routine leaves them alone, and `build` composes without the windows, so no region
    # reaches into one.
    for window in target.get('free_windows', ()):
        low = number(window['address'])
        zero = subtract_range(zero, low, low + number(window['size']))
    for row in runtime_zero:
        low, high = number(row['address']), number(row['end'])
        if low >= high or low % RUNTIME_ZERO_ALIGNMENT or high % RUNTIME_ZERO_ALIGNMENT:
            raise ValueError(f'Runtime-zero range {low:#x}..{high:#x} is empty or not '
                             f'{RUNTIME_ZERO_ALIGNMENT}-byte aligned')
        if not any(start <= low and high <= end and region.get('initialization') == 'runtime-zero'
                   for start, end, region in windows):
            raise ValueError(f'Runtime-zero range {low:#x}..{high:#x} is outside every runtime-zero card region '
                             f'of {target["firmware"]}')
        zero.append((low, high))
    spare = spare_ranges(target)
    return dict(zero=merge_ranges(zero + spare),
                allowed=merge_ranges([(low, high) for low, high, _ in windows] + spare),
                code=assemble_preload(), reservations=reserved)


def build(firmware_id, directory):
    from tools import firmware_registry as registry
    from tools.sd_boot import image as sd_image, mods
    entry, inverted, mapping, plan, preloaded, base = facts(firmware_id)
    target = target_of(firmware_id)
    if target['firmware_sha256'] != entry['source']['sha256']:
        raise ValueError('Flash-update target differs from the supplied firmware')
    policy = target.get('flash_update')
    if not policy or policy.get('format') not in FORMATS:
        raise ValueError(f'{firmware_id}: no checked flash-update packaging policy: '
                         + target.get('flash_update_refusal', 'none located'))
    stock = registry.source_path(entry).read_bytes()
    validate_container(stock, stock)
    directory = Path(directory)
    manifest_bytes = (directory / 'manifest.json').read_bytes()
    manifest = json.loads(manifest_bytes)
    composed = mods.compose(base, directory, firmware_id, entry['source']['sha256'])
    regions = []
    for region in manifest.get('regions', []):
        address, size = number(region['address']), number(region['size'])
        if region.get('initialization') in ('runtime-zero', 'uninitialized'):
            continue
        if not any(number(row['address']) <= address
                   and address + size <= number(row['address']) + number(row['size'])
                   for row in target['card_regions']):
            raise ValueError(f'Mod region {address:#x} is outside the qualified target regions')
        regions.append((address, size))
    if regions and policy != locate_policy(firmware_id):
        raise ValueError('Target flash-update policy differs from the located one')
    preload = (preload_inputs(target, composed.manifest.get('runtime_zero', []), regions, reservations(firmware_id))
               if regions and policy['format'] == PRELOAD_FORMAT else None)
    result, changes, extension = pack(inverted, mapping, plan, policy, base.data, composed.data, regions, preload)
    for row in (extension or {}).get('regions', []):
        # A writable region holds the mods' data: it reads as built only until they run.
        row['writable'] = any(region.get('writable') and number(region['address']) <= row['address']
                              < number(region['address']) + number(region['size'])
                              for region in target['card_regions'])
    encoded = seal(result) if result != inverted else stock
    rows = validate_container(encoded, stock)
    return encoded, dict(
        schema=1, firmware=firmware_id, format=policy['format'], source_sha256=entry['source']['sha256'],
        mods_manifest_sha256=sd_image.sha(manifest_bytes), bytes=len(encoded), sha256=sd_image.sha(encoded),
        units=changes, extension=extension, words=len(manifest.get('words', [])),
        sums=[dict(name=row['name'], stored=row['stored']) for row in rows],
        qualification='constructed; update and cold boot require emulator qualification')
