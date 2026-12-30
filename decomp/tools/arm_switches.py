"""Bounded A32 switch dispatches; callers prove guard reachability and ownership."""
from dataclasses import dataclass


@dataclass(frozen=True)
class BoundedSwitch:
    guard: int  # First instruction of the required fallthrough-only guard sequence.
    targets: tuple[int, ...]
    table_words: tuple[int, ...]


def _immediate(word):
    rotate = ((word >> 8) & 15) * 2
    immediate = word & 255
    return ((immediate >> rotate) | (immediate << (32 - rotate))) & 0xffffffff


def _separated_mov_bound(compare_at, bound_register, read):
    # Only non-writeback stores and non-flag-setting immediate SUBs may separate MOV and CMP.
    for distance in range(1, 6):
        address = compare_at - distance * 4
        data = read(address, 4) if address >= 0 else None
        if data is None or len(data) != 4:
            return None
        word = int.from_bytes(data, "little")
        if word & 0xfffff000 == (0xe3a00000 | bound_register << 12):
            return address, _immediate(word)
        destination = (word >> 12) & 15
        source = (word >> 16) & 15
        if word & 0xfff00000 in (0xe5800000, 0xe5000000):
            if source == 15 or destination == 15:
                return None
        elif word & 0xfff00000 == 0xe2400000:
            if destination in (bound_register, 15) or source == 15:
                return None
        else:
            return None
    return None


def decode_switch(at, read, end, data):
    word = int.from_bytes(data, "little")
    if word & 0xfffffff0 not in (0x979ff100, 0x908ff100):
        return None
    guard = at - 4
    previous = read(guard, 4) if at >= 4 else None
    if previous is None:
        return None
    register = word & 15
    compare = int.from_bytes(previous, "little")
    if register >= 15:
        return None
    if compare & 0xfffff000 == (0xe3500000 | register << 16):
        limit = _immediate(compare)
    elif compare & 0xfffffff0 == (0xe1500000 | register << 16):
        bound_register = compare & 15
        if bound_register >= 15 or bound_register == register:
            return None
        definition = read(at - 8, 4) if at >= 8 else None
        if definition is None:
            return None
        definition = int.from_bytes(definition, "little")
        if definition & 0xfff0f000 == (0xe3000000 | bound_register << 12):
            limit = (definition & 0xfff) | ((definition >> 4) & 0xf000)
            guard = at - 8
        else:
            bound = _separated_mov_bound(at - 4, bound_register, read)
            if bound is None:
                return None
            guard, limit = bound
    else:
        return None
    start = at + 8
    size = (limit + 1) * 4
    if start + size > min(end, 2**32):
        return None
    table = read(start, size)
    if table is None:
        return None
    slots = tuple(range(start, start + size, 4))
    if word & 0xfffffff0 == 0x908ff100:
        return BoundedSwitch(guard, slots, ())
    targets = tuple(int.from_bytes(table[offset:offset + 4], "little")
                    for offset in range(0, size, 4))
    return BoundedSwitch(guard, targets, slots)
