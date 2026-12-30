"""Calls an ARM32 function reaches when some of its arguments are known.

Constant propagation over the function's frozen body, never execution: the
known entry registers fold every compare and inline ``LDRLS pc`` switch they
decide, and every other branch takes both edges. Values are 32-bit constants
or addresses in the function's own frame. Frame words the function stores
through ``sp``/``fp`` keep their values, except words a call or an untracked
store may reach: those at or above the lowest frame address that ever escapes
in ``r0``-``r3`` at a call or in a stored register. An instruction this model
cannot follow (a computed PC other than a checked inline switch, a fall-through
out of the body) refuses.
"""
from dataclasses import dataclass

from capstone import arm_const as arm

from . import inline_switch

MASK = 0xffffffff
CALL_CLOBBERS = ('r0', 'r1', 'r2', 'r3', 'r12', 'lr')
STEP_LIMIT = 200000


@dataclass(frozen=True)
class Frame:
    """An address in the analyzed function's frame, as an offset from ``sp`` at entry."""
    offset: int


@dataclass(frozen=True)
class ReachedCall:
    site: int
    target: int
    registers: dict          # r0-r3 constants (or Frame addresses) known at the call
    decision: int | None     # last conditional branch or switch decided, the same on every path here


_REGISTER_NAMES = {arm.ARM_REG_R11: 'fp', arm.ARM_REG_R12: 'r12', arm.ARM_REG_R13: 'sp',
                   arm.ARM_REG_R14: 'lr', arm.ARM_REG_R15: 'pc', arm.ARM_REG_R9: 'r9', arm.ARM_REG_R10: 'r10'}


def _name(ins, reg):
    return _REGISTER_NAMES.get(reg) or ins.reg_name(reg)


def _condition(cc, flags):
    """Truth of an ARM condition code from (N, Z, C, V) bits; None when a needed bit is unknown."""
    if cc in (arm.ARM_CC_AL, arm.ARM_CC_INVALID):
        return True
    n, z, c, v = flags or (None, None, None, None)

    def known(*bits):
        return all(bit is not None for bit in bits)
    table = {
        arm.ARM_CC_EQ: ((z,), lambda: z), arm.ARM_CC_NE: ((z,), lambda: not z),
        arm.ARM_CC_HS: ((c,), lambda: c), arm.ARM_CC_LO: ((c,), lambda: not c),
        arm.ARM_CC_MI: ((n,), lambda: n), arm.ARM_CC_PL: ((n,), lambda: not n),
        arm.ARM_CC_VS: ((v,), lambda: v), arm.ARM_CC_VC: ((v,), lambda: not v),
        arm.ARM_CC_HI: ((c, z), lambda: c and not z), arm.ARM_CC_LS: ((c, z), lambda: not c or z),
        arm.ARM_CC_GE: ((n, v), lambda: n == v), arm.ARM_CC_LT: ((n, v), lambda: n != v),
        arm.ARM_CC_GT: ((z, n, v), lambda: not z and n == v), arm.ARM_CC_LE: ((z, n, v), lambda: z or n != v),
    }
    bits, test = table[cc]
    return bool(test()) if known(*bits) else None


def _compare(left, right, add=False):
    """NZCV of CMP (or CMN) on two known 32-bit values."""
    result = (left + right if add else left - right) & MASK
    carry = left + right > MASK if add else left >= right
    if add:
        overflow = (~(left ^ right) & (left ^ result)) >> 31 & 1
    else:
        overflow = ((left ^ right) & (left ^ result)) >> 31 & 1
    return (bool(result >> 31), result == 0, bool(carry), bool(overflow))


