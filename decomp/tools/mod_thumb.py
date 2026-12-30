"""Thumb-2 mod code on EXR Processor II: which sources compile as Thumb, and
the ARM entries stock is handed instead of Thumb addresses.

Stock is ARM code. On ARMv7 its indirect branches (BX, BLX, LDR/LDM/POP pc,
MOV pc) interwork, but stock also enters code through direct B/BL words,
exception returns that restore an ARM CPSR (task entries), and pointers it
may inspect. So stock never sees a Thumb address: every Thumb function whose
address the image stores (literal pools, data, hook records) gets one ARM
entry, `ldr pc, [pc, #-4]` and the Thumb address, at the start of the
region's `.text`. The linker reserves the table; after the final link the
builder fills it and rewrites each stored address to its entry. Direct calls
between mod functions keep their BL/BLX.

Stock's exception returns must restore a Thumb status whole: the kernel's
(KERNEL_STATUS_WRITES) and the MPU streaming abort's (ABORT_RESUME_SITES).
"""
from __future__ import annotations

from dataclasses import dataclass, field
import functools
from pathlib import Path
import re
import struct

ARM_ENTRY = 0xe51ff004          # ldr pc, [pc, #-4]
TRAP = 0xe7f000f0               # udf: an unused reserved entry
ENTRY_BYTES = 8
START = "__x70mod_arm_entries_start"
END = "__x70mod_arm_entries_end"
# Absolute data relocations whose word holds the address itself.
ABSOLUTE = (2, 38)              # R_ARM_ABS32, R_ARM_TARGET1
# MOVW/MOVT halves of an address, ARM and Thumb.
WIDE = (43, 44, 47, 48)
HOOKS = ".x70mod.hooks"

# Each EXR II kernel leaves an IRQ (r1) and resumes a preempted task from its
# dispatcher (r0) with `msr spsr_cf, rN; ldm sp!, {..., pc}^`. The c and f
# fields leave SPSR[15:10], IT[7:2], as the previous exception left it, so
# code interrupted inside a Thumb-2 IT block resumes with the rest of the
# block unconditional. A target compiles Thumb-2 only when it names these
# four instructions; the build rewrites each to `msr spsr_cxsf, rN`, which
# restores the whole saved status (ARM code saves IT as zero).
KERNEL_STATUS_WRITES = (
    ("kernel0_irq_return_spsr_write", 1),
    ("kernel0_dispatch_return_spsr_write", 0),
    ("kernel1_irq_return_spsr_write", 1),
    ("kernel1_dispatch_return_spsr_write", 0),
)
MSR_SPSR_CF = 0xe169f000
MSR_SPSR_CXSF = 0xe16ff000
WORD_KIND = 3                   # X70MOD_KIND_WORD
OWNER = "thumb-2"


def kernel_status_records(target):
    """Checked word records that keep an interrupted IT block's state."""
    return [dict(kind=WORD_KIND, address=int(target[field], 0), value=MSR_SPSR_CXSF | register,
                 expected=MSR_SPSR_CF | register, name=field, mod=OWNER, object=None)
            for field, register in KERNEL_STATUS_WRITES]


