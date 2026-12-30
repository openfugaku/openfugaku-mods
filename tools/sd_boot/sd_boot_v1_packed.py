"""Packed EXR II ffboot.bin: a shorter card file that expands to the same RAM.

The X70 boot ROM copies the whole ffboot.bin to RAM 0, one sector per command,
before any card code runs, so the card read time follows the file length. The
complete RAM image is mostly zero runs (BSS and gaps). A packed file ends at
length L: bytes below L stay at their final address, and the initialized
sectors beyond L are stored in zero runs below L. The stage compiled from
decomp/mods/lib/sd-boot-v1-image/sd_boot_v1_packed_image.S runs first from the reset literal,
moves them out, zeroes every run the complete image holds as zero and enters
the original continuation. `expand` is the reference model of that stage;
`pack` refuses unless the expansion is byte-identical to the complete image,
outside any `unloaded` ranges the firmware reloads from internal flash itself.
"""
from functools import lru_cache
import hashlib
import io
import shlex
import struct
import sys
import tempfile
from pathlib import Path

from tools import firmware_registry as registry

SOURCE = registry.ROOT/'decomp/mods/lib/sd-boot-v1-image/sd_boot_v1_packed_image.S'
SECTOR = 512
ORIGIN = 0x104000          # zero gap after the SD startup indicator at 0x103000
RESERVE = 0x1000           # stage, header and records
VECTOR = 0x20              # reset literal loaded by `ldr pc, [pc, #0x18]` at 0
MIN_RUN = 8                # sectors; shorter zero runs stay in the file
FILL = 0xa5                # unused unloaded sectors in the file
HEADER = ('packed_scratch', 'packed_size', 'packed_origin', 'packed_continuation',
          'packed_vector', 'packed_vector_value', 'packed_copies', 'packed_zeros')
# Lower bound on the packed stage header at ORIGIN: `expand` unpacks one word
# per HEADER entry there, and checks the exact symbol offsets after `stage()`.
MINIMUM_PACKED_HEADER_SIZE = 4*len(HEADER)


def sha(data):
    return hashlib.sha256(data).hexdigest()


@lru_cache(maxsize=1)
def stage():
    """Assemble the position-independent stage with the pinned decomp toolchain."""
    import subprocess
    from decomp.tools import build_toolchain
    from elftools.elf.elffile import ELFFile
    with tempfile.TemporaryDirectory(prefix='packed-image-') as work:
        try:
            from decomp.tools import build
            if not Path(build.CC).is_file():
                raise FileNotFoundError(build.CC)
            build.in_toolchain([f'{shlex.quote(build.CC)} -marm -march=armv7-a -c '
                                f'{shlex.quote(str(SOURCE))} -o packed.o'], cwd=work)
        except (Exception, SystemExit):
            tc = build_toolchain.resolve('arm-embedded-7.3.1-armv7a', registry.ROOT, registry.ROOT / '.tools')
            subprocess.run([str(tc.cc), '-marm', '-march=armv7-a', '-c', str(SOURCE), '-o', 'packed.o'],
                           cwd=work, check=True)
        elf = ELFFile(io.BytesIO((Path(work)/'packed.o').read_bytes()))
        if any(s.name.startswith('.rel') for s in elf.iter_sections()):
            raise ValueError('Packed-image stage must be position independent')
        text = elf.get_section_by_name('.text').data()
        symbols = {s.name: s['st_value'] for s in elf.get_section_by_name('.symtab').iter_symbols()
                   if s.name in (*HEADER, 'packed_entry', 'packed_records')}
    if symbols.get('packed_entry') != 0 or symbols['packed_records'] != len(text) or len(text) % 32:
        raise ValueError('Unexpected packed-image stage layout')
    return text, symbols


def _runs(flags, value, low, high, minimum):
    """Runs of sectors whose flag is `value` (or in the tuple `value`)."""
    accepted = value if isinstance(value, tuple) else (value,)
    runs, at = [], low
    while at < high:
        if flags[at] in accepted:
            end = at
            while end < high and flags[end] in accepted:
                end += 1
            if end-at >= minimum:
                runs.append((at, end))
            at = end
        else:
            at += 1
    return runs


