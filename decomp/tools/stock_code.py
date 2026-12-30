"""Read stock firmware bytes: mapped sections, body hashes and the A32
instructions that load an address. Works on (address, bytes) sections alone;
which firmware they come from is the caller's business."""
import hashlib
import re


class SymbolError(ValueError):
    pass


def digest(data):
    return hashlib.sha256(data).hexdigest()


def reader(images):
    images = sorted(images)
    for (base, data), (following, _) in zip(images, images[1:]):
        if base + len(data) > following:
            raise SymbolError('overlapping stock sections require separate unit readers')
    def read(address, size):
        for base, data in images:
            if base <= address and address + size <= base + len(data):
                return data[address-base:address-base+size]
        raise SymbolError(f'unmapped stock bytes {address:#x}+{size:#x}')
    return read


def range_hash(read, ranges):
    return digest(b''.join(read(a, b-a) for a, b in ranges))


def instruction(read, address):
    import capstone
    # One decoder per process; constructing it per word dominates large maps.
    if not hasattr(instruction, "decoder"):
        instruction.decoder = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_ARM)
    insns = list(instruction.decoder.disasm(read(address, 4), address))
    if len(insns) != 1 or insns[0].size != 4:
        raise SymbolError(f'not an A32 instruction at {address:#x}')
    return insns[0]


def literal(read, address):
    """Only A32 LDR register,[PC,#imm], including zero displacement."""
    i = instruction(read, address)
    m = re.fullmatch(r'(\w+), \[pc(?:, #(-?(?:0x[0-9a-f]+|\d+)))?\]', i.op_str)
    if not re.fullmatch(r'ldr(?:eq|ne|hs|lo|mi|pl|vs|vc|hi|ls|ge|lt|gt|le)?', i.mnemonic) or not m:
        return None
    pool = address + 8 + int(m.group(2) or '0', 0)
    if pool % 4:
        return None
    return i.mnemonic, m.group(1), pool, int.from_bytes(read(pool, 4), 'little')


def mov_pointer(read, address):
    """Adjacent A32 MOVW/MOVT, same register and condition, exact 32-bit value.

    No intervening instruction, arithmetic, partial value or PC destination.
    The tuple's third element is the high instruction, not a literal pool.
    """
    low = int.from_bytes(read(address, 4), 'little')
    if low & 0x0ff00000 != 0x03000000 or low >> 28 == 15:
        return None
    high = int.from_bytes(read(address+4, 4), 'little')
    if high & 0x0ff00000 != 0x03400000 or (low ^ high) & 0xf000f000:
        return None
    register = (low >> 12) & 15
    if register == 15:
        return None
    def immediate(word):
        return (word & 0xfff) | ((word >> 4) & 0xf000)
    return ('mov-pair-'+str(low >> 28), str(register), address+4,
            immediate(low) | immediate(high) << 16)