class _State:
    __slots__ = ('registers', 'frame', 'flags', 'decision')

    def __init__(self, registers, frame, flags, decision):
        self.registers, self.frame, self.flags, self.decision = registers, frame, flags, decision

    def copy(self):
        return _State(dict(self.registers), dict(self.frame), self.flags, self.decision)

    def join(self, other):
        """Merge another incoming state; True when this state lost knowledge."""
        registers = {k: v for k, v in self.registers.items() if other.registers.get(k) == v}
        frame = {k: v for k, v in self.frame.items() if other.frame.get(k) == v}
        flags = self.flags if self.flags == other.flags else None
        decision = self.decision if self.decision == other.decision else None
        changed = (registers != self.registers or frame != self.frame
                   or flags != self.flags or decision != self.decision)
        self.registers, self.frame, self.flags, self.decision = registers, frame, flags, decision
        return changed


class _Analysis:
    def __init__(self, view, entry, arguments, targets, escaped):
        self.view, self.entry, self.targets = view, entry, frozenset(targets)
        self.arguments = dict(arguments)
        self.ranges = view.function_ranges(entry)
        self.escaped = escaped          # lowest escaped frame offset, or None
        self.escapes = set()
        self.reached = {}
        self.code = {}
        self.switches = {}
        self.leaders = {entry}
        for lo, hi in self.ranges:
            for ins in view.decoder.disasm(view.read(lo, hi - lo), lo):
                self.code[ins.address] = ins
        for ins in self.code.values():
            if ins.mnemonic.startswith('b') and ins.id in (arm.ARM_INS_B,) and ins.operands[0].type == arm.ARM_OP_IMM:
                self.leaders.update((ins.operands[0].imm, ins.address + 4))
            elif self._writes_pc(ins) and ins.mnemonic.startswith('ldr') and ins.cc == arm.ARM_CC_LS:
                switch = inline_switch.verify(view, ins.address)
                self.switches[ins.address] = switch
                self.leaders.update(switch['case_targets'])
                self.leaders.add(switch['default_target'])

    @staticmethod
    def _writes_pc(ins):
        return ins.id not in (arm.ARM_INS_BL, arm.ARM_INS_BLX) and arm.ARM_REG_PC in ins.regs_access()[1]

    def inside(self, address):
        return any(lo <= address < hi for lo, hi in self.ranges)

    # -- values

    def value(self, state, ins, operand):
        if operand.type == arm.ARM_OP_IMM:
            return operand.imm & MASK
        if operand.type != arm.ARM_OP_REG:
            return None
        name = _name(ins, operand.reg)
        if name == 'pc':
            return (ins.address + 8) & MASK
        value = state.registers.get(name)
        shift = operand.shift
        if value is None or shift.type == 0:
            return value
        if not isinstance(value, int) or shift.type not in (arm.ARM_SFT_LSL, arm.ARM_SFT_LSR, arm.ARM_SFT_ASR):
            return None
        if shift.type == arm.ARM_SFT_LSL:
            return value << shift.value & MASK
        if shift.type == arm.ARM_SFT_LSR:
            return value >> shift.value
        signed = value - (1 << 32) if value >> 31 else value
        return signed >> shift.value & MASK

    def address(self, state, ins, operand):
        """(frame offset or absolute address, or None) of a memory operand without index registers."""
        mem = operand.mem
        if mem.index:
            return None
        base = _name(ins, mem.base)
        disp = -mem.disp if operand.subtracted and mem.disp > 0 else mem.disp
        if getattr(ins, 'post_index', False):
            disp = 0
        if base == 'pc':
            return (ins.address + 8 + disp) & MASK
        value = state.registers.get(base)
        if isinstance(value, Frame):
            return Frame(value.offset + disp)
        if isinstance(value, int):
            return (value + disp) & MASK
        return None

    def kill_frame(self, state, low=None, high=None):
        """Forget frame words overlapping [low, high), or every word a call may reach."""
        if low is None:
            if self.escaped is None:
                return
            state.frame = {k: v for k, v in state.frame.items() if k + 4 <= self.escaped}
            return
        state.frame = {k: v for k, v in state.frame.items() if k + 4 <= low or k >= high}

    def kill_untracked(self, state, base):
        """Forget what a store at an unresolved address through ``base`` may overwrite."""
        if base in ('sp', 'fp') or isinstance(state.registers.get(base), Frame):
            state.frame = {}
        else:
            self.kill_frame(state)

    def escape(self, value):
        if isinstance(value, Frame):
            self.escapes.add(value.offset)

    # -- instructions

    def step(self, state, ins):
        """Apply one instruction; return successor addresses with their states."""
        cc = _condition(ins.cc, state.flags)
        conditional = ins.cc not in (arm.ARM_CC_AL, arm.ARM_CC_INVALID)
        if conditional and cc is not None and (ins.id == arm.ARM_INS_B or ins.address in self.switches):
            state.decision = ins.address
        if cc is False:
            return [(ins.address + 4, state)]
        if cc is None and not self._writes_pc(ins):
            taken = state.copy()
            self.apply(taken, ins)
            state.join(taken)
            return [(ins.address + 4, state)]
        mnemonic = ins.mnemonic[:-2] if ins.cc not in (arm.ARM_CC_AL, arm.ARM_CC_INVALID) else ins.mnemonic
        if ins.id == arm.ARM_INS_B:
            target = ins.operands[0].imm
            if cc is True:
                return [(target, state)] if self.inside(target) else []
            other = state.copy()
            return [(target, state)] * self.inside(target) + [(ins.address + 4, other)]
        if ins.address in self.switches:
            return self.switch(state, ins, cc)
        if self._writes_pc(ins):
            # Returns (POP/LDM with pc, BX lr) and tail calls end the path.
            if mnemonic in ('pop', 'ldm', 'bx') and (mnemonic != 'bx' or _name(ins, ins.operands[0].reg) == 'lr'):
                if cc is None:
                    return [(ins.address + 4, state)]
                return []
            raise ValueError(f'Unfollowed PC write at {ins.address:#x}: {ins.mnemonic} {ins.op_str}')
        self.apply(state, ins)
        return [(ins.address + 4, state)]

    def switch(self, state, ins, cc):
        switch = self.switches[ins.address]
        index = state.registers.get(switch['index_register'])
        if cc is False:
            return [(switch['default_target'], state)]
        if cc is True and isinstance(index, int):
            return [(self.view.words(switch['table']['address'] + index * 4, 1)[0], state)]
        if cc is True:
            targets = switch['case_targets']
        else:
            targets = switch['case_targets'] + [switch['default_target']]
        return [(target, state.copy()) for target in targets]

    def apply(self, state, ins):
        registers, mnemonic = state.registers, ins.mnemonic
        if ins.cc not in (arm.ARM_CC_AL, arm.ARM_CC_INVALID):
            mnemonic = mnemonic[:-2]
        ops = ins.operands
        written = [_name(ins, reg) for reg in ins.regs_access()[1]]
        flags = state.flags
        result = None
        if ins.id in (arm.ARM_INS_BL, arm.ARM_INS_BLX):
            target = ops[0].imm if ops[0].type == arm.ARM_OP_IMM else None
            arguments = {r: registers[r] for r in ('r0', 'r1', 'r2', 'r3') if r in registers}
            for value in arguments.values():
                self.escape(value)
            if target in self.targets:
                self.reached.setdefault(ins.address, []).append(
                    ReachedCall(ins.address, target, arguments, state.decision))
            for register in CALL_CLOBBERS:
                registers.pop(register, None)
            self.kill_frame(state)
            state.flags = None
            return
        if mnemonic in ('cmp', 'cmn', 'tst', 'teq'):
            left, right = self.value(state, ins, ops[0]), self.value(state, ins, ops[1])
            if isinstance(left, int) and isinstance(right, int):
                if mnemonic in ('cmp', 'cmn'):
                    state.flags = _compare(left, right, mnemonic == 'cmn')
                else:
                    value = left & right if mnemonic == 'tst' else left ^ right
                    old = flags or (None, None, None, None)
                    state.flags = (bool(value >> 31), value == 0, old[2] if ops[1].type == arm.ARM_OP_IMM else None,
                                   old[3])
            else:
                state.flags = None
            return
        if mnemonic.startswith(('str', 'stm', 'push')):
            self.store(state, ins, mnemonic)
            return
        if mnemonic.startswith(('ldr', 'ldm', 'pop')) and ops and ops[-1].type == arm.ARM_OP_MEM:
            result = self.load(state, ins, mnemonic)
        elif mnemonic in ('mov', 'mvn', 'movw') and len(ops) == 2:
            result = self.value(state, ins, ops[1])
            if mnemonic == 'mvn':
                result = ~result & MASK if isinstance(result, int) else None
        elif mnemonic == 'movt' and len(ops) == 2:
            low = registers.get(_name(ins, ops[0].reg))
            result = (low & 0xffff | ops[1].imm << 16) if isinstance(low, int) else None
        elif mnemonic in ('add', 'sub', 'rsb') and len(ops) in (2, 3):
            left = self.value(state, ins, ops[-2] if len(ops) == 3 else ops[0])
            right = self.value(state, ins, ops[-1])
            if mnemonic == 'rsb':
                left, right = right, left
            if isinstance(left, Frame) and isinstance(right, int):
                delta = right - (1 << 32) if right >> 31 else right
                result = Frame(left.offset + (delta if mnemonic == 'add' else -delta))
            elif isinstance(left, int) and isinstance(right, int):
                result = (left + right if mnemonic == 'add' else left - right) & MASK
        elif mnemonic in ('and', 'orr', 'eor', 'bic', 'lsl', 'lsr', 'asr') and len(ops) in (2, 3):
            left = self.value(state, ins, ops[-2] if len(ops) == 3 else ops[0])
            right = self.value(state, ins, ops[-1])
            if isinstance(left, int) and isinstance(right, int):
                result = {'and': lambda: left & right, 'orr': lambda: left | right,
                          'eor': lambda: left ^ right, 'bic': lambda: left & ~right & MASK,
                          'lsl': lambda: left << (right & 0xff) & MASK if right & 0xff < 32 else 0,
                          'lsr': lambda: left >> (right & 0xff) if right & 0xff < 32 else 0,
                          'asr': lambda: ((left - (1 << 32) if left >> 31 else left) >> min(right & 0xff, 31)) & MASK,
                          }[mnemonic]()
        elif mnemonic in ('uxtb', 'uxth', 'sxtb', 'sxth') and len(ops) == 2 and not ops[1].shift.value:
            value = self.value(state, ins, ops[1])
            if isinstance(value, int):
                bits = 8 if mnemonic.endswith('b') else 16
                result = value & ((1 << bits) - 1)
                if mnemonic.startswith('s') and result >> (bits - 1):
                    result = (result - (1 << bits)) & MASK
        for register in written:
            registers.pop(register, None)
        if ins.update_flags:
            state.flags = None
        if result is not None and ops and ops[0].type == arm.ARM_OP_REG:
            destination = _name(ins, ops[0].reg)
            if destination == 'pc':
                raise ValueError(f'Unfollowed PC write at {ins.address:#x}')
            registers[destination] = result

    def load(self, state, ins, mnemonic):
        if mnemonic in ('ldm', 'pop') or not mnemonic.startswith('ldr'):
            return None
        address = self.address(state, ins, ins.operands[-1])
        width = 1 if mnemonic in ('ldrb', 'ldrsb') else 2 if mnemonic in ('ldrh', 'ldrsh') else 4
        if mnemonic not in ('ldr', 'ldrb', 'ldrh', 'ldrsb', 'ldrsh'):
            return None
        if isinstance(address, Frame):
            if width == 4:
                return state.frame.get(address.offset)
            return None
        if isinstance(address, int) and width == 4 and _name(ins, ins.operands[-1].mem.base) == 'pc':
            try:
                return self.view.words(address, 1)[0]
            except ValueError:
                return None
        return None

    def store(self, state, ins, mnemonic):
        ops = ins.operands
        registers = state.registers
        if mnemonic in ('push', 'stmdb', 'stm', 'stmia', 'stmib', 'stmda'):
            base, listed = ('sp', ops) if mnemonic == 'push' else (_name(ins, ops[0].reg), ops[1:])
            for op in listed:
                self.escape(registers.get(_name(ins, op.reg)))
            # Only a full-descending push on the tracked sp keeps the frame model.
            sp = registers.get('sp')
            if (base == 'sp' and isinstance(sp, Frame)
                    and (mnemonic == 'push' or (mnemonic == 'stmdb' and ins.writeback))):
                low = sp.offset - 4 * len(listed)
                self.kill_frame(state, low, sp.offset)
                registers['sp'] = Frame(low)
                return
            self.kill_untracked(state, base)
            for register in (_name(ins, reg) for reg in ins.regs_access()[1]):
                registers.pop(register, None)
            return
        width = (1 if mnemonic == 'strb' else 2 if mnemonic == 'strh' else 8 if mnemonic == 'strd'
                 else 4 if mnemonic == 'str' else None)
        value = self.value(state, ins, ops[0])
        self.escape(value)
        if mnemonic == 'strd':
            self.escape(self.value(state, ins, ops[1]))
        address = self.address(state, ins, ops[-1]) if width else None
        if isinstance(address, Frame):
            self.kill_frame(state, address.offset, address.offset + width)
            if width == 4 and value is not None:
                state.frame[address.offset] = value
        else:
            self.kill_untracked(state, _name(ins, ops[-1].mem.base))
        for register in (_name(ins, reg) for reg in ins.regs_access()[1]):
            registers.pop(register, None)

    def run(self):
        start = _State({'sp': Frame(0), **self.arguments}, {}, None, None)
        states = {self.entry: start}
        work = [self.entry]
        steps = 0
        while work:
            address = work.pop()
            state = states[address].copy()
            while True:
                steps += 1
                if steps > STEP_LIMIT:
                    raise ValueError(f'Known-argument propagation exceeds {STEP_LIMIT} steps')
                ins = self.code.get(address)
                if ins is None:
                    raise ValueError(f'Path leaves the function body at {address:#x}')
                successors = self.step(state, ins)
                following = [item for item in successors if item[0] == ins.address + 4
                             and item[0] not in self.leaders]
                for target, successor in successors:
                    if target == ins.address + 4 and target not in self.leaders:
                        continue
                    if target in states:
                        if states[target].join(successor):
                            work.append(target)
                    else:
                        states[target] = successor.copy()
                        work.append(target)
                if not following:
                    break
                address, state = following[0]
        return self.reached


def reached_calls(view, entry, arguments, targets):
    """Direct calls to ``targets`` reachable from ``entry`` with the known entry registers.

    ``arguments`` maps entry registers (``r0``-``r3``) to constants. Returns
    {site: ReachedCall} with the r0-r3 values that hold on every path to the
    site and the last branch or switch the known arguments decided on all of
    them.
    """
    escaped = None
    while True:
        analysis = _Analysis(view, entry, arguments, targets, escaped)
        reached = analysis.run()
        lowest = min(analysis.escapes, default=None)
        if lowest == escaped or (lowest is not None and escaped is not None and lowest >= escaped):
            break
        escaped = lowest
    result = {}
    for site, calls in reached.items():
        first = calls[0]
        registers = {k: v for k, v in first.registers.items() if all(c.registers.get(k) == v for c in calls)}
        decisions = {c.decision for c in calls}
        result[site] = ReachedCall(site, first.target, registers, decisions.pop() if len(decisions) == 1 else None)
    return result