# A load or fetch in a page the boot loader has not streamed in yet takes an
# MPU permission abort; stock's resume (cpu_resume_data_abort and its
# prefetch twin) saves [cpsr][r0-r3, r12][pc] on the interrupted mode's stack
# and enters cpu_finish_abort_load with `movs pc, lr`. That copies SPSR_abt,
# T and IT included, so after a Thumb fault the ARM finish routine runs as
# Thumb. The finish routine then resumes with `msr cpsr_cxsf, r0`, which
# cannot set T or IT, and `ldm sp!, {pc}`, which loses IT. A Thumb target
# names the three words; the build points them at two ARM routines in the
# region:
#   ABORT_RESUME_ENTRY replaces each `movs pc, lr`: clear T and IT in SPSR_abt
#     (the frame already holds the full status), then the same return, so the
#     finish routine runs as ARM;
#   ABORT_RESUME_FINISH replaces `msr cpsr_cxsf, r0`: swap the frame's last
#     two words to [pc][cpsr] and return with `rfeia sp!`, which restores the
#     whole status. Stock resumes only privileged modes (it switches back to
#     abort mode from the interrupted one), where RFE is defined.
ABORT_RESUME_SITES = (
    ("cpu_prefetch_abort_resume_return", "entry", 0xe1b0f00e),      # movs pc, lr
    ("cpu_data_abort_resume_return", "entry", 0xe1b0f00e),          # movs pc, lr
    ("cpu_finish_abort_status_write", "finish", 0xe12ff000),        # msr cpsr_cxsf, r0
)
ABORT_RESUME_ENTRY = (
    0xe14f1000,     # mrs r1, spsr          r1 is free: the finish routine sets it first
    0xe3c11020,     # bic r1, r1, #0x20     T
    0xe3c11b3f,     # bic r1, r1, #0xfc00   IT[7:2]
    0xe3c11406,     # bic r1, r1, #0x06000000   IT[1:0]
    0xe16ff001,     # msr spsr_cxsf, r1
    0xe1b0f00e,     # movs pc, lr
)
ABORT_RESUME_FINISH = (
    0xe59dc010,     # ldr r12, [sp, #16]    sp -> r0 r1 r2 r3 r12 pc; r0 holds the cpsr
    0xe59d1014,     # ldr r1, [sp, #20]
    0xe58d1010,     # str r1, [sp, #16]
    0xe58d0014,     # str r0, [sp, #20]
    0xe8bd000f,     # ldmia sp!, {r0-r3}
    0xf8bd0a00,     # rfeia sp!
)
ABORT_RESUME_ROUTINES = {"entry": ("__x70mod_abort_resume_entry", ABORT_RESUME_ENTRY),
                         "finish": ("__x70mod_abort_resume_finish", ABORT_RESUME_FINISH)}
INSN_KIND = 5                   # X70MOD_KIND_INSN: a B to the routine
TARGET_FIELDS = tuple(field for field, _ in KERNEL_STATUS_WRITES) + tuple(
    field for field, _, _ in ABORT_RESUME_SITES)


def abort_resume_records(target, symbols):
    """Checked instruction records that send stock's abort resume through
    the region's routines. symbols: the final link's symbol addresses."""
    missing = [name for name, _ in ABORT_RESUME_ROUTINES.values() if name not in symbols]
    if missing:
        raise ThumbError("a Thumb link needs its abort resume routines: " + ", ".join(missing))
    return [dict(kind=INSN_KIND, address=int(target[field], 0),
                 value=symbols[ABORT_RESUME_ROUTINES[routine][0]], expected=expected,
                 name=field, mod=OWNER, object=None)
            for field, routine, expected in ABORT_RESUME_SITES]


# Thumb inline assembly cannot use r7 as a frame pointer, and conditional
# A32 inline assembly (ldrex/strex loops) needs IT blocks.
THUMB_FLAGS = ("-mthumb", "-fomit-frame-pointer", "-Wa,-mimplicit-it=always")

MODS = Path(__file__).resolve().parents[1] / "mods"
_ARM_SEED = re.compile(r"\bnaked\b|\bFM_ARM32_THUNK\b|\b(?:__asm__|asm)\s+(?:volatile|__volatile__)\b")
_DEFINE = re.compile(r"^[ \t]*#[ \t]*define[ \t]+(\w+)(.*)$", re.M)


@functools.cache
def arm_macros(root: Path = MODS) -> frozenset[str]:
    """Macros whose expansion holds ARM instructions inside a function: a
    naked thunk or an inline assembly statement, directly or through
    another such macro. A source that uses one stays ARM."""
    bodies: dict[str, str] = {}
    for header in sorted(root.rglob("*.h")):
        if "tests" in header.relative_to(root).parts:
            continue
        text = header.read_text(errors="replace").replace("\\\n", " ")
        for match in _DEFINE.finditer(text):
            bodies[match.group(1)] = bodies.get(match.group(1), "") + match.group(2)
    names = {name for name, body in bodies.items() if _ARM_SEED.search(body)}
    while True:
        pattern = re.compile(r"\b(?:" + "|".join(map(re.escape, sorted(names))) + r")\b")
        grown = {name for name, body in bodies.items() if name not in names and pattern.search(body)}
        if not grown:
            return frozenset(names)
        names |= grown


