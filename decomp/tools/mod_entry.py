"""Plan typed entry patches and stock trampolines after final link placement."""

from dataclasses import dataclass
import struct

ENTRY_KIND = 13
STOCK_PREFIX = "fm_stock_"
ARM32_TRAP = 0xe7f000f0
ARM32_ABSOLUTE_BRANCH = 0xe51ff004


def _register(word, shift):
    return (word >> shift) & 15


def _arm32_first(word):
    """The position-independent ARM32 entry forms from the XPP args thunk."""
    return (
        (word & 0xffffa000 == 0xe92d0000 and word & 0xffff != 0)
        or (word & 0xffff0000 == 0xe52d0000 and _register(word, 12) not in (13, 15))
        or (word & 0xfff00000 == 0xe2400000 and 15 not in (_register(word, 16), _register(word, 12)))
        or (word & 0xfff0f000 == 0xe3500000 and _register(word, 16) != 15)
        or (word & 0xfff00000 == 0xe3000000 and _register(word, 12) != 15)
        or word == 0xe1a0c00d
    )


def _arm32_data_processing(word):
    operand = (word >> 25) & 7
    if operand == 0:
        if (word >> 4) & 9 == 9 or _register(word, 0) == 15:
            return False
        if word & 0x10 and _register(word, 8) == 15:
            return False
    elif operand != 1:
        return False
    if (word >> 21) & 0xc == 8 and not word & 0x100000:
        return False
    return 15 not in (_register(word, 16), _register(word, 12))


def arm32_displaced(words):
    """Return the index of the first unsupported word, or None."""
    first, *rest = words
    if not _arm32_first(first):
        return 0
    if not rest:
        return None
    second, = rest
    if _arm32_first(second) or second & 0xffbf0e00 == 0xed2d0a00:
        return None
    condition = second >> 28
    if (condition != 15 and (condition == 14 or first & 0xfff0f000 == 0xe3500000)
            and _arm32_data_processing(second)):
        return None
    return 1


def arm32_site(hook, address, read_word):
    """Check the entry declaration before placement is known."""
    name = hook["name"]
    if (hook.get("relocation_error") or hook["site"] != (name, 0)
            or hook["expected_symbol"] != (STOCK_PREFIX + name, 0) or address & 3):
        raise ValueError(f"{name}: typed ARM32 entry needs a stock function symbol and its trampoline")
    word = read_word(address)
    if arm32_displaced((word,)) is not None:
        raise ValueError(f"{name}: unsupported displaced ARM32 word {word:#010x} at {address:#x}")
    return dict(address=address)


@dataclass(frozen=True)
class Entry:
    site: int
    destination: int
    trampoline: int
    name: str

    @classmethod
    def from_record(cls, record, elf, *, reserve):
        name = record["name"]
        trampoline = record["expected"]
        symbols = elf["symbols"]
        stock = symbols.get(name, {})
        stub = symbols.get(STOCK_PREFIX + name, {})
        body = elf["sections"].get(stub.get("section"), {})
        if (stock.get("value") != record["address"] or stub.get("value") != trampoline
                or stub.get("type") != "STT_FUNC" or stub.get("size") != reserve
                or not body.get("executable")):
            raise ValueError(f"{name}: entry hook requires a stock symbol and a linked stock trampoline")
        return cls(record["address"], record["value"], trampoline, name)


def arm32_plan(entry, read_word, encode_branch):
    """Return the checked stock words, replacement words, and filled trampoline."""
    if (entry.site | entry.destination | entry.trampoline) & 3:
        raise ValueError(f"{entry.name}: entry hook requires ARM-state addresses")
    if -(1 << 25) <= entry.destination - entry.site - 8 < (1 << 25):
        replacement = (encode_branch(entry.site, entry.destination),)
    else:
        replacement = (ARM32_ABSOLUTE_BRANCH, entry.destination)
    displaced = tuple(read_word(entry.site + offset * 4) for offset in range(len(replacement)))
    invalid = arm32_displaced(displaced)
    if invalid is not None:
        address = entry.site + invalid * 4
        raise ValueError(f"{entry.name}: unsupported displaced ARM32 word {displaced[invalid]:#010x} at {address:#x}")
    resume = entry.site + 4 * len(displaced)
    replay = (*displaced, ARM32_ABSOLUTE_BRANCH, resume)
    replay += (ARM32_TRAP,) * (4 - len(replay))
    return displaced, replacement, struct.pack("<4I", *replay)