def _plan(flags, length, reserved):
    """Holes below `length`, tail zero runs and data runs beyond it (sector units).

    A flag is True (initialized), False (zero) or None (reloaded by the
    firmware; any contents)."""
    holes = [(a, b) for start, end in _runs(flags, (False, None), 0, length, MIN_RUN)
             for a, b in ((start, min(end, reserved[0])), (max(start, reserved[1]), end))
             if b-a >= MIN_RUN]
    zeros = _runs(flags, False, length, len(flags), MIN_RUN)
    skipped = sorted(zeros + _runs(flags, None, length, len(flags), 1))
    data, at = [], length
    for a, b in skipped + [(len(flags), len(flags))]:
        if at < a:
            data.append((at, a))
        at = b
    return holes, zeros, data


def masked(data, unloaded):
    """`data` with every unloaded range zeroed, for comparisons."""
    data = bytearray(data)
    for low, high in unloaded:
        data[low:high] = bytes(high-low)
    return bytes(data)


def pack(image, *, reserved_ram=(), unloaded=()):
    """Return (packed ffboot.bin, record) for a complete RAM image.

    `unloaded` lists RAM ranges the firmware reloads from internal flash
    before reading them: the file leaves them out, the stage neither fills
    nor zeroes them, and they hold FILL or moved data at the continuation."""
    # A partial last sector is completed with zeros; the stage zero-fills it
    # like any other zero run, so DRAM past the image end may receive zeros.
    complete = bytes(image)
    image = complete + bytes(-len(complete) % SECTOR)
    unloaded = sorted((int(low), int(high)) for low, high in unloaded)
    if any(low % SECTOR or high % SECTOR or not 0 < low < high <= len(image)
           or (low < ORIGIN+RESERVE and ORIGIN < high) or low <= VECTOR for low, high in unloaded) \
            or any(b > c for (_, b), (c, _) in zip(unloaded, unloaded[1:])):
        raise ValueError('Unloaded ranges must be disjoint whole sectors clear of the vector and stage')
    text, symbols = stage()
    reserved = (ORIGIN//SECTOR, (ORIGIN+RESERVE)//SECTOR)
    if any(image[ORIGIN:ORIGIN+RESERVE]) or any(r['address'] < ORIGIN+RESERVE and ORIGIN < r['end']
                                                 for r in reserved_ram):
        raise ValueError('Packed-image stage reservation is not free in the RAM image')
    continuation, = struct.unpack_from('<I', image, VECTOR)
    if struct.unpack_from('<I', image, 0)[0] != 0xe59ff018:
        raise ValueError('Reset vector does not load the literal at 0x20')
    flags = [any(image[i:i+SECTOR]) for i in range(0, len(image), SECTOR)]
    for low, high in unloaded:
        flags[low//SECTOR:high//SECTOR] = [None]*((high-low)//SECTOR)
    low, high = reserved[1], len(flags)
    while low < high:   # shortest file whose holes hold its tail
        middle = (low+high)//2
        holes, _, data = _plan(flags, middle, reserved)
        if sum(b-a for a, b in data) <= sum(b-a for a, b in holes):
            high = middle
        else:
            low = middle+1
    length = low
    holes, zeros, data = _plan(flags, length, reserved)
    copies, free = [], [list(h) for h in holes]
    for a, b in data:
        while a < b:
            hole = free[0]
            size = min(b-a, hole[1]-hole[0])
            copies.append((a, hole[0], size))
            a += size
            hole[0] += size
            if hole[0] == hole[1]:
                free.pop(0)
    used = []
    for _, source, size in copies:
        if used and used[-1][1] == source:
            used[-1] = (used[-1][0], source+size)
        else:
            used.append((source, source+size))
    used = [(a, b) for start, end in used for a, b in _runs(flags, (True, False), start, end, 1)]
    clears = used + zeros
    records = b''.join(struct.pack('<3I', d*SECTOR, s*SECTOR, n*SECTOR) for d, s, n in copies)
    records += b''.join(struct.pack('<2I', a*SECTOR, (b-a)*SECTOR) for a, b in clears)
    size = (len(text)+len(records)+31) & ~31
    if size > RESERVE:
        raise ValueError(f'Packed-image stage needs {size:#x} bytes, more than its reservation')
    scratch = len(image)    # past the zero-completed last sector
    program = bytearray(text+records+bytes(size-len(text)-len(records)))
    values = dict(packed_scratch=scratch, packed_size=size, packed_origin=ORIGIN,
                  packed_continuation=continuation, packed_vector=VECTOR, packed_vector_value=continuation,
                  packed_copies=len(copies), packed_zeros=len(clears))
    for name, value in values.items():
        struct.pack_into('<I', program, symbols[name], value)
    packed = bytearray(image[:length*SECTOR])
    for low, high in unloaded:
        packed[low:min(high, len(packed))] = bytes([FILL])*max(0, min(high, len(packed))-low)
    for destination, source, count in copies:
        packed[source*SECTOR:(source+count)*SECTOR] = image[destination*SECTOR:(destination+count)*SECTOR]
    packed[ORIGIN:ORIGIN+size] = program
    struct.pack_into('<I', packed, VECTOR, ORIGIN)
    packed = bytes(packed)
    expanded = expand(packed, len(complete), unloaded=unloaded)
    if masked(expanded, unloaded) != masked(complete, unloaded):
        raise ValueError('Packed ffboot.bin does not expand to the complete RAM image')
    record = dict(unloaded=[dict(address=low, end=high) for low, high in unloaded], bytes=len(packed), sha256=sha(packed), complete_bytes=len(complete), complete_sha256=sha(complete),
                  sectors=len(packed)//SECTOR, complete_sectors=-(-len(complete)//SECTOR),
                  stage=dict(source=str(SOURCE.relative_to(registry.ROOT)), source_sha256=sha(SOURCE.read_bytes()),
                             address=ORIGIN, size=size, scratch=scratch, sha256=sha(bytes(program)),
                             continuation=continuation),
                  copies=len(copies), copied_bytes=sum(n for *_, n in copies)*SECTOR,
                  zero_runs=len(clears), zeroed_bytes=sum(b-a for a, b in clears)*SECTOR+size)
    return packed, record


def is_packed(data):
    """True if `data` enters the packed stage: its reset literal at VECTOR points at ORIGIN.

    `pack` writes ORIGIN there (see the end of `pack`); a complete (unpacked)
    image keeps its stock continuation address there instead. Both the reset
    word at 0 and the literal at VECTOR must match, so a bad reset word on an
    SD card file never looks packed. This is the entry check `expand`
    performs, exposed so callers can tell a packed SD card file from a
    complete one without assembling the stage.
    """
    return (len(data) >= VECTOR + 4
            and struct.unpack_from('<I', data, 0)[0] == 0xe59ff018
            and struct.unpack_from('<I', data, VECTOR)[0] == ORIGIN)


def expand_packed_or_complete(data, complete_bytes, *, uninitialized=0xa5, unloaded=()):
    """Expand a packed image, or pass a complete (unpacked) image through.

    A complete image shorter than `complete_bytes` is zero-padded: the bytes
    past its end are the zero tail the complete RAM image holds there. A
    packed image goes through `expand`, which validates the stage entry.
    An image too short to hold the reset literal is refused rather than
    zero-padded: there is no complete image behind an empty/truncated file.

    Both kinds enter through the reset instruction `pack` requires at offset
    0 (`ldr pc, [pc, #0x18]`, loading the literal at VECTOR), so that word is
    checked here before dispatch. A complete image's own continuation at
    VECTOR must also be a usable entry point inside the complete RAM image:
    nonzero, word-aligned and below `complete_bytes`. (A packed image holds
    ORIGIN there instead, already inside the stage check in `expand`.)
    """
    if len(data) < VECTOR + 4:
        raise ValueError('ffboot.bin is shorter than the reset vector')
    if struct.unpack_from('<I', data, 0)[0] != 0xe59ff018:
        raise ValueError('Reset vector does not load the literal at 0x20')
    if is_packed(data):
        if uninitialized == 0xa5 and not unloaded:
            return expand(data, complete_bytes)
        return expand(data, complete_bytes, uninitialized=uninitialized, unloaded=unloaded)
    if len(data) > complete_bytes:
        raise ValueError('Complete ffboot.bin is longer than the complete RAM image')
    continuation, = struct.unpack_from('<I', data, VECTOR)
    if continuation == 0:
        raise ValueError('Complete ffboot.bin has a zero reset continuation')
    if continuation < VECTOR + 4:
        raise ValueError(f'Complete ffboot.bin reset continuation {continuation:#x} is inside the reset vector')
    if continuation % 4:
        raise ValueError(f'Complete ffboot.bin reset continuation {continuation:#x} is not word-aligned')
    if continuation >= complete_bytes:
        raise ValueError(f'Complete ffboot.bin reset continuation {continuation:#x} is outside the complete RAM image')
    if continuation + 4 > len(data):
        raise ValueError(f'Complete ffboot.bin ends before its reset continuation {continuation:#x}')
    return bytes(data) + bytes(complete_bytes - len(data))


def expand(packed, complete_bytes, *, uninitialized=0xa5, unloaded=()):
    """Reference model of the stage over DRAM that the ROM did not write.

    Zero runs and copies never touch an `unloaded` range except as a copy source."""
    if len(packed) < ORIGIN + MINIMUM_PACKED_HEADER_SIZE:
        raise ValueError('Packed SD card file is shorter than the packed stage header')
    text, symbols = stage()
    header_end = ORIGIN + max(symbols[name] for name in HEADER) + 4
    if len(packed) < header_end:
        raise ValueError('Packed SD card file is shorter than the packed stage header')
    header = {name: struct.unpack_from('<I', packed, ORIGIN+symbols[name])[0] for name in HEADER}
    if struct.unpack_from('<I', packed, VECTOR)[0] != ORIGIN or header['packed_origin'] != ORIGIN:
        raise ValueError('Packed ffboot.bin does not enter its stage')
    code = symbols['packed_scratch']
    if packed[ORIGIN:ORIGIN+code] != text[:code]:
        raise ValueError('Packed ffboot.bin stage differs from its source')
    scratch, size = header['packed_scratch'], header['packed_size']
    ram = bytearray(packed) + bytes([uninitialized]) * (scratch+size-len(packed))
    ram[scratch:scratch+size] = ram[ORIGIN:ORIGIN+size]
    at = scratch+symbols['packed_records']
    written = [(scratch, scratch+size)]
    def claim(low, high, what):
        if low % 32 or high % 32 or high <= low or high > scratch:
            raise ValueError(f'Invalid {what} {low:#x}..{high:#x}')
        if any(low < b and a < high for a, b in written):
            raise ValueError(f'Overlapping {what} {low:#x}..{high:#x}')
        written.append((low, high))
    sources = []
    for _ in range(header['packed_copies']):
        destination, source, count = struct.unpack_from('<3I', ram, at)
        at += 12
        claim(destination, destination+count, 'copy')
        if any(destination < high and low < destination+count for low, high in unloaded):
            raise ValueError('Copy overlaps an unloaded range')
        if any(source < b and a < source+count for a, b in written) or source+count > len(packed):
            raise ValueError('Copy source overlaps a write')
        sources.append((source, source+count))
        ram[destination:destination+count] = ram[source:source+count]
    for _ in range(header['packed_zeros']):
        destination, count = struct.unpack_from('<2I', ram, at)
        at += 8
        claim(destination, destination+count, 'zero run')
        if any(destination < high and low < destination+count for low, high in unloaded):
            raise ValueError('Zero run overlaps an unloaded range')
        ram[destination:destination+count] = bytes(count)
    if at > scratch+size:
        raise ValueError('Records exceed the stage')
    if any(a < ORIGIN+size and ORIGIN < b for a, b in sources):
        raise ValueError('Copy source overlaps the stage')
    ram[ORIGIN:ORIGIN+size] = bytes(size)
    struct.pack_into('<I', ram, header['packed_vector'], header['packed_vector_value'])
    return bytes(ram[:complete_bytes])