def arm_source(text: str, macros: frozenset[str] | None = None) -> bool:
    """True for C source that must stay ARM: it holds a naked thunk or inline
    assembly in a function, or uses a macro that expands to one. Top-level
    assembly is fine; the compiler restores Thumb before each function."""
    if _ARM_SEED.search(text):
        return True
    macros = arm_macros() if macros is None else macros
    return any(re.search(r"\b" + re.escape(name) + r"\b", text) for name in macros)


_ASM_BRANCH = re.compile(r"^\s*b(?:\.w)?\s+([A-Za-z_]\w*)\s*(?:[@;/].*)?$", re.M)


def assembly_branches(sources) -> frozenset[str]:
    """Functions the owner's assembly enters with a plain `b`: hand-written
    ARM gates that hand a stock frame to C (`x70_settings_input_gate`)."""
    return frozenset(name for source in sources if source.suffix == ".S"
                     for name in _ASM_BRANCH.findall(source.read_text(errors="replace")))


def thumb_source(source: Path, *, generated: bool = False, branches=frozenset()) -> bool:
    """Whether one source of a Thumb owner compiles as Thumb-2. Assembly
    stays ARM, and so does C defining a function in `branches`
    (assembly_branches): host contracts decode those functions with the gate
    as one ARM sequence. Generated C (asset tables, which do not exist yet
    when the compile is planned) holds no assembly."""
    if source.suffix != ".c":
        return False
    if generated:
        return True
    text = source.read_text(errors="replace")
    if any(re.search(rf"^[^;\n]*\b{name}\s*\([^;]*$", text, re.M) for name in branches):
        return False
    return not arm_source(text)


# ------------------------------------------------------------ the reservation

def object_pointers(elf) -> dict:
    """The Thumb functions one relocatable object stores the address of.

    {"local": [name], "global": [name], "undefined": [name], "thumb": [name],
    "code": bool}: local and global Thumb functions defined here, undefined
    names (Thumb only if another object defines them so), the global Thumb
    functions this object defines, and whether it defines any Thumb function. `elf` is a mod_elf.load_elf view."""
    from elftools.elf.relocation import RelocationSection

    local, global_, undefined = set(), set(), set()
    thumb, code = set(), False
    if elf.get_section_by_name(".symtab") is None:
        return {"local": [], "global": [], "undefined": [], "thumb": [], "code": False}
    for symbol in elf.iter_symbols():
        if symbol["st_info"]["type"] == "STT_FUNC" and symbol["st_value"] & 1 \
                and isinstance(symbol["st_shndx"], int):
            code = True
            if symbol["st_info"]["bind"] != "STB_LOCAL":
                thumb.add(symbol.name)
    for section in elf.iter_sections():
        if not isinstance(section, RelocationSection):
            continue
        target = elf.get_section(section["sh_info"])
        # Declaration sections such as .x70mod.menu_items load into .rodata;
        # those the link keeps as information only are counted too.
        if not target["sh_flags"] & 2:
            continue
        for relocation in section.iter_relocations():
            if relocation["r_info_type"] not in ABSOLUTE + WIDE:
                continue
            symbol = elf.get_symbol(relocation["r_info_sym"])
            if not symbol.name:
                continue
            if symbol["st_shndx"] == "SHN_UNDEF":
                undefined.add(symbol.name)
            elif symbol["st_info"]["type"] == "STT_FUNC" and symbol["st_value"] & 1:
                (local if symbol["st_info"]["bind"] == "STB_LOCAL" else global_).add(symbol.name)
    return {"local": sorted(local), "global": sorted(global_), "undefined": sorted(undefined),
            "thumb": sorted(thumb), "code": code}


