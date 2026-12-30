"""Locate the stock XP5 reset path that consumes preloaded section images.

This recognizes instructions and initialized data, without executing firmware.
It does not establish ROM entry, later flash independence or auxiliary loading.
"""
import struct

from .image import extent, sha


def locate(code, table, copy):
    from capstone import Cs, CS_ARCH_ARM64, CS_MODE_ARM
    from capstone.arm64 import ARM64_OP_IMM, ARM64_OP_MEM, ARM64_OP_REG

    md = Cs(CS_ARCH_ARM64, CS_MODE_ARM)
    md.detail = True
    md.skipdata = True
    instructions = {i.address: i for i in md.disasm(code, 0)}

    def require(condition, message):
        if not condition:
            raise ValueError('AArch64 preload path: ' + message)

    def sequence(at, wanted):
        return all((i := instructions.get(at + 4*n)) is not None
                   and (i.mnemonic, i.op_str) == pair for n, pair in enumerate(wanted))

    def target(at, mnemonic):
        i = instructions.get(at)
        require(i is not None and i.mnemonic == mnemonic and len(i.operands) == 1
                and i.operands[0].type == ARM64_OP_IMM, f'expected {mnemonic} at {at:#x}')
        return i.operands[0].imm

    def proof(at, size):
        raw = extent(code, at, size)
        return dict(address=at, size=size, sha256=sha(raw), instructions=raw.hex())

    def absolute_load(at):
        page, load = instructions.get(at), instructions.get(at + 4)
        if page is None or load is None or page.mnemonic != 'adrp' or load.mnemonic != 'ldr':
            return None
        p, q = page.operands, load.operands
        if (len(p) != 2 or len(q) != 2 or p[0].type != ARM64_OP_REG
                or p[1].type != ARM64_OP_IMM or q[0].type != ARM64_OP_REG
                or q[1].type != ARM64_OP_MEM or q[1].mem.base != p[0].reg
                or q[1].mem.index or load.writeback):
            return None
        register = load.reg_name(q[0].reg)
        if not register.startswith('x'):
            return None
        return p[1].imm + q[1].mem.disp, register

    gates = []
    direct = copy.get('pointer_install_call') is None
    for at in instructions:
        loaded = absolute_load(at)
        if loaded and sequence(at + 8, [('cmp', f'{loaded[1]}, #1')]):
            branch = instructions.get(at + 12)
            if branch is not None and branch.mnemonic == 'b.eq':
                gates.append(dict(global_address=loaded[0], target=target(at + 12, 'b.eq'),
                                  **proof(at, 16)))

    if direct:
        return direct_preload(gates, copy, table, code, instructions, sequence, target,
                              absolute_load, proof, require)

    # These stores publish the entry fields from the selected loader/OS headers.
    publishers = []
    for gate in gates:
        at = gate['address'] + 16
        wanted = [('ldr', 'x0, [x20, #8]'), ('ldr', 'x1, [x0, #0x18]')]
        if not sequence(at, wanted) or not sequence(at + 16, [
                ('ldr', 'x0, [x19, #8]'), ('ldr', 'x1, [x0, #0x18]')]):
            continue
        stores = []
        for pos in (at + 8, at + 24):
            page, store = instructions.get(pos), instructions.get(pos + 4)
            if (page is None or store is None or page.mnemonic != 'adrp'
                    or page.op_str.split(',')[0] != 'x0' or store.mnemonic != 'str'
                    or store.operands[0].type != ARM64_OP_REG
                    or store.reg_name(store.operands[0].reg) != 'x1'
                    or store.operands[1].type != ARM64_OP_MEM
                    or store.reg_name(store.operands[1].mem.base) != 'x0'
                    or store.operands[1].mem.index or store.writeback):
                break
            stores.append(page.operands[1].imm + store.operands[1].mem.disp)
        if len(stores) == 2 and stores[1] == stores[0] + 8:
            publishers.append((gate, dict(loader_entry_global=stores[0],
                                         os_entry_global=stores[1], **proof(at, 32))))
    require(len(publishers) == 1, 'no unique preloaded header-entry publication')
    entry_gate, publisher = publishers[0]
    mode = entry_gate['global_address']
    require(struct.unpack('<Q', extent(code, mode, 8))[0] == 1,
            'reload selector is not an initialized 64-bit one')
    mode_gates = [g for g in gates if g['global_address'] == mode]
    require(len(mode_gates) == 3 and mode_gates[1] == entry_gate,
            'expected ordered table, section-load and wait gates for one selector')
    table_gate, _, wait_gate = mode_gates
    require(table_gate['address'] < entry_gate['address'] < wait_gate['address'],
            'reset selector gates are out of order')
    require(table_gate['target'] <= copy['address'] < wait_gate['address'],
            'table reload gate does not precede the located stock copy')

    pointer_setter = target(copy['pointer_install_call'], 'bl')
    setter_page = instructions.get(pointer_setter + 4)
    setter_store = instructions.get(pointer_setter + 8)
    require(setter_page is not None and setter_store is not None
            and setter_page.mnemonic == 'adrp' and setter_page.op_str.split(',')[0] == 'x1'
            and setter_store.mnemonic == 'str' and setter_store.op_str.startswith('x0, [x1,'),
            'table pointer setter grammar differs')
    pointer_global = setter_page.operands[1].imm + setter_store.operands[1].mem.disp
    require(sequence(pointer_setter, [('cbz', f'x0, #{pointer_setter+20:#x}')])
            and sequence(pointer_setter + 12, [('mov', 'w0, #0'), ('ret', '')]),
            'table pointer setter does not store its argument and return')

    candidates = []
    base = table['pointer_base']
    for at in instructions:
        wanted = [('adrp', f'x0, #{base & ~0xfff:#x}'),
                  ('add', f'x0, x0, #{base & 0xfff:#x}')]
        wanted = [(m, s.replace('#0x0', '#0')) for m, s in wanted]
        if sequence(at, wanted) and sequence(at + 8, [('bl', f'#{pointer_setter:#x}')]):
            candidates.append(at)
    require(len(candidates) == 1, 'no unique cold-table pointer install without a copy')
    install = candidates[0]
    after = install + 12
    if instructions[after].mnemonic == 'b':
        after = target(after, 'b')
    require(sequence(after, [('mov', 'w0, #1')]), 'preloaded table is not marked as RAM boot')
    ram_flag_setter = target(after + 4, 'bl')
    pointer_load = absolute_load(ram_flag_setter)
    require(pointer_load == (pointer_global, 'x1') and sequence(ram_flag_setter + 8, [
        ('cbz', f'x1, #{ram_flag_setter+16:#x}'), ('str', 'w0, [x1, #0x10]'), ('ret', '')]),
        'RAM-boot setter does not write header+0x10 through the selected pointer')

    selector = None
    fallthrough = table_gate['address'] + 16
    if fallthrough != install:
        choices = [g for g in gates if g['address'] == fallthrough and g['target'] == install]
        require(len(choices) == 1, 'cold-table preload branch is not the reload-gate fallthrough')
        selector = choices[0]
        require(selector['global_address'] != mode and
                struct.unpack('<Q', extent(code, selector['global_address'], 8))[0] == 1,
                'cold-table selector is not an independent initialized 64-bit one')

    # The two headers must be obtained by ID from the same stock row lookup.
    at = entry_gate['address']
    require(sequence(at - 12, [('mov', 'w0, #6')]) and
            sequence(at - 4, [('mov', 'x19, x0')]), 'OS header is not section six')
    lookup = target(at - 8, 'bl')
    loader_calls = [pos for pos in range(max(0, at - 64), at - 12, 4)
                    if sequence(pos, [('mov', 'w0, #0'), ('bl', f'#{lookup:#x}'),
                                      ('mov', 'x20, x0')])]
    require(len(loader_calls) == 1, 'loader header is not section zero through the same lookup')
    require(absolute_load(lookup + 4) == (pointer_global, 'x0') and sequence(lookup, [
        ('mov', 'w2, w0')]) and sequence(lookup + 16, [('ldr', 'x0, [x0]')])
        and sequence(lookup + 40, [('ldr', 'w1, [x0, #0x40]!')]),
        'section lookup does not use the installed pointer and 64-byte rows')

    return dict(mode_address=mode, mode_width=8, stock_mode=1, preloaded_mode=0,
                mode_gates=mode_gates, cold_table_selector=selector,
                entry_publication=publisher, table_pointer_global=pointer_global,
                table_pointer_setter=proof(pointer_setter, 28),
                cold_table_install=proof(install, 16 if after != install + 12 else 12),
                ram_flag_setter=proof(ram_flag_setter, 20), section_lookup=proof(lookup, 64),
                edits=[dict(address=mode, old=1, new=0,
                            what='select stock preloaded table/sections and skip reset load wait')])


