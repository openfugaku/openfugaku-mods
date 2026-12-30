"""Resolve a checked AArch64 processor/body/update graph without constructing CPUs."""
from __future__ import annotations

import hashlib
from pathlib import Path
from tempfile import NamedTemporaryFile

from tools import firmware_registry as registry
from tools.emulator.prepare.firmware_profile import ResolvedProfile
from .profile import (ProfileError, checked_bytes, freeze,
                      number, relative_path)


def _materialize(root, firmware_id, data):
    digest = hashlib.sha256(data).hexdigest()
    path = root / '.tools/firmware' / firmware_id / 'runtime-inputs' / (digest + '.bin')
    path.parent.mkdir(parents=True, exist_ok=True)
    if path.exists():
        if path.read_bytes() != data:
            raise ProfileError(f'Existing runtime input differs from its hash: {path}')
    else:
        with NamedTemporaryFile(dir=path.parent, delete=False) as output:
            output.write(data)
            temporary = Path(output.name)
        temporary.replace(path)
    return dict(path=str(path.relative_to(root)), sha256=digest, size=len(data))


def _preload(root, source, row):
    kinds = [key for key in ('dat_offset', 'file', 'words', 'value') if key in row]
    if len(kinds) != 1:
        raise ProfileError('Handoff preload requires exactly one source')
    kind = kinds[0]
    if kind == 'dat_offset':
        begin, size = number(row[kind]), number(row['length'], positive=True)
        if begin + size > len(source):
            raise ProfileError('Handoff preload exceeds registered update')
        data = source[begin:begin + size].translate(bytes(i ^ 255 for i in range(256)))
    elif kind == 'file':
        data = checked_bytes(root, dict(path=row[kind]))
    elif kind == 'words':
        word_size = number(row.get('word_size', 0))
        words = row[kind]
        if word_size not in (2, 4, 8) or not isinstance(words, list) or not words:
            raise ProfileError('Invalid typed handoff words')
        if any(type(word) is not int or not 0 <= word < 2 ** (word_size * 8) for word in words):
            raise ProfileError('Invalid typed handoff word')
        data = b''.join(word.to_bytes(word_size, 'little') for word in words)
    else:
        size, value = number(row['size'], positive=True), row[kind]
        if size not in (1, 2, 4, 8) or type(value) is not int or not 0 <= value < 2**(size * 8):
            raise ProfileError('Invalid handoff word')
        data = value.to_bytes(size, 'little')
    if not data:
        raise ProfileError('Handoff preload is empty')
    return data


_ENTRY_LEVELS = {
    'el1h': (0b0101, 'EL1 handoff'),
    'el2h': (0b1001, 'EL2 entry'),
    'el3h': (0b1101, 'EL3 entry'),
    'el3t': (0b1100, 'EL3 entry'),
}
_EL3_ONLY_SYSREGS = ('SPSR_EL3', 'SCR_EL3', 'SP_EL3', 'ELR_EL3')
_ENTRY_REGISTER_NAMES = frozenset(f'x{n}' for n in range(31))


def _entry_label(cpu):
    """Validate a core's explicit entry descriptor and return its entry label."""
    entry = cpu.get('entry')
    if entry is None:
        return 'EL1 handoff'
    if 'cpsr' in cpu or 'regs' in cpu:
        raise ProfileError('An entry descriptor must not also declare a legacy handoff')
    for field in ('level', 'pstate', 'regs'):
        if field not in entry:
            raise ProfileError(f'Entry descriptor requires {field}')
    level = entry['level']
    if level not in _ENTRY_LEVELS:
        raise ProfileError(f'Unknown entry exception level {level!r}')
    mode, label = _ENTRY_LEVELS[level]
    if number(entry['pstate'], bits=64) & 0x10:
        raise ProfileError('Entry PSTATE must not select AArch32')
    if number(entry['pstate'], bits=64) & 0xf != mode:
        raise ProfileError(f'Entry level {level} contradicts the declared PSTATE')
    if not isinstance(entry['regs'], dict) or set(entry['regs']) - _ENTRY_REGISTER_NAMES:
        raise ProfileError('Entry registers must name x0..x30')
    if level == 'el3h':
        for name in ('SP_EL3', 'SPSR_EL3'):
            if name not in cpu['sysregs']:
                raise ProfileError(f'EL3 entry must declare {name}')
    elif level == 'el1h':
        if set(cpu['sysregs']) & set(_EL3_ONLY_SYSREGS):
            raise ProfileError('EL1 entry must not declare EL3-only state')
    return label


