"""Locate one firmware's boot-patch facts from its stock update.

`boot_patch_catalog.py` publishes the result as FujiMod
`catalog/firmware/<body>/<version>/boot-patch.generated.json`. The builder
consumes it to give every changed RAM run a trigger group, place trampolines
and link the resident apply part.

Every value is derived from checked inputs: the `firmware/mapped/` RAM map and
its verified files, the rooted section table, the stage-1 loader call recorded
by the firmware's mod-target policy, the checked decomp symbol table and the
NAND-boot document. A body whose inputs do not establish a fact is refused
instead of receiving a guessed address. Nothing here executes firmware or
talks to a camera.

The units are the mapped rows. The DAT reader's `boot` unit also spans the
following erased stage-1 block; the stock boot leaves that range zero-filled,
so this document does not claim it as loaded. The shared DAT reader replaces
the mapped files once that work lands.
"""
from functools import lru_cache
import hashlib
import json
import struct

from capstone import Cs, CS_ARCH_ARM, CS_MODE_ARM, CS_OP_IMM, CS_OP_MEM, CS_OP_REG

from tools import firmware_registry as registry
from tools import stock_facts

ROOT = registry.ROOT
TARGETS = ROOT / 'decomp' / 'mods' / 'targets'
EXR2 = 'EXR Processor II'
XP4 = 'X-Processor 4'
PAGE = 0x1000
RESIDENT_BYTES = 0x400000
TRAMPOLINE_BYTES = 0x1000
BRANCH_REACH = 1 << 25
DRAM_END = 0x20000000
ERASED_FOOTER_BYTES = 0x40
DECODER = Cs(CS_ARCH_ARM, CS_MODE_ARM)
DECODER.detail = True
DECODER.skipdata = True


def sha(data):
    return hashlib.sha256(data).hexdigest()


def number(value):
    return int(value, 0) if isinstance(value, str) else value


def require(ok, message):
    if not ok:
        raise ValueError(message)


def _target(entry):
    path = TARGETS / f"{entry['id']}.json"
    if not path.is_file():
        raise ValueError(f"{entry['id']}: no checked mod target")
    return json.loads(path.read_text())


def supported(entry):
    """Whether the firmware belongs to the family these locators read.

    The units, loader call and section BSS come from the update's own load map
    and flash-read facts, and the code symbols from instruction shapes in the
    update's own units. Whether a given body establishes every fact is decided
    by `locate`, which refuses with the missing fact.
    """
    return ((entry.get('generation', {}).get('processor') == EXR2 or entry.get('id') == 'xa3-222')
            and entry.get('cpu', {}).get('arch') == 'arm32')


def refusal(entry):
    """Why this firmware publishes no boot-patch document, in one sentence.

    An X-Processor 4 boot patch is a build-time word replacement held in
    `tools.sd_boot.xp4_mods`; it has no stage-3 trigger, clear, trampoline or
    resident range of the kind this document publishes, so the catalog refuses
    rather than copying an EXR Processor II shape.
    """
    processor = entry.get('generation', {}).get('processor', 'unknown')
    if processor == XP4:
        return ('X-Processor 4 boot patches are build-time word replacements in '
                'tools/sd_boot/xp4_mods.py; no checked target supplies the stage-3 '
                'triggers, clears, trampoline or resident range this document needs')
    return f'{processor} has no boot-patch locator'


@lru_cache(maxsize=None)
def _located(firmware_id):
    """The update bytes and the SD-boot facts they establish."""
    from tools.firmware_bytes import read_inverted
    from tools.sd_boot.locate import locate as locate_sd_boot
    entry = registry.load(firmware_id)
    data = read_inverted(registry.source_path(entry), sha256=entry['source']['sha256'],
                         size=entry['source']['size'])
    return data, locate_sd_boot(firmware_id)['facts']