def direct_preload(gates, copy, table, code, instructions, sequence, target,
                   absolute_load, proof, require):
    """Reset path that copies the table straight to its address behind one gate.

    The stock gate compares the reload selector with one and branches to the
    copy block. The block returns to the code that marks the table as RAM boot
    by storing one at header+0x10, so selector zero skips copy and reload.
    """
    from capstone.arm64 import ARM64_OP_MEM, ARM64_OP_REG

    base = table['pointer_base']
    entry_gates = [g for g in gates if g['target'] == copy['address']]
    require(len(entry_gates) == 1, 'no unique reload gate for the direct table copy')
    gate = entry_gates[0]
    mode = gate['global_address']
    require(struct.unpack('<Q', extent(code, mode, 8))[0] == 1,
            'reload selector is not an initialized 64-bit one')
    mode_gates = sorted((g for g in gates if g['global_address'] == mode),
                        key=lambda g: g['address'])
    require(gate in mode_gates and len(mode_gates) >= 2,
            'reload selector is not shared with a later section-load gate')
    require(gate['address'] < copy['address'] and mode_gates[-1]['address'] > copy['address'],
            'reload gate order differs')
    flag = gate['address'] + 16
    page = f'x0, #{base & ~0xfff:#x}'
    require(sequence(flag, [('adrp', page.replace('#0x0', '#0')), ('mov', 'w1, #1')])
            and sequence(flag + 8, [('str', 'w1, [x0, #0x10]')]),
            'preloaded table is not marked as RAM boot')
    resume = target(copy['copy_call'] + 4, 'b')
    require(resume == flag + 12, 'direct table copy does not return to the RAM-boot marker')
    lookup = None
    for at in instructions:
        if sequence(at, [('mov', 'w2, w0')]) and absolute_load(at + 4) == (base, 'x0') and \
                sequence(at + 12, [('ldr', 'w1, [x0]')]) and sequence(at + 32, [('ldr', 'w1, [x0, #0x40]!')]):
            lookup = at
    require(lookup is not None, 'section lookup does not use the table address and 64-byte rows')
    after = flag + 12
    calls = [pos for pos in range(after, after + 40, 4)
             if sequence(pos, [('mov', 'w0, #0'), ('bl', f'#{lookup:#x}'), ('mov', 'x19, x0'),
                               ('mov', 'w0, #4'), ('bl', f'#{lookup:#x}'), ('mov', 'x20, x0')])]
    require(len(calls) == 1, 'loader and OS headers are not sections zero and four of one lookup')
    publisher = None
    for pos in range(calls[0] + 24, calls[0] + 24 + 0x80, 4):
        if sequence(pos, [('ldr', 'x0, [x19, #8]'), ('ldr', 'x1, [x0, #0x18]')]) and \
                sequence(pos + 16, [('ldr', 'x0, [x20, #8]'), ('ldr', 'x1, [x0, #0x18]')]):
            stores = []
            for at in (pos + 8, pos + 24):
                page_i, store = instructions.get(at), instructions.get(at + 4)
                require(page_i is not None and store is not None
                        and page_i.mnemonic == 'adrp' and page_i.op_str.split(',')[0] == 'x0'
                        and store.mnemonic == 'str' and len(store.operands) == 2
                        and store.operands[0].type == ARM64_OP_REG
                        and store.reg_name(store.operands[0].reg) == 'x1'
                        and store.operands[1].type == ARM64_OP_MEM
                        and store.reg_name(store.operands[1].mem.base) == 'x0'
                        and not store.operands[1].mem.index and not store.writeback,
                        'entry publication grammar differs')
                stores.append(page_i.operands[1].imm + store.operands[1].mem.disp)
            require(stores[1] == stores[0] + 8, 'entry globals are not adjacent')
            publisher = dict(loader_entry_global=stores[0], os_entry_global=stores[1], **proof(pos, 32))
            break
    require(publisher is not None, 'no preloaded header-entry publication')
    return dict(mode_address=mode, mode_width=8, stock_mode=1, preloaded_mode=0,
                mode_gates=mode_gates, cold_table_selector=None, entry_publication=publisher,
                table_pointer_global=base, table_pointer_setter=None,
                cold_table_install=proof(copy['address'], copy['copy_call'] + 8 - copy['address']),
                ram_flag_setter=proof(flag, 12), section_lookup=proof(lookup, 64),
                edits=[dict(address=mode, old=1, new=0,
                            what='select stock preloaded table/sections and skip reset load wait')])
