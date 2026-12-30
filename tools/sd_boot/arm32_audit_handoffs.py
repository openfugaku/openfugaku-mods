"""Exact stock instruction handoffs for observational ARM32 instruction hooks.

This is audit evidence, never an execution/device model. The expected state is
computed before mod entry from the verified displaced stock instruction. A
handoff closes an activity only when every captured register and CPSR matches.
"""
from dataclasses import dataclass
import struct


@dataclass(frozen=True)
class Handoff:
    pc: int
    registers: tuple[int, ...]       # r0..r14, including SP and LR
    cpsr: int

    def matches(self, pc, registers, cpsr):
        return pc == self.pc and tuple(registers) == self.registers and cpsr == self.cpsr


def stock_handoff(address, word, registers, cpsr, read):
    """Unconditional B/BL or LDMIA sp!,{...,pc}; other shapes stay conservative.

    Thumb return targets and exception-return variants are deliberately not
    inferred. `read` observes the original native frame before the hook runs.
    """
    expected = list(registers)
    if len(expected) != 15:
        raise ValueError('handoff requires r0..r14')
    if word & 0xfe000000 == 0xea000000:
        offset = word & 0xffffff
        if offset & 0x800000:
            offset -= 1 << 24
        target = (address + 8 + 4 * offset) & 0xffffffff
        if word & 0x01000000:
            expected[14] = address + 4
        return Handoff(target, tuple(expected), cpsr)
    mask = word & 0xffff
    if word & 0xffff0000 == 0xe8bd0000 and mask & 0x8000 and not mask & 0x2000:
        count = mask.bit_count()
        data = read(expected[13], count * 4)
        if len(data) != count * 4:
            raise ValueError('incomplete native return frame')
        values = iter(struct.unpack('<' + 'I' * count, data))
        target = None
        for register in range(16):
            if mask & (1 << register):
                value = next(values)
                if register == 15:
                    target = value
                else:
                    expected[register] = value
        if target & 1:
            return None
        expected[13] += count * 4
        return Handoff(target, tuple(expected), cpsr)
    return None