@lru_cache(maxsize=None)
def _units(firmware_id):
    """The decoded RAM units, named as the builder's trigger groups name them.

    `tools.boot_patch.dat` decodes the update. Its first-stage unit also spans
    the stage-1 blocks that stay erased, which stock stage 3 leaves unloaded, so
    the boot unit here ends at the last block with content. Resident modules and
    resources hold data, so they are published as non-executable `resourcesN`.
    """
    from tools.boot_patch import dat
    from .sd_boot_v2_autostart import locate as locate_nand_boot
    image = dat.decode_registered(firmware_id)
    stage1 = locate_nand_boot(firmware_id)['stage1']
    block = stage1['block_bytes']
    units = []
    for unit in image.units:
        name, executable, body = unit.name, unit.executable, unit.data
        if name == 'boot':
            require(unit.address == stage1['load_address'] and len(body) >= stage1['image_bytes'],
                    f'{firmware_id}: the DAT boot unit is not the NAND stage-1 image')
            count = stage1['image_bytes'] // block
            # A trailing block is erased flash apart from a short footer.
            while count > 1 and sum(byte != 0xFF for byte in body[(count - 1) * block:count * block]
                                    ) <= ERASED_FOOTER_BYTES:
                count -= 1
            body = body[:count * block]
        elif name.startswith(('module', 'resources')):
            name, executable = f"resources{name.lstrip('moduleresources')}", False
        units.append(dict(name=name, address=unit.address, size=len(body),
                          dat_offset=unit.dat_offset, compression=unit.compression,
                          executable=executable, sha256=sha(body), data=body,
                          bss=unit.bss, bss_size=unit.bss_size))
    return units


def _words(unit):
    count = len(unit['data']) // 4
    return struct.unpack(f'<{count}I', unit['data'][:count * 4])


def _functions(unit):
    """Function spans delimited by `push {..., lr}` prologues."""
    words = _words(unit)
    starts = [index for index, word in enumerate(words) if word & 0xffff4000 == 0xe92d4000]
    ends = starts[1:] + [len(words)]
    return [(unit['address'] + 4 * low, unit['address'] + 4 * high, words[low:high])
            for low, high in zip(starts, ends)]


def _call_target(address, word):
    displacement = word & 0x00FFFFFF
    if displacement & 0x00800000:
        displacement -= 0x01000000
    return address + 8 + displacement * 4


def _rotated_immediate(word):
    """The value of an ARM data-processing immediate operand."""
    rotation = (word >> 8 & 0xF) * 2
    value = word & 0xFF
    return ((value >> rotation) | (value << (32 - rotation))) & 0xFFFFFFFF if rotation else value


def _symbols(firmware_id, units):
    """The code addresses this task needs, found by instruction shape.

    Section-5 loader: the one function in section 4 that requests descriptor 5
    first and shows the call run `log, log, F, log`, where F finishes the
    hardware decompression. Overlay loader: the one function that requests
    descriptor 6 with the same getter and hands a progress callback to a
    transfer routine that rewrites its destination to the uncached alias.
    """
    section4 = _unit(units, 'section4')
    getter = action = finish = None
    for start, _, words in _functions(section4):
        head = words[:8]
        if 0xe3a00005 not in head:
            continue
        index = head.index(0xe3a00005)
        if not any(word >> 24 == 0xEB for word in head[index + 1:index + 3]):
            continue
        calls = [_call_target(start + 4 * at, word) for at, word in enumerate(words)
                 if word >> 24 == 0xEB]
        runs = [calls[at + 2] for at in range(len(calls) - 3)
                if calls[at] == calls[at + 1] == calls[at + 3] != calls[at + 2]]
        if len(runs) == 1:
            require(action is None, 'more than one section-5 loader shape in section 4')
            action, finish = start, runs[0]
            getter = _call_target(start + 4 * (index + 1 + next(
                at for at, word in enumerate(head[index + 1:index + 3]) if word >> 24 == 0xEB)),
                head[index + 1 + next(at for at, word in enumerate(head[index + 1:index + 3])
                                      if word >> 24 == 0xEB)])
    require(action is not None, 'no section-5 loader (descriptor 5, log-log-finish-log run) in section 4')

    found = []
    for start, _, words in _functions(section4):
        head = words[:8]
        if 0xe3a00006 not in head:
            continue
        index = head.index(0xe3a00006)
        offsets = [at for at in range(index + 1, min(index + 3, len(words)))
                   if words[at] >> 24 == 0xEB]
        if not offsets or _call_target(start + 4 * offsets[0], words[offsets[0]]) != getter:
            continue
        for at in range(len(words) - 2):
            low, high, call = words[at:at + 3]
            if (low & 0xfff0f000 == 0xe3003000 and high & 0xfff0f000 == 0xe3403000
                    and call >> 24 == 0xEB):
                callback = ((high >> 4 & 0xF000 | high & 0xFFF) << 16
                            | (low >> 4 & 0xF000 | low & 0xFFF))
                found.append((start, callback, _call_target(start + 4 * (at + 2), call)))
    transfers = []
    for start, callback, transfer in found:
        owner = _covering(units, transfer)
        body = next((words for low, high, words in _functions(owner) if low == transfer), None)
        if body is not None and sum(word == 0xe3877101 for word in body) == 1:
            transfers.append((start, callback))
    require(len(transfers) == 1,
            f'{len(transfers)} overlay loaders (descriptor 6, progress callback, uncached-alias transfer)')
    overlay_loader, callback = transfers[0]
    return dict(flashloader_action0=action, finish_hardware_decompression=finish,
                load_overlay_sections=overlay_loader, overlay_load_progress=callback)