def arm32_records(records, elf, read_word, encode_branch):
    """Lower typed entries to the existing verified instruction and data records."""
    lowered, patches = [], []
    for record in records:
        if record["kind"] != ENTRY_KIND:
            lowered.append(record)
            continue
        entry = Entry.from_record(record, elf, reserve=16)
        displaced, replacement, trampoline = arm32_plan(entry, read_word, encode_branch)
        patches.append((entry.trampoline, trampoline))
        kind = 5 if len(replacement) == 1 else 12
        lowered.append(dict(record, kind=kind, expected=displaced[0]))
        if len(replacement) == 2:
            lowered.append(dict(record, kind=3, address=entry.site + 4,
                                expected=displaced[1], value=replacement[1]))
    return lowered, patches


AARCH64_TRAP = 0xd4200000
AARCH64_LITERAL_BRANCH = (0x58000050, 0xd61f0200)  # ldr x16, #8; br x16


def aarch64_displaced(word):
    """Reject encodings whose meaning changes when replayed out of line."""
    return not (
        word & 0x1f000000 == 0x10000000       # ADR, ADRP
        or word & 0x3b000000 == 0x18000000    # literal loads and PRFM
        or word & 0x7c000000 == 0x14000000    # B, BL
        or word & 0xff000000 == 0x54000000    # B.cond, BC.cond
        or word & 0x7e000000 in (0x34000000, 0x36000000)  # CBZ/CBNZ, TBZ/TBNZ
        or word & 0xfe000000 == 0xd6000000    # register branches and returns
        or word & 0xff000000 == 0xd4000000    # exception-generating instructions
        or word >> 16 == 0                   # UDF
    )


def _aarch64_absolute(address):
    return (*AARCH64_LITERAL_BRANCH, address & 0xffffffff, address >> 32)


def aarch64_plan(entry, read_word, encode_branch, *, movable=False):
    """Choose the entry width and build its replay with a checked continuation."""
    from capstone import CS_ARCH_ARM64, CS_MODE_LITTLE_ENDIAN, Cs

    try:
        replacement = (encode_branch(entry.site, entry.destination),)
    except ValueError:
        if (entry.site | entry.destination) & 3:
            raise
        replacement = _aarch64_absolute(entry.destination)
    displaced = tuple(read_word(entry.site + offset * 4) for offset in range(len(replacement)))
    resume = entry.site + 4 * len(displaced)
    if movable:
        continuation = _aarch64_absolute(resume)
    else:
        try:
            continuation = (encode_branch(entry.trampoline + 4 * len(displaced), resume),)
        except ValueError:
            continuation = _aarch64_absolute(resume)
    absolute = len(continuation) != 1
    decoder = Cs(CS_ARCH_ARM64, CS_MODE_LITTLE_ENDIAN)
    decoder.detail = absolute
    for index, word in enumerate(displaced):
        address = entry.site + index * 4
        instruction = next(decoder.disasm(struct.pack("<I", word), address), None)
        if instruction is None or not aarch64_displaced(word):
            raise ValueError(f"{entry.name}: unsupported displaced AArch64 word {word:#010x} at {address:#x}")
        if absolute:
            reads, writes = instruction.regs_access()
            if any(instruction.reg_name(reg) in ("w16", "x16") for reg in (*reads, *writes)):
                raise ValueError(f"{entry.name}: absolute continuation would clobber x16 used at {address:#x}")
    replay = (*displaced, *continuation)
    replay += (AARCH64_TRAP,) * (8 - len(replay))
    return displaced, replacement, struct.pack("<8I", *replay)
