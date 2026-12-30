"""Walkthroughs fail on a cache-maintenance range lib/caches refused (decomp/mods/lib/caches/README.md, "Operations").

lib/caches refuses a range that is not whole data-cache lines: the operation does nothing, returns 0 and records the
refusal in the uncached `FM_Caches_refusal` (a count, and the last range and its caller's return address). On the
camera that is silent, so every walkthrough of an image build whose linked mods hold the symbol reads it at its
physical address after boot, at the end of each step and at the end of the guide, and fails on a nonzero count,
naming the caller's mod function. The build decides; no guide declares it. The read is an assertion on memory, never
an input to emulation (emulator/PROGRAM_INDEPENDENCE.md).

A body whose provider rounds instead (FM_CACHES_PARTIAL_ENCLOSED, fm_caches.h) records each rounded range in
`FM_Caches_rounded`, the same struct. That is not a failure: the guide's report lists the count and the last caller,
so the call sites that still rely on rounding can be found before the body moves to refusing."""
from bisect import bisect_right
from dataclasses import dataclass
from functools import cache
import io
from pathlib import Path
import struct

SYMBOL = 'FM_Caches_refusal'
ROUNDED = 'FM_Caches_rounded'
# struct FM_CachesRefusal (lib/caches/include/fm_caches.h): count, storage, bytes, caller.
LAYOUTS = {32: struct.Struct('<IIII'), 64: struct.Struct('<I4xQI4xQ')}


@dataclass(frozen=True)
class Site:
    """Where a linked image records refusals, and its functions for naming a caller."""
    physical: int
    layout: struct.Struct
    functions: tuple  # (start, end, name), sorted by start

    def function(self, address):
        """`name+0xOFF` of the mod function that holds `address`, or the bare address outside every one. Bit 0 of
        a Thumb return address is the instruction set, not part of the address."""
        address &= ~1
        index = bisect_right(self.functions, (address, float('inf'))) - 1
        if index >= 0:
            start, end, name = self.functions[index]
            if address < end:
                return name if address == start else f'{name}+{address - start:#x}'
        return f'{address:#010x} (no mod function)'

    def check(self, read_physical, where):
        """Raise AssertionError when the image has recorded a refusal."""
        count, storage, size, caller = self.layout.unpack(read_physical(self.physical, self.layout.size))
        if count:
            raise AssertionError(
                f'lib/caches refused {count} cache-maintenance range(s) off whole lines {where}; the last: '
                f'{size} bytes at {storage:#010x} from {self.function(caller)} (return address {caller:#010x}). '
                'Give the buffer whole lines where it is allocated (decomp/mods/lib/caches/include/fm_caches.h)')

    def record(self, read_physical):
        """The record as a report entry: its count, and the last range and its caller's mod function."""
        count, storage, size, caller = self.layout.unpack(read_physical(self.physical, self.layout.size))
        return dict(count=count, storage=storage, bytes=size, caller=self.function(caller) if count else None)


def site(elf_bytes, symbol=SYMBOL):
    """The image's refusal record (or `symbol`'s, the same struct), or None when its mods do not link it."""
    from elftools.elf.elffile import ELFFile
    elf = ELFFile(io.BytesIO(elf_bytes))
    table = elf.get_section_by_name('.symtab')
    found = table.get_symbol_by_name(symbol) if table is not None else None
    if not found:
        return None
    layout, address = LAYOUTS[elf.elfclass], found[0]['st_value']
    if found[0]['st_size'] != layout.size:
        raise ValueError(f'{symbol} is {found[0]["st_size"]} bytes, not struct FM_CachesRefusal\'s {layout.size}')
    loads = [segment for segment in elf.iter_segments() if segment['p_type'] == 'PT_LOAD'
             and segment['p_vaddr'] <= address and address + layout.size <= segment['p_vaddr'] + segment['p_memsz']]
    if len(loads) != 1:
        raise ValueError(f'{symbol} at {address:#x} is in {len(loads)} loaded segments, not one')
    # An image build places each segment at its load address in physical memory (the shared section's is the
    # physical address under its uncached alias).
    physical = loads[0]['p_paddr'] + address - loads[0]['p_vaddr']
    # A Thumb function's symbol value carries bit 0.
    functions = sorted((row['st_value'] & ~1, (row['st_value'] & ~1) + row['st_size'], row.name)
                       for row in table.iter_symbols()
                       if row['st_info']['type'] == 'STT_FUNC' and row['st_size'] and row['st_value'])
    return Site(physical, layout, tuple(functions))


def build_site(inventory, symbol=SYMBOL):
    """The refusal record of a walkthrough inventory's build, or None. Only image builds load the linked mods where
    mods.elf places them; stock and runtime builds are not checked."""
    if inventory.manifest.get('mode') != 'image':
        return None
    elf = Path(inventory.build) / 'mods.elf'
    if not elf.is_file():
        raise ValueError(f'An image build links mods.elf, which the cache refusal check reads: {elf}')
    status = elf.stat()
    return _site(str(elf.resolve()), status.st_mtime_ns, status.st_size, symbol)


@cache
def _site(path, modified, size, symbol):
    return site(Path(path).read_bytes(), symbol)


def checker(refusals, camera):
    """check(where) for one run, or None when nothing is checked: the build links no record, or the camera's board
    reads no physical memory (a physical camera's USB board)."""
    read_physical = getattr(getattr(camera, 'board', None), 'read_physical', None)
    if refusals is None or read_physical is None:
        return None
    return lambda where: refusals.check(read_physical, where)


def lister(rounded, camera):
    """record() of the rounded-range record for one run, or None when the build links none or the board reads no
    physical memory."""
    read_physical = getattr(getattr(camera, 'board', None), 'read_physical', None)
    if rounded is None or read_physical is None:
        return None
    return lambda: rounded.record(read_physical)