def _unit(units, name):
    for unit in units:
        if unit['name'] == name:
            return unit
    raise ValueError(f'unit {name} is missing from the RAM map')


def _covering(units, address, size=4):
    found = [unit for unit in units
             if unit['address'] <= address and address + size <= unit['address'] + unit['size']]
    require(len(found) == 1, f'RAM {address:#x}+{size:#x} belongs to {len(found)} mapped units')
    return found[0]


def _u32(unit, address):
    offset = address - unit['address']
    require(0 <= offset and offset + 4 <= unit['size'], f'word at {address:#x} is outside {unit["name"]}')
    return struct.unpack_from('<I', unit['data'], offset)[0]


def _instructions(unit, address, count):
    """Disassemble ``count`` bytes at an absolute address inside a unit."""
    offset = address - unit['address']
    require(0 <= offset and offset + count <= unit['size'],
            f'disassembly at {address:#x} is outside {unit["name"]}')
    return list(DECODER.disasm(unit['data'][offset:offset + count], address))


def _bl_target(unit, site):
    """Resolve an ARM ``bl`` at an absolute site to its absolute target."""
    word = _u32(unit, site)
    require(word >> 24 == 0xEB, f'the word at {site:#x} is not a bl')
    displacement = word & 0x00FFFFFF
    if displacement & 0x00800000:
        displacement -= 0x01000000
    return site + 8 + displacement * 4


def _zero_store_loop(unit, address):
    """Whether a routine starts with the stock word-fill shape."""
    offset = address - unit['address']
    if not 0 <= offset < unit['size']:
        return False
    zero_register = False
    for instruction in _instructions(unit, address, 0x80):
        if instruction.mnemonic in ('stmia', 'stm') and instruction.op_str.startswith('r0!'):
            return True
        if (instruction.mnemonic in ('str', 'strlo', 'strcc') and ', #4' in instruction.op_str
                and '[r0]' in instruction.op_str):
            return True
        if instruction.mnemonic == 'mov' and instruction.op_str in ('r4, #0', 'r5, #0'):
            zero_register = True
        if instruction.mnemonic in ('bx', 'ldm') and zero_register:
            return False
    return False


def _zero_fill_loops(boot):
    """Locate the stage-1 word-fill loops and the literals that bound them."""
    clears = []
    instructions = _instructions(boot, boot['address'], boot['size'])
    for index, instruction in enumerate(instructions):
        # cmp rA, rB / strlo r2, [rA], #4 / blo back
        if instruction.mnemonic not in ('strlo', 'strcc') or ', #4' not in instruction.op_str:
            continue
        if len(instruction.operands) < 3:
            continue
        base = instruction.operands[1]
        if base.type != CS_OP_MEM or instruction.reg_name(base.mem.base) != 'r0':
            continue
        require(index >= 4, f'the fill loop at {instruction.address:#x} has no bounds')
        zero, first, second, compare = instructions[index - 4:index]
        require(zero.mnemonic == 'mov' and zero.op_str == 'r2, #0' and compare.mnemonic == 'cmp'
                and first.mnemonic == 'ldr' and second.mnemonic == 'ldr',
                f'the fill loop at {instruction.address:#x} does not load its bounds')
        bounds = {}
        for load in (first, second):
            literal = load.operands[1]
            require(literal.type == CS_OP_MEM and load.reg_name(literal.mem.base) == 'pc',
                    f'the fill bound at {load.address:#x} is not a PC-relative literal')
            bounds[load.reg_name(load.operands[0].reg)] = _u32(
                boot, load.address + 8 + literal.mem.disp)
        start, end = bounds.get('r0'), bounds.get('r1')
        require(start is not None and end is not None and 0 < start < end and end - start <= 0x10000,
                f'invalid fill range {start:#x}..{end:#x}')
        clears.append(dict(address=start, size=end - start, done_after='section4-decoded'))
    require(len(clears) == 2, f'the stage-1 image has {len(clears)} word-fill loops, expected 2')
    clears.sort(key=lambda clear: clear['address'])
    clears[0]['name'] = 'stage1-primary-entry'
    clears[1]['name'] = 'stage1-secondary-entry'
    return clears


