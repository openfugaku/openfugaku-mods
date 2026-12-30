"""The mods' cached writable storage, read from the linked image, for the emulator's checked data caches
(decomp/mods/CROSS_CORE.md, "Emulator").

`ranges` gives the physical [begin, end) ranges, whole cache lines, of every allocated writable section the image
links at a cached address: .data, .bss with its FM_CROSS_CORE line group (__x70mod_lines_start ..
__x70mod_lines_end) and every spill state's .bss, and the uncached shared sections (X70_SHARED: .x70mod.shared and
each spill state's shared section) at their physical address: no core's L1 may hold their lines, so the model
refuses a stray access through the cached alias. Sections linked at the never-loaded hook base are not storage. Nothing is declared by hand: a section the link adds is covered
because the link placed it.

`core1_work` says whether the image runs mod code on core 1: an FM_CORE1_CODE record or an EXR II still stage
core 1 runs (mod_core1_code.stage_roots). Without it no mod line is reached by both cores' caches."""
import io

LINE = 32
UNCACHED = 0x40000000
HOOKS = 0x7f000000  # decomp/tools/mod.py HOOKS_BASE: hook records, never loaded
SHF_WRITE, SHF_ALLOC = 1, 2


def cached_sections(elf_bytes):
    """(name, address, size) of every allocated writable section linked below the uncached alias."""
    from elftools.elf.elffile import ELFFile
    return [(s.name, s['sh_addr'], s['sh_size']) for s in ELFFile(io.BytesIO(elf_bytes)).iter_sections()
            if s['sh_flags'] & (SHF_WRITE | SHF_ALLOC) == SHF_WRITE | SHF_ALLOC and s['sh_size']
            and s['sh_addr'] < UNCACHED]


def storage_sections(elf_bytes):
    """(name, physical address, size) of every allocated writable section that is mod storage: cached ones and the
    uncached shared ones, the latter at their physical address."""
    from elftools.elf.elffile import ELFFile
    return [(s.name, s['sh_addr'] & ~UNCACHED, s['sh_size']) for s in ELFFile(io.BytesIO(elf_bytes)).iter_sections()
            if s['sh_flags'] & (SHF_WRITE | SHF_ALLOC) == SHF_WRITE | SHF_ALLOC and s['sh_size']
            and s['sh_addr'] < HOOKS]


def ranges(elf_bytes):
    """Merged physical [begin, end) ranges, whole lines, of the image's writable mod storage."""
    spans = sorted((address & ~(LINE - 1), (address + size + LINE - 1) & ~(LINE - 1))
                   for _, address, size in storage_sections(elf_bytes))
    merged = []
    for begin, end in spans:
        if merged and begin <= merged[-1][1]:
            merged[-1] = (merged[-1][0], max(merged[-1][1], end))
        else:
            merged.append((begin, end))
    return merged


def core1_work(elf_bytes):
    """Whether the linked image runs mod code on core 1."""
    from decomp.tools import mod_core1_code
    image = mod_core1_code.Image(elf_bytes)
    return bool(mod_core1_code.records(image, mod_core1_code.SECTION) or mod_core1_code.stage_roots(image))