def reservation(facts) -> int:
    """Entries to reserve for objects with these facts: every Thumb function
    whose address an object stores, before --gc-sections removes any. The
    final link fills only the entries it uses."""
    thumb = {name for fact in facts for name in fact.get("thumb_pointers", {}).get("thumb", ())}
    names, locals_ = set(), 0
    for fact in facts:
        pointers = fact.get("thumb_pointers", {})
        locals_ += len(pointers.get("local", ()))
        names.update(pointers.get("global", ()))
        names.update(name for name in pointers.get("undefined", ()) if name in thumb)
    return locals_ + len(names)


def thumb_code(facts) -> bool:
    """Whether any object with these facts holds Thumb code."""
    return any(fact.get("thumb_pointers", {}).get("code") for fact in facts)


def exception_return_records(target, facts, symbols, *, standalone):
    """A standalone ARM payload runs without installing any kernel changes."""
    uses_thumb = thumb_code(facts)
    if standalone and not uses_thumb:
        return []
    records = kernel_status_records(target)
    if uses_thumb:
        records += abort_resume_records(target, symbols)
    return records


def script_lines(count: int, abort_resume: bool = False) -> str:
    """The linker-script fragment that reserves `count` entries, and with
    abort_resume, places the abort resume routines (ABORT_RESUME_SITES)."""
    routines = "".join(f" {name} = .;" + "".join(f" LONG(0x{word:08x});" for word in words)
                       for name, words in ABORT_RESUME_ROUTINES.values()) if abort_resume else ""
    if not count:
        return f" . = ALIGN(4);{routines} {START} = .; {END} = .;" if routines else f" {START} = .; {END} = .;"
    return f" . = ALIGN(4);{routines} {START} = .; . += {count * ENTRY_BYTES}; {END} = .;"


# ------------------------------------------------------------ the final link

class ThumbError(ValueError):
    pass


@dataclass
class ArmEntries:
    """Thumb address -> ARM entry address, and the ELF writes that fill the
    table and rewrite each stored address."""
    entries: dict[int, int] = field(default_factory=dict)
    patches: list[tuple[int, bytes]] = field(default_factory=list)
    reserved: int = 0

    def stock_address(self, value: int) -> int:
        """What stock is handed for `value`."""
        if not value & 1:
            return value
        if value not in self.entries:
            raise ThumbError(f"Thumb address 0x{value:08x} has no ARM entry")
        return self.entries[value]


@dataclass(frozen=True)
class Site:
    """One stored address in the final link."""
    address: int
    kind: int
    section: str
    value: int
    function: bool
    name: str
    instruction: int = 0        # the linked MOVW/MOVT of a WIDE site


def wide_immediate(kind: int, word: int) -> int:
    """imm16 of a linked A32 (43, 44) or T32 (47, 48) MOVW/MOVT; a T32
    instruction's first halfword is the word's low half."""
    if kind in (43, 44):
        return (word >> 4 & 0xf000) | (word & 0xfff)
    first, second = word & 0xffff, word >> 16
    return ((first & 0xf) << 12 | (first >> 10 & 1) << 11
            | (second >> 12 & 7) << 8 | (second & 0xff))


def with_wide_immediate(kind: int, word: int, value: int) -> int:
    """The same MOVW/MOVT with imm16 replaced."""
    if kind in (43, 44):
        return (word & ~0xf0fff) | (value & 0xf000) << 4 | (value & 0xfff)
    first, second = word & 0xffff, word >> 16
    first = (first & ~0x040f) | (value >> 12 & 0xf) | (value >> 11 & 1) << 10
    second = (second & ~0x70ff) | (value >> 8 & 7) << 12 | (value & 0xff)
    return second << 16 | first


def wide_half(kind: int, address: int) -> int:
    """The half of `address` a MOVW (low) or MOVT (high) holds."""
    return address & 0xffff if kind in (43, 47) else address >> 16