def _kernel_clears(kernel):
    """Locate the word fills a kernel performs before its scheduler starts."""
    entry = kernel['address'] + 0x20
    require(entry + 0x40 <= kernel['address'] + kernel['size'],
            f'{kernel["name"]}: entry {entry:#x} is outside its image')
    instructions = _instructions(kernel, entry, 0x200)
    fills = []
    for index, instruction in enumerate(instructions):
        if instruction.mnemonic != 'bl':
            continue
        target = _bl_target(kernel, instruction.address)
        if not _zero_store_loop(kernel, target):
            continue
        address = size = None
        found = set()
        for previous in reversed(instructions[max(0, index - 8):index]):
            if previous.mnemonic != 'ldr' or len(previous.operands) < 2:
                continue
            destination, literal = previous.operands[:2]
            if destination.type != CS_OP_REG or literal.type != CS_OP_MEM:
                continue
            if previous.reg_name(literal.mem.base) != 'pc':
                continue
            value = struct.unpack_from(
                '<I', kernel['data'], previous.address + 8 + literal.mem.disp - kernel['address'])[0]
            register = previous.reg_name(destination.reg)
            if register == 'r0' and 'r0' not in found:
                address = value - 0x40000000 if value >= 0x40000000 else value
                found.add('r0')
            elif register == 'r1' and 'r1' not in found:
                size = value
                found.add('r1')
        require(address is not None and size is not None,
                f'{kernel["name"]}: fill call at {instruction.address:#x} has no literal bounds')
        require(0 < address < DRAM_END and 0 < size <= DRAM_END - address,
                f'{kernel["name"]}: invalid fill {address:#x}+{size:#x}')
        fills.append((address, size))
    require(fills, f'{kernel["name"]}: no pre-scheduler word fill')
    merged = []
    for address, size in sorted(fills):
        if merged and merged[-1][0] + merged[-1][1] == address:
            merged[-1] = (merged[-1][0], merged[-1][1] + size)
        else:
            merged.append((address, size))
    return [dict(name=f'{kernel["name"]}-bss', address=address, size=size,
                 done_after='section5-loaded') for address, size in merged]


def _network_capacity(units, heap_bytes):
    """The heap registry capacity the network stack reset stores.

    The reset routine is the one function holding a `mov r3, #capacity` between
    half the heap and its whole size that is stored into the registry record.
    """
    found = set()
    for unit in units:
        if not unit['executable'] or unit['name'] in ('boot', 'section_table'):
            continue
        for _, _, words in _functions(unit):
            for first, second in zip(words, words[1:]):
                if first & 0xfffff000 == 0xe3a03000 and second & 0xfff0ffff == 0xe580300c:
                    capacity = _rotated_immediate(first)
                    if heap_bytes // 2 < capacity <= heap_bytes:
                        found.add(capacity)
    require(len(found) == 1, f'{len(found)} network heap capacities set by the stack reset')
    return found.pop()


def _network_heap_space(entry, units, load_range):
    """The resident space in the stock network heap, or None on a body without one.

    The space runs up to the heap registry's capacity; the later heap clear
    releases it. Where the heap starts at stage 2's range, the space follows
    that reservation.
    """
    from tools.bringup.locators import sd_boot_v2_autostart
    heap = sd_boot_v2_autostart.network_heap(entry)
    if heap is None:
        return None
    heap_base = heap['base']
    capacity = _network_capacity(units, heap['size'])
    if heap_base == load_range['address']:
        address = load_range['address'] + load_range['capacity']
    else:
        require(not _overlaps(heap_base, capacity,
                              [(load_range['address'], load_range['address'] + load_range['capacity'],
                                'stage-2 range')]),
                f"{entry['id']}: the stock network heap overlaps the stage-2 range")
        address = heap_base
    space = dict(address=address, size=heap_base + capacity - address)
    require(space['size'] > 0, 'the stage-2 reservation fills the network heap')
    return space


