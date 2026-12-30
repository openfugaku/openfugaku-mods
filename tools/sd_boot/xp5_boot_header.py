"""Locate the AArch64 setup prefix and its stock RAM-zero continuation.

The update supplies code and link relationships. SD filenames, ROM parsing and
file-loading order are explicit candidate assumptions, not observed behavior.
"""
import struct

from .image import extent, sha


def locate(data, bias, reset_at):
    from capstone import Cs, CS_ARCH_ARM64, CS_MODE_ARM
    from capstone.arm64 import ARM64_OP_IMM

    prefix = extent(data, bias, reset_at - bias)
    if struct.unpack('<4I', extent(prefix, 0, 16)) != (0xffffffff, 0, 0xaaaaaaaa, 0x55555555):
        raise ValueError('XP5 setup prefix signature differs')
    size_field, count = struct.unpack('<2I', extent(prefix, 0x10, 8))
    length, flags = size_field & 0x3fffffff, size_field & 0xc0000000
    if (flags not in (0, 0x40000000) or length & 31 or not 0x100 <= length <= len(prefix) - 0x800
            or not 0 < count <= (0x800 - 0x18) // 8):
        raise ValueError('XP5 setup length/flags or register count differs')
    writes = [dict(address=a, value=v) for a, v in
              struct.iter_unpack('<II', extent(prefix, 0x18, count * 8))]
    if any(not 0xf0000000 <= row['address'] < 0xfffff000 for row in writes):
        raise ValueError('XP5 initial register table contains an invalid address')

    md = Cs(CS_ARCH_ARM64, CS_MODE_ARM)
    md.detail = True
    md.skipdata = True
    ins = {i.address: i for i in md.disasm(prefix, 0)}

    def sequence(at, wanted):
        return all((i := ins.get(at + 4*n)) is not None
                   and (i.mnemonic, i.op_str) == pair for n, pair in enumerate(wanted))

    def block(at, size):
        raw = extent(prefix, at, size)
        return dict(offset=at, size=size, sha256=sha(raw), instructions=raw.hex())

    def veneer_target(at, runtime):
        decoded = list(md.disasm(extent(prefix, at, 16), runtime))
        if (len(decoded) != 4 or decoded[0].mnemonic != 'adrp'
                or decoded[0].op_str.split(',')[0] != 'x16'
                or decoded[1].mnemonic != 'add'
                or not decoded[1].op_str.startswith('x16, x16, #')
                or decoded[1].operands[2].type != ARM64_OP_IMM
                or decoded[1].operands[2].shift.value
                or not 0 <= decoded[1].operands[2].imm < 0x1000
                or [(i.mnemonic, i.op_str) for i in decoded[2:]] != [('br', 'x16'), ('udf', '#0')]):
            raise ValueError('XP5 setup entry veneer grammar differs')
        return (decoded[0].operands[1].imm + decoded[1].operands[2].imm) & 0xffffffffffffffff

    bootstrap = 0x800
    if sequence(bootstrap, [('b', '#0x850'), ('nop', '')]):
        # This family uses three veneers before the common bootstrap.
        for at in (0x808, 0x818, 0x828):
            veneer_target(at, at)
        bootstrap = 0x850
    if not sequence(bootstrap, [
        ('msr', 'daifset, #3'), ('msr', 'spsel, #0'), ('mrs', 'x0, mpidr_el1'),
        ('and', 'x0, x0, #0xff'), ('cmp', 'x0, xzr'), ('b.ne', f'#{bootstrap+40:#x}')
    ]) or not sequence(bootstrap+28, [
        ('add', 'x1, x1, #4, lsl #12'), ('mov', 'sp, x1')
    ]) or not sequence(bootstrap+40, [('ldr', f'x30, #{bootstrap+48:#x}'), ('ret', '')]):
        raise ValueError('XP5 setup core/stack/continuation bootstrap differs')
    stack = ins[bootstrap+24]
    setup_call = ins[bootstrap+36]
    if (stack.mnemonic != 'adr' or stack.op_str.split(',')[0] != 'x1'
            or setup_call.mnemonic != 'bl' or not bootstrap+56 <= setup_call.operands[0].imm < 0x800+length):
        raise ValueError('XP5 setup stack or initialization call differs')
    setup_entry = setup_call.operands[0].imm
    if not sequence(setup_entry, [('stp', 'x29, x30, [sp, #-0x70]!'), ('mov', 'x29, sp')]):
        raise ValueError('XP5 setup initialization prologue differs')

    # The RAM-zero tail is not the complete setup path: initialization first
    # submits a flash-to-RAM reset transfer through a stack descriptor.
    reset_copies = []
    for at in range(setup_entry, min(setup_entry + 0x1000, len(prefix) - 128), 4):
        if not sequence(at, [
            ('mov', 'w0, #0x3f'), ('str', 'w0, [sp, #0x50]'),
            ('mov', 'w0, #3'), ('str', 'w0, [sp, #0x54]'),
            ('mov', 'w0, #0x10'), ('str', 'w0, [sp, #0x58]'),
            ('mov', 'w0, #1'), ('str', 'w0, [sp, #0x5c]'), ('str', 'w0, [sp, #0x60]')
        ]):
            continue
        def constant(pos):
            """Value of a `mov w0, #imm` with optional `movk w0, #imm, lsl #16`, and the next address."""
            first = ins.get(pos)
            if (first is None or first.mnemonic != 'mov' or first.op_str.split(',')[0] != 'w0'
                    or first.operands[1].type != ARM64_OP_IMM):
                return None
            value, pos = first.operands[1].imm & 0xffffffff, pos + 4
            second = ins.get(pos)
            if (second is not None and second.mnemonic == 'movk' and second.op_str.split(',')[0] == 'w0'
                    and second.operands[1].type == ARM64_OP_IMM and second.operands[1].shift.value == 16):
                value, pos = (value & 0xffff) | (second.operands[1].imm << 16), pos + 4
            return value, pos
        source = constant(at + 36)
        if source is None or source[0] != 0xf0000000 + reset_at - bias:
            continue
        if not sequence(source[1], [('str', 'w0, [sp, #0x64]'), ('str', 'wzr, [sp, #0x68]')]):
            continue
        length_at = constant(source[1] + 8)
        if length_at is None or not 0 < length_at[0] <= 0x20000 or length_at[0] % 8:
            continue
        size = length_at[0]
        if not sequence(length_at[1], [('str', 'w0, [sp, #0x6c]'), ('mov', 'w1, #0'), ('mov', 'w0, #7')]):
            continue
        prepare, branch = ins.get(length_at[1] + 12), ins.get(length_at[1] + 16)
        if (prepare is None or prepare.mnemonic != 'bl' or branch is None
                or branch.mnemonic != 'cbz' or branch.op_str.split(',')[0] != 'w0'):
            continue
        enable = branch.operands[1].imm
        if not branch.address + 4 <= enable <= branch.address + 28 or not sequence(enable, [('mov', 'w1, #0'), ('mov', 'w0, #7')]):
            continue
        enable_call, error, submit = (ins.get(enable + offset) for offset in (8, 12, 24))
        if (enable_call is None or enable_call.mnemonic != 'bl' or error is None
                or error.mnemonic != 'cbnz' or error.op_str.split(',')[0] != 'w0'
                or not sequence(enable + 16, [('add', 'x1, sp, #0x50'), ('mov', 'w0, #7')])
                or submit is None or submit.mnemonic != 'bl'):
            continue
        # Pin bounded instruction spans without embedding a large binary body.
        end = submit.address + 4
        reset_copies.append(dict(source_address=0xf0000000 + reset_at - bias,
            destination=0, size=size, channel=7, descriptor_stack_offset=0x50,
            submit_call=submit.address, submit_target=submit.operands[0].imm,
            offset=at, proof_size=end-at, sha256=sha(extent(prefix, at, end-at))))
    if len(reset_copies) != 1:
        raise ValueError('No unique XP5 setup reset-transfer descriptor and submission')
    reset_copy = reset_copies[0]
    continuation = struct.unpack('<Q', extent(prefix, bootstrap+48, 8))[0]

    tails = []
    for at in ins:
        if sequence(at, [
            ('mrs', 'x0, mpidr_el1'), ('and', 'x0, x0, #0xff'), ('cmp', 'x0, xzr'),
            ('b.ne', f'#{at+20:#x}'), ('b', f'#{at+24:#x}'), ('bl', f'#{at+36:#x}'),
            ('ldr', f'x30, #{at+48:#x}'), ('isb', ''), ('ret', ''), ('wfi', ''), ('ret', '')
        ]) and struct.unpack('<Q', extent(prefix, at+48, 8))[0] == 0:
            tails.append(at)
    if len(tails) != 1:
        raise ValueError('No unique XP5 core-wait continuation branching to RAM zero')
    tail = tails[0]
    sram_base, flash_base = continuation - (tail - 0x800), continuation - tail
    if not sram_base & 0xfff and 0xff000000 <= sram_base < 0xffff0000 and tail+56 <= 0x800+length:
        link = dict(space='copied-setup', setup_base=sram_base,
                    prefix_address_bias=sram_base-0x800,
                    stack_top=sram_base+stack.operands[1].imm+0x4000-0x800,
                    basis='Bootstrap literal targets the unique continuation inside the declared setup interval')
    elif not flash_base & 0xfffff and 0xf0000000 <= flash_base < 0xf8000000 and 0x800+length <= tail:
        # The flash continuation alone does not locate the copied setup. Its
        # reciprocal veneers do: two independently linked flash calls target
        # unique word-access leaves within the declared copied interval.
        if bootstrap != 0x850 or not sequence(tail+0x38, [('b', f'#{tail+0x70:#x}'), ('nop', '')]):
            raise ValueError('XP5 flash/SRAM veneer placement grammar differs')
        back, bases = [], []
        for relative, wanted in ((0x40, [('ldr', 'w0, [x0]'), ('ret', '')]),
                                 (0x50, [('str', 'w1, [x0]'), ('ret', '')])):
            leaves = [at for at in range(0x800, 0x800+length-7, 4) if sequence(at, wanted)]
            if len(leaves) != 1:
                raise ValueError('XP5 flash/SRAM veneer placement lacks a unique word-access leaf')
            at = tail + relative
            target = veneer_target(at, flash_base+at)
            bases.append(target - (leaves[0]-0x800))
            back.append(dict(**block(at, 16), target_address=target, target_offset=leaves[0]))
        if (len(set(bases)) != 1 or bases[0] & 0xfff
                or not 0xff000000 <= bases[0] < 0xffff0000):
            raise ValueError('XP5 flash/SRAM veneer placement disagrees between word-access leaves')
        setup_base = bases[0]
        forward = []
        for at, relative in ((0x808, 0xa4), (0x818, 0x74), (0x828, 0xd4)):
            target_offset = tail + relative
            target = veneer_target(at, setup_base+at-0x800)
            if target != flash_base+target_offset:
                raise ValueError('XP5 flash/SRAM veneer placement does not round trip')
            forward.append(dict(**block(at, 16), target_address=target, target_offset=target_offset))
        # Check the three destinations, including their links back to the two
        # SRAM leaves, rather than accepting arbitrary cross-address branches.
        for relative, operation in ((0x74, 'orr'), (0xa4, 'bic')):
            if not sequence(tail+relative, [
                ('stp', 'x29, x30, [sp, #-0x20]!'), ('mov', 'x29, sp'),
                ('stp', 'x19, x20, [sp, #0x10]'), ('mov', 'x19, x0'), ('mov', 'w20, w1'),
                ('bl', f'#{tail+0x40:#x}'), (operation, 'w1, w0, w20'), ('mov', 'x0, x19'),
                ('bl', f'#{tail+0x50:#x}'), ('ldp', 'x19, x20, [sp, #0x10]'),
                ('ldp', 'x29, x30, [sp], #0x20'), ('ret', '')]):
                raise ValueError('XP5 flash/SRAM veneer placement destination differs')
        if not sequence(tail+0xd4, [
            ('stp', 'x29, x30, [sp, #-0x10]!'), ('mov', 'x29, sp'),
            ('bl', f'#{tail+0x40:#x}'), ('ldp', 'x29, x30, [sp], #0x10'), ('ret', '')]):
            raise ValueError('XP5 flash/SRAM veneer placement read destination differs')
        link = dict(space='flash', flash_aperture=flash_base,
                    setup_base=setup_base, prefix_address_bias=setup_base-0x800,
                    stack_top=setup_base+stack.operands[1].imm+0x4000-0x800,
                    setup_placement=dict(
                        basis='Unique word-access leaves and reciprocal SRAM/flash veneers agree',
                        entry_veneers=forward, return_veneers=back),
                    basis='Bootstrap literal targets the unique continuation beyond the declared setup interval in flash')
    else:
        raise ValueError('XP5 continuation literal does not establish a supported setup/flash link')
    active = max(n for n, byte in enumerate(prefix) if byte != 255) + 1
    limits = [
        'XP5 SD filenames ffsys.bin/ffboot.bin are assumed from preceding families; no XP5 ROM parser is supplied',
        'ROM header-field semantics, SRAM mapping, DDR setup order and payload loading order are unobserved',
        'The complete allocated stock prefix is preserved; the low length field is not treated as an SD file length',
        'Continuation branches to RAM zero but does not read an SD file or copy the reset image itself',
        'Setup initialization submits a stock flash-to-RAM reset copy before that continuation; its interaction with SD payload loading is unresolved',
        'Physical SD boot activation and a continuous cold boot are unverified',
    ]
    if link['space'] == 'flash':
        limits.append('Setup returns to an internal-flash continuation; stock flash must remain available')
    else:
        limits.append('Copied-setup placement is inferred from the continuation literal, not observed ROM behavior')
    return dict(architecture='aarch64', dat_offset=bias, slot_size=len(prefix),
                slot_sha256=sha(prefix), active_size=active, active_sha256=sha(prefix[:active]),
                initial_register_writes=dict(offset=0x18, count=count, rows=writes,
                    widths='ROM write widths are unresolved; original table bytes retained'),
                setup_length_field=dict(offset=0x10, raw=size_field, low_length=length, flags=flags,
                    semantics='Copy/code extent interpretation is inferred, not ROM validated'),
                bootstrap=dict(entry_offset=0x800, setup_entry=setup_entry,
                    stack_adr_offset=stack.operands[1].imm, stack_add=0x4000,
                    **block(bootstrap, 56)),
                setup_reset_copy=reset_copy,
                continuation=dict(address=continuation, entry=0, link=link, **block(tail, 56)),
                limits=limits)


def packaging(header):
    return dict(status='candidate',
                header_parts=[dict(dat_offset=header['dat_offset'], size=header['slot_size'])],
                header_sha256=header['slot_sha256'], header_words=[
                    dict(offset=n*4, value=value) for n, value in
                    enumerate((0xffffffff, 0, 0xaaaaaaaa, 0x55555555))],
                header_filename='ffsys.bin', image_filename='ffboot.bin', entry=0, load_address=0,
                basis='Stock XP5 setup prefix and RAM-zero continuation; SD ROM file/mapping contract is assumed',
                edits=[], limits=header['limits'])