def sites(elf) -> list[Site]:
    """Every absolute relocation of a loaded section in a linked ELF (linked
    with --emit-relocs), with the value it resolved to."""
    from elftools.elf.relocation import RelocationSection

    found = []
    for section in elf.iter_sections():
        if not isinstance(section, RelocationSection):
            continue
        target = elf.get_section(section["sh_info"])
        if not target["sh_flags"] & 2 or target["sh_type"] != "SHT_PROGBITS":
            continue
        data = target.data()
        for relocation in section.iter_relocations():
            kind = relocation["r_info_type"]
            if kind not in ABSOLUTE + WIDE:
                continue
            symbol = elf.get_symbol(relocation["r_info_sym"])
            offset = relocation["r_offset"] - target["sh_addr"]
            word = struct.unpack_from("<I", data, offset)[0]
            found.append(Site(relocation["r_offset"], kind, target.name,
                              word if kind in ABSOLUTE else symbol["st_value"],
                              symbol["st_info"]["type"] == "STT_FUNC" and isinstance(symbol["st_shndx"], int),
                              symbol.name, 0 if kind in ABSOLUTE else word))
    return found


def plan(sites_: list[Site], thumb_functions: set[int], start: int, end: int) -> ArmEntries:
    """Assign entries and the ELF writes for one final link.

    thumb_functions: the linked Thumb function addresses (bit 0 set);
    start, end: the reserved table."""
    targets, rewrites, errors = set(), [], []
    for site in sites_:
        if not (site.value & 1 and site.value in thumb_functions):
            if site.function and site.value & 1:
                errors.append(f"0x{site.address:08x} ({site.section}) holds 0x{site.value:08x}, "
                              f"inside Thumb function {site.name}")
            continue
        if site.kind in WIDE and wide_immediate(site.kind, site.instruction) != wide_half(site.kind, site.value):
            errors.append(f"0x{site.address:08x} ({site.section}) builds an address inside Thumb "
                          f"function {site.name} with MOVW/MOVT")
            continue
        targets.add(site.value)
        # Hook records keep the Thumb value: plan_words hands stock a BLX or
        # the entry. Everything else the image loads holds the entry.
        if site.section != HOOKS:
            rewrites.append(site)
    if errors:
        raise ThumbError("stored Thumb addresses without an ARM entry:\n  " + "\n  ".join(errors))
    reserved = (end - start) // ENTRY_BYTES
    if len(targets) > reserved:
        raise ThumbError(f"{len(targets)} Thumb functions need ARM entries, {reserved} reserved")
    ordered = sorted(targets)
    entries = {target: start + index * ENTRY_BYTES for index, target in enumerate(ordered)}
    table = b"".join(struct.pack("<II", ARM_ENTRY, target) for target in ordered)
    table += struct.pack("<II", TRAP, TRAP) * (reserved - len(ordered))
    patches = [(start, table)] if table else []
    for site in rewrites:
        entry = entries[site.value]
        word = (with_wide_immediate(site.kind, site.instruction, wide_half(site.kind, entry))
                if site.kind in WIDE else entry)
        patches.append((site.address, struct.pack("<I", word)))
    return ArmEntries(entries, patches, reserved)


def entry_target(read, value: int) -> int | None:
    """The Thumb function an ARM entry at `value` enters, or None when
    `value` is no ARM entry. `read(address, size)` reads the linked image
    and returns None or raises ValueError outside it. Host tools that compare a stored code
    pointer with a symbol read it through this."""
    if value & 3 or not value:
        return None
    try:
        raw = read(value, 8)
    except ValueError:
        return None
    if raw is None or len(raw) != 8:
        return None
    instruction, target = struct.unpack("<II", raw)
    return target if instruction == ARM_ENTRY and target & 1 else None


def link_entries(elf_bytes: bytes) -> ArmEntries:
    """The ARM entries of one final ARM32 link."""
    from decomp.tools import mod_elf

    elf = mod_elf.load_elf(elf_bytes)
    values = {symbol.name: symbol["st_value"] for symbol in elf.iter_symbols()
              if symbol.name in (START, END)}
    if START not in values or END not in values:
        return ArmEntries()
    thumb = {symbol["st_value"] for symbol in elf.iter_symbols()
             if symbol["st_info"]["type"] == "STT_FUNC" and symbol["st_value"] & 1
             and isinstance(symbol["st_shndx"], int)
             and not symbol.name.endswith(("_from_arm", "_from_thumb", "_veneer"))}
    return plan(sites(elf), thumb, values[START], values[END])