def resolve(entry, soc, body, raw, refs, root, *, firmware, profile_file=None):
    root = Path(root).resolve()
    raw, refs = dict(raw), dict(refs)
    if (soc.get('runtime_abi') != 'armv8a-shared-v1' or soc.get('id') != body.get('soc_id')
            or soc.get('architecture') != 'aarch64' or soc.get('cpu_model') != 'Cortex-A53'
            or entry['cpu']['arch'] != 'aarch64' or firmware.get('firmware_id') != entry['id']
            or firmware.get('source_sha256') != entry['source']['sha256']
            or firmware.get('soc_id') != soc['id'] or firmware.get('board_id') != body.get('id')):
        raise ProfileError('Incompatible AArch64 processor/body/update')
    cores = soc['cores']
    if (type(cores) is not int or not 1 <= cores <= 4 or len(firmware['cpu']) != cores
            or len(soc['affinities']) != cores or len(set(soc['affinities'])) != cores
            or any(type(a) is not int or not 0 <= a <= 0xffffffff for a in soc['affinities'])):
        raise ProfileError('Unsupported AArch64 processor count/handoff')
    if (soc['board_ticks_per_second'] != 1_000_000_000
            or not 0 < soc['counter_hz'] <= 0xffffffff):
        raise ProfileError('XP5 devices require guest nanoseconds and an explicit counter clock')
    ram = []
    for row in body['ram']:
        base, size = number(row['base']), number(row['size'], positive=True)
        if base & 0x3fff or size & 0x3fff or base + size > 2**32:
            raise ProfileError('Invalid physical RAM geometry')
        ram.append((base, base + size))
    ram.sort()
    if any(a[1] > b[0] for a, b in zip(ram, ram[1:])):
        raise ProfileError('Overlapping physical RAM')
    dram_end = 0
    for begin, end in ram:
        if begin != dram_end:
            break
        dram_end = end
    if not dram_end or number(body['dram_address_space']['limit_bytes'], positive=True) != dram_end:
        raise ProfileError('Invalid DRAM address-space extent')
    def contains(address, size):
        return any(address >= begin and address + size <= end for begin, end in ram)
    # XP5 hardware is represented by typed processor blocks, with body-specific
    # device changes declared as block overrides. Keep those canonical records
    # intact; projecting them back into the retired windows/attachments shape
    # would lose block identity and device-model fields.
    from tools.emulator.prepare.catalog_blocks import blocks
    try:
        device_blocks = blocks(soc, body.get('block_overrides'))
    except (KeyError, TypeError, ValueError) as exc:
        raise ProfileError(f'Invalid processor block selection: {exc}') from exc
    block_ids = set()
    for block in device_blocks:
        if not isinstance(block.id, str) or not block.id or block.id in block_ids:
            raise ProfileError('Processor block IDs must be unique nonempty strings')
        block_ids.add(block.id)
        base = number(block.base, bits=64)
        size = number(block.size, positive=True, bits=64)
        if base + size >= 2**64:
            raise ProfileError('Invalid processor block address range')
    companion = soc['companion']
    if companion['processor'] != cores or companion['model'] != 'Cortex-M4':
        raise ProfileError('Invalid XP5 companion processor binding')
    for mapping in companion['mappings']:
        address, physical, size = (number(mapping[k]) for k in ('address', 'physical', 'size'))
        if not size or (address | physical | size) & 0xfff or address + size > 2**32 or not contains(physical, size):
            raise ProfileError('Companion mapping exceeds explicit physical RAM')
    entry_labels = {}
    for core, cpu in enumerate(firmware['cpu']):
        if (cpu['id'] != core or 'mpidr' in cpu or 'sp' in cpu or not cpu['running']
                or 'release_when' in cpu or not contains(number(cpu['pc']), 4)):
            raise ProfileError('Invalid architectural handoff; private RAM release predicates are not supported')
        if not all(name in cpu['sysregs'] for name in ('SP_EL0', 'SP_EL1')):
            raise ProfileError('Handoff must declare both architectural stack banks')
        entry_labels[hex(cpu['pc'])] = _entry_label(cpu)
    registry.source_path(entry)
    # Unpack before materializing runtime inputs: both live under the mapped
    # directory, and the unpacker refuses a non-empty output.
    manifest = registry.mapped_manifest(entry)
    source = checked_bytes(root, dict(path=entry['source']['path'], size=entry['source']['size']))
    origin, xor = number(firmware['flash_image']['dat_origin']), number(firmware['flash_image']['xor'])
    if not 0 <= xor <= 255 or origin >= len(source):
        raise ProfileError('Invalid registered flash transport')
    flash = source[origin:].translate(bytes(i ^ xor for i in range(256)))
    flash_ref = _materialize(root, entry['id'], flash)
    sections = []
    # The handoff selects resident images explicitly. Other unpacked stages
    # (for example reset SRAM) are analysis inputs, not this entry's preload.
    initial = firmware['initial_image_regions']
    if not initial:
        raise ProfileError('AArch64 handoff requires declared initial image regions')
    for row in manifest['sections']:
        if not any(row['address'] == region['address']
                   and row['size'] <= region['size'] for region in initial):
            continue
        data = checked_bytes(root, dict(path=row['file'], size=row['size']))
        address = number(row['address'])
        if not contains(address, len(data)):
            raise ProfileError('Registered image exceeds physical RAM')
        sections.append(dict(row, runtime_file=_materialize(root, entry['id'], data)))
    for row in firmware['preload']:
        address = number(row['address'])
        data = _preload(root, source, row)
        if not contains(address, len(data)):
            raise ProfileError('Handoff preload exceeds physical RAM')
        ref = _materialize(root, entry['id'], data)
        sections.append(dict(name=f'handoff-{address:08x}', address=address, file=ref['path'],
                             size=ref['size'], sha256=ref['sha256'], runtime_file=ref))
    spans = sorted((s['address'], s['address'] + s['size']) for s in sections)
    if any(a[1] > b[0] for a, b in zip(spans, spans[1:])):
        raise ProfileError('Overlapping AArch64 initial images')
    firmware = dict(firmware, rom=None, entry_labels=entry_labels, flash_backing=flash_ref)
    return ResolvedProfile(entry['id'], profile_file, freeze(soc), freeze(body), freeze(firmware),
                           freeze(dict(manifest, sections=sections)), flash, root,
                           boot_inputs=freeze(refs))