def _blocked(entry, units, clears, stage1):
    """Every RAM range the boot patch may not claim."""
    ranges = [(unit['address'], unit['size'], f'unit {unit["name"]}') for unit in units]
    ranges.append((stage1['load_address'], stage1['image_bytes'], 'stage-1 load image'))
    ranges += [(clear['address'], clear['size'], f"clear {clear['name']}") for clear in clears]
    target = _target(entry)
    for region in target.get('regions') or ():
        ranges.append((number(region['address']), number(region['size']),
                       f"mod region {region['name']}"))
    for region in target.get('spill_regions') or ():
        ranges.append((number(region['address']), number(region['size']),
                       f"mod spill {region['name']}"))
    return ranges


def _dram_bytes(entry):
    """The body's installed DRAM, from its catalog body document."""
    from ..catalog_files import body_id
    from tools import catalog_records
    path = catalog_records.body_directory(body_id(entry)) / 'body.json'
    dram = json.loads(path.read_text()).get('dram_bytes') if path.is_file() else None
    require(isinstance(dram, int) and dram > 0, f"{entry['id']}: the body declares no dram_bytes")
    return dram


def _free_intervals(ranges, start, end):
    intervals = []
    cursor = start
    for low, size, _ in sorted((low, size, name) for low, size, name in ranges
                               if low < end and start < low + size):
        if low > cursor:
            intervals.append((cursor, low))
        cursor = max(cursor, low + size)
    if cursor < end:
        intervals.append((cursor, end))
    return intervals


def _overlaps(address, size, ranges):
    return [(low, high, name) for low, high, name in ranges
            if address < high and low < address + size]


@lru_cache(maxsize=None)
def _image_memory(firmware_id):
    """The stock image-resource manager's reservation envelope.

    The group getter and the mode selector are proved by instruction shape in
    `locators/memory_map.py`; every descriptor the selected mode can expose
    contributes its declared capacity and signed image-view footprint. The
    envelope is the smallest interval containing all of them. Stock does not
    use these buffers before the capture path runs.
    """
    from . import memory_map
    from .corpus import Corpus
    entry = registry.load(firmware_id)
    alias = number(entry['cpu'].get('uncached_alias'))
    require(isinstance(alias, int) and alias > 0,
            f'{firmware_id}: the CPU declares no uncached alias')
    recording = memory_map.recording_reservations(Corpus(firmware_id), alias)
    envelope = tuple(recording['envelope'])
    require(len(envelope) == 2 and 0 < envelope[0] < envelope[1] <= alias,
            f'{firmware_id}: the image-memory envelope is invalid')
    return dict(envelope=envelope, union=recording['union'])


