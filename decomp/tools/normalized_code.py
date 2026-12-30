"""One ARM instruction as text that survives relocation and register choice.

General registers become R (sp, lr and pc stay), branch and call targets T,
literal-pool addresses A, stack offsets S and movw/movt immediates K. Two copies
of a function in different firmware then read the same.
"""

import re

REG = re.compile(r"\b(?:r1[0-2]|r[0-9]|sb|sl|fp|ip)\b")
VFP_S = re.compile(r"\bs(?:[12]?[0-9]|3[01])\b")
VFP_D = re.compile(r"\bd(?:[12]?[0-9]|3[01])\b")
SP_IMM = re.compile(r"sp, #-?(?:0x[0-9a-f]+|\d+)")
PC_MEM = re.compile(r"\[pc, #(-?(?:0x[0-9a-f]+|\d+))\]")
CONDS = ("eq", "ne", "hs", "lo", "mi", "pl", "vs", "vc", "hi", "ls", "ge", "lt", "gt", "le", "cs", "cc", "al")
LDR_WORD = re.compile(r"ldr(?:eq|ne|hs|lo|mi|pl|vs|vc|hi|ls|ge|lt|gt|le|cs|cc|al)?")
BRANCHES = {"b", "bl", "blx", "cbz", "cbnz"}


def strip_cond(mnemonic):
    m = mnemonic.split(".")[0]
    for c in CONDS:
        if m.endswith(c) and len(m) > len(c) and m[:-len(c)] in BRANCHES:
            return m[:-len(c)]
    return m


def is_address(value):
    return 0x40000 <= value < 0x10000000


def is_address_or_alias(value):
    """is_address, also accepting the 0x40000000 uncached alias.
    Cross-firmware matching: X70-generation firmwares load pointers that differ
    between images, so they must normalize to A rather than a constant."""
    return is_address(value) or is_address(value - 0x40000000)


def normalize(address, mnemonic, op_str, read, is_addr=is_address):
    base = strip_cond(mnemonic)
    if base in BRANCHES and op_str.startswith("#"):
        return f"{mnemonic} T"
    if base in ("movw", "movt"):
        return f"{mnemonic} {REG.sub('R', op_str.split(',')[0])}, K"
    m = PC_MEM.search(op_str)
    if m:
        target = (address + 8 + int(m.group(1), 0)) & ~3
        value = read(target, 4)
        if LDR_WORD.fullmatch(mnemonic) and value is not None:
            v = int.from_bytes(value, "little")
            cls = "A" if is_addr(v) else f"{v:#x}"
        else:
            cls = "P"
        op_str = PC_MEM.sub(f"[pc, ={cls}]", op_str)
    elif base in ("add", "sub", "adr") and "pc, #" in op_str:
        op_str = re.sub(r"pc, #-?(?:0x[0-9a-f]+|\d+)", "pc, P", op_str)
    elif base == "adr":
        op_str = re.sub(r"#-?(?:0x[0-9a-f]+|\d+)", "P", op_str)
    op_str = SP_IMM.sub("sp, S", op_str)
    op_str = REG.sub("R", op_str)
    op_str = VFP_S.sub("Fs", op_str)
    op_str = VFP_D.sub("Fd", op_str)
    return f"{mnemonic} {op_str}"


def disassemble(read, fn_ranges, md, is_addr=is_address):
    """List of (address, text or None) for one function; None is a break."""
    out = []
    for lo, hi in fn_ranges:
        code = read(lo, hi - lo)
        if code is None:
            return None
        insns = {}
        pos = 0
        while pos < len(code):
            got = False
            for address, size, mnemonic, op_str in md.disasm_lite(code[pos:], lo + pos):
                insns[address] = (mnemonic, op_str)
                pos = address + size - lo
                got = True
            if pos < len(code) and (not got or (lo + pos) not in insns):
                pos += 4  # undecodable word: leave it out (it becomes a break)
        pool = set()
        for address, (mnemonic, op_str) in insns.items():
            m = PC_MEM.search(op_str)
            if m and strip_cond(mnemonic).startswith(("ldr", "vldr")):
                target = (address + 8 + int(m.group(1), 0)) & ~3
                pool.update((target, target + 4))
            if LDR_WORD.fullmatch(mnemonic) and op_str.startswith("pc, [pc, r"):
                a = address + 8
                while lo <= a < hi:
                    w = read(a, 4)
                    if w is None or not (lo - 0x100000 <= int.from_bytes(w, "little") < hi + 0x100000):
                        break
                    pool.add(a)
                    a += 4
        for address in range(lo, hi, 4):
            if address in pool or address not in insns:
                out.append((address, None, 0, 0))
            else:
                mnemonic, op_str = insns[address]
                callee = konst = 0
                base = strip_cond(mnemonic)
                if base in ("bl", "blx") and op_str.startswith("#"):
                    callee = int(op_str[1:], 0)
                elif base in ("movw", "movt"):
                    konst = int(op_str.split("#")[-1], 0)
                elif LDR_WORD.fullmatch(mnemonic) and PC_MEM.search(op_str):
                    v = read((address + 8 + int(PC_MEM.search(op_str).group(1), 0)) & ~3, 4)
                    konst = int.from_bytes(v, "little") if v else 0
                out.append((address, normalize(address, mnemonic, op_str, read, is_addr), callee, konst))
        out.append((hi, None, 0, 0))
    return out