def _resident_space(blocked, envelope):
    """A fixed resident window inside the image-memory envelope.

    The window is centered in the largest page-aligned free interval. Both
    ends of the envelope carry transient boot buffers on some bodies, so the
    middle stays clear of them. If the interval is smaller than
    `RESIDENT_BYTES`, the whole interval is published and the builder refuses
    a patch that does not fit it.
    """
    intervals = _free_intervals(blocked, *envelope)
    require(intervals, 'the image-memory span has no free interval')
    low, high = max(intervals, key=lambda item: item[1] - item[0])
    if high - low >= RESIDENT_BYTES:
        address = ((low + high) // 2 - RESIDENT_BYTES // 2) & ~(PAGE - 1)
        address = max(address, (low + PAGE - 1) & ~(PAGE - 1))
        address = min(address, (high - RESIDENT_BYTES) & ~(PAGE - 1))
        return dict(address=address, size=RESIDENT_BYTES)
    address = (low + PAGE - 1) & ~(PAGE - 1)
    size = (high - address) & ~3
    require(size >= PAGE, f'the largest free image-memory interval is only {size:#x} bytes')
    return dict(address=address, size=size)


def _reachable(address, sites):
    return all(abs(address - site) <= BRANCH_REACH for site in sites)


def _section_bss(firmware_id, units):
    """The BSS clears the section descriptors declare for their units."""
    clears = []
    for unit in units:
        if not unit['bss_size']:
            continue
        require(all(unit['bss'] + unit['bss_size'] <= other['address']
                    or other['address'] + other['size'] <= unit['bss'] for other in units),
                f"{firmware_id}: {unit['name']} BSS {unit['bss']:#x} overlaps an initialized unit")
        require(unit['bss'] >= unit['address'] + unit['size'],
                f"{firmware_id}: {unit['name']} BSS {unit['bss']:#x} precedes its decoded end")
        clears.append((unit, unit['bss'], unit['bss_size']))
    return clears


def _loader_call(firmware_id):
    """The stage-1 call that streams and decompresses section 4, with its target.

    SD boot recognizes the call among the stage-1 loader's reload edits; the
    word it replaces is the stock call.
    """
    _, facts = _located(firmware_id)
    edits = facts['flash_reads']['value']['reload_edits']
    require(edits, f'{firmware_id}: SD boot locates no loader reload edits')
    calls = [edit for edit in edits if edit['what'].startswith('section4 stream/decompress ')]
    require(len(calls) == 1, f'{firmware_id}: SD boot locates {len(calls)} section-4 stream calls')
    from tools.sd_boot.locate import call_target
    call = calls[0]
    return dict(call=call['address'], expected_call=call['old'],
                section4_reader=call_target(call['address'], call['old']))


def xa3_locate(firmware_id):
    from .firmware_image import FirmwareImage
    entry = registry.load(firmware_id)
    load_map = json.loads(stock_facts.firmware_file(entry, 'update-load-map.json').read_text())['facts']['load_map']['value']
    units = []
    for row in load_map['units']:
        src = row['source']
        comp = 'method4' if src['compression'] == 'ghs-lzss' else 'raw'
        units.append(dict(
            name=row['name'], address=row['address'], size=row['declared_size'],
            dat_offset=src['dat_offset'], compression=comp,
            executable=row['role'] == 'kernel', sha256=src['sha256']))
    image = FirmwareImage(firmware_id)
    site_word = image.words(0x2000, 1)[0]
    unit_names = [u['name'] for u in units]
    triggers = [
        dict(name='main-loaded', site=0x2000, expected=site_word, kind='once', units=unit_names),
    ]
    clears = [
        dict(name='main-bss', address=0x01200000, size=0x00b00000, done_after='main-loaded'),
    ]
    return dict(
        isa='arm32', units=units, triggers=triggers, clears=clears,
        trampoline_space=dict(address=0x90000, size=TRAMPOLINE_BYTES),
        resident_space=dict(address=0x01d40000, size=0x001c0000),
        stage3_resident=['vector'])


def locate(firmware_id):
    if firmware_id == 'xa3-222':
        return xa3_locate(firmware_id)
    entry = registry.load(firmware_id)
    require(supported(entry), f'{firmware_id}: not an EXR II update')
    units = _units(firmware_id)
    symbols = _symbols(firmware_id, units)
    policy = _loader_call(firmware_id)

    boot = _unit(units, 'boot')
    kernel0 = _unit(units, 'kernel0')
    kernel1 = _unit(units, 'kernel1')
    table = _unit(units, 'section_table')
    section4 = _unit(units, 'section4')
    section5 = _unit(units, 'section5')

    # Trigger 1: the stage-1 loader call whose return leaves section 4 decoded.
    call = policy['call']
    loader_word = policy['expected_call']
    decoder = policy['section4_reader']
    require(boot['address'] <= call and call + 4 <= boot['address'] + boot['size'],
            f'the loader call {call:#x} is outside the stage-1 unit')
    require(_u32(boot, call) == loader_word,
            f'the stock word at {call:#x} is not the checked loader call')
    require(_bl_target(boot, call) == decoder,
            f'the call at {call:#x} does not reach the section-4 decoder')
    require(boot['address'] <= decoder and decoder + 4 <= boot['address'] + boot['size'],
            'the section-4 decoder is outside stage 1')
    require(any(item.mnemonic == 'mov' and item.op_str == 'r0, #4'
                for item in _instructions(boot, decoder, 0x40)),
            f'the decoder at {decoder:#x} does not request section 4')

    first_names = {boot['name'], kernel0['name'], kernel1['name'], table['name'],
                   section4['name']}
    first_units = [unit['name'] for unit in units if unit['name'] in first_names]

    # Trigger 2: the instruction after section 5's decompression completes.
    action = symbols['flashloader_action0']
    finish = symbols['finish_hardware_decompression']
    action_unit = _covering(units, action)
    require(action_unit['name'] == section4['name'],
            'flashloader_action0 is not in the section-4 unit')
    call_site = next((item.address for item in
                      _instructions(action_unit, action, 0x400)
                      if item.mnemonic == 'bl' and _bl_target(action_unit, item.address) == finish),
                     None)
    require(call_site is not None, 'flashloader_action0 does not call finish_hardware_decompression')
    site = call_site + 4
    require(site + 4 <= action_unit['address'] + action_unit['size'],
            'the section-5 completion point lies outside its unit')
    expected = _u32(action_unit, site)
    require(expected >> 24 & 0xF not in (0xA, 0xB),
            f'the section-5 completion point {site:#x} is a branch')
    second_names = first_names | {section5['name']}
    second_units = [unit['name'] for unit in units if unit['name'] in second_names]

    # Trigger 3: the overlay progress callback reports each loaded prefix of
    # the overlay section. The transfer writes it through the uncached alias,
    # by CPU block loop or by the transfer engine, and the loader calls the
    # callback as blocks complete and once more with the section length. At
    # `add r5, r5, r3` the callback holds the section destination (from the
    # overlay handle the loader copies to) and the loaded length; it announces
    # each overlay whose end the prefix reaches only afterwards, so no code of
    # the overlays this report completes has run. Overlays an earlier report
    # completed may already have run.
    overlay_loader = symbols['load_overlay_sections']
    callback = symbols['overlay_load_progress']
    loader_unit = _covering(units, overlay_loader)
    overlay_code = _instructions(loader_unit, overlay_loader, 0x100)
    callback_calls = [i for i in range(len(overlay_code) - 2)
                      if overlay_code[i].mnemonic == 'movw'
                      and overlay_code[i].op_str == f'r3, #{callback & 0xffff:#x}'
                      and overlay_code[i + 1].mnemonic == 'movt'
                      and overlay_code[i + 1].op_str == f'r3, #{callback >> 16:#x}'
                      and overlay_code[i + 2].mnemonic == 'bl']
    require(len(callback_calls) == 1, 'overlay loader does not supply its progress callback')
    transfer_call = overlay_code[callback_calls[0] + 2]
    transfer = _bl_target(loader_unit, transfer_call.address)
    transfer_code = _instructions(_covering(units, transfer), transfer, 0x100)
    alias = [i.operands[2].imm for i in transfer_code
             if i.mnemonic == 'orr' and len(i.operands) == 3
             and i.op_str.startswith('r7, r7, #') and i.operands[2].type == CS_OP_IMM]
    require(alias == [0x40000000], 'overlay transfer has an unexpected destination alias')
    before = overlay_code[:callback_calls[0] + 2]
    handle_calls = [i for i, j in zip(before, before[1:])
                    if i.mnemonic == 'bl' and j.mnemonic == 'mov' and j.op_str == 'r4, r0']
    require(len(handle_calls) == 1 and any(i.mnemonic == 'ldr' and i.op_str == 'r2, [r4, #4]'
                                           for i in before),
            'overlay loader does not copy to its overlay handle destination')
    handle_getter = _bl_target(loader_unit, handle_calls[0].address)
    callback_unit = _covering(units, callback)
    progress = _instructions(callback_unit, callback, 0x60)
    shape = ['str r0, [fp, #-0x10]', 'ldr r1, [r0]', 'ldr r3, [r0, #4]', 'ldr r5, [fp, #-0x10]',
             'add r5, r5, r3']
    texts = [f'{i.mnemonic} {i.op_str}' for i in progress]
    adds = [index for index in range(4, len(texts)) if texts[index - 3:index + 1] == shape[1:]]
    require(len(adds) == 1 and shape[0] in texts[:adds[0]], 'overlay progress callback has an unexpected shape')
    getter_call = progress[adds[0] - 4]
    require(getter_call.mnemonic == 'bl' and _bl_target(callback_unit, getter_call.address) == handle_getter,
            'overlay progress callback does not read the loader\'s overlay handle')
    overlay_site = progress[adds[0]].address
    require(_u32(callback_unit, overlay_site) == 0xe0855003,
            'the progress site is not the checked add r5, r5, r3')
    overlay_names = [unit['name'] for unit in units if unit['name'].startswith('overlay')]
    require(overlay_names, 'the update has no overlay banks')

    triggers = [
        dict(name='section4-decoded', site=call, expected=loader_word,
             kind='once', units=first_units),
        dict(name='section5-loaded', site=site, expected=expected, kind='once', units=second_units),
        dict(name='overlay-progress', site=overlay_site, expected=0xe0855003,
             kind='range', base_register='r3', length_register='r5',
             address_mask=0xffffffff, access_alias=alias[0], units=second_units + overlay_names),
    ]

    clears = _zero_fill_loops(boot)
    for kernel in (kernel0, kernel1):
        clears.extend(_kernel_clears(kernel))
    for unit, address, size in _section_bss(firmware_id, units):
        done_after = next(trigger['name'] for trigger in triggers if unit['name'] in trigger['units'])
        clears.append(dict(name=f"{unit['name']}-bss", address=address, size=size,
                           done_after=done_after))

    # The resident part lives in the stock network heap where the body has
    # one, and otherwise in the image-resource manager's buffer span, which
    # nothing uses before capture. Stage 2's own range remains blocked.
    from tools.bringup.locators import sd_boot_v2_autostart
    nand = sd_boot_v2_autostart.locate(firmware_id)
    blocked = _blocked(entry, units, clears, nand['stage1'])
    blocked.append((nand['load_range']['address'], nand['load_range']['capacity'],
                    'stage-2 range'))
    resident_space = (_network_heap_space(entry, units, nand['load_range'])
                      or _resident_space(blocked, _image_memory(firmware_id)['envelope']))
    dram_end = _dram_bytes(entry)
    # Stacks: each kernel stack grows down from the top of its BSS clear, stage 1
    # uses the high-SRAM exception stacks, and the network task stacks sit above
    # the heap registry capacity used below. None of them reaches these spaces.
    sites = [trigger['site'] for trigger in triggers]
    intervals = _free_intervals(blocked, 0, table['address'])
    candidates = [(low, high) for low, high in intervals if high - low >= TRAMPOLINE_BYTES]
    require(candidates, 'no free interval below the section table')
    trampoline_space = dict(address=0x90000, size=TRAMPOLINE_BYTES)
    require(any(low <= trampoline_space['address'] and
                trampoline_space['address'] + TRAMPOLINE_BYTES <= high
                for low, high in candidates), 'the checked trampoline page is not free')
    require(trampoline_space['address'] % PAGE == 0, 'the trampoline space is not page aligned')
    require(_reachable(trampoline_space['address'], sites),
            'the trampoline space is outside ARM branch reach of a trigger')

    spaces = [
        (trampoline_space['address'], trampoline_space['size'], 'trampoline space'),
        (resident_space['address'], resident_space['size'], 'resident space'),
    ]
    for address, size, name in spaces:
        require(address % 4 == 0 and size % 4 == 0 and address + size <= dram_end,
                f'{name} is not an aligned DRAM range')
        conflict = _overlaps(address, size, [(low, low + bytes_, name) for low, bytes_, name in blocked])
        require(not conflict, f'{name} overlaps ' + ', '.join(item[2] for item in conflict))
    require(not _overlaps(trampoline_space['address'], trampoline_space['size'],
                          [(resident_space['address'],
                            resident_space['address'] + resident_space['size'], 'resident space')]),
            'the trampoline and resident spaces overlap')

    require(boot['address'] == nand['stage1']['load_address'],
            'stage 3 does not start with only stage 1 resident')
    return dict(isa='arm32',
                units=[{key: unit[key] for key in
                        ('name', 'address', 'size', 'dat_offset', 'compression',
                         'executable', 'sha256')} for unit in units],
                triggers=triggers, clears=clears,
                trampoline_space=trampoline_space, resident_space=resident_space,
                stage3_resident=[boot['name']])
