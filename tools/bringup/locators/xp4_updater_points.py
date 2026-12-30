"""Locate XP4 fatal self-branches and stock updater publishers in decoded update sources.

Inputs are the located loader (loaded at address 0) and the decoded resident
units that declare an entry. Every result carries its source offset so a caller
can bind it to the same decoded bytes; no expected firmware word is stored.
"""
import struct

# Architectural ARM encodings, not firmware bytes.
SELF_BRANCH = 0xeafffffe  # b .
_BL_MASK, _BL = 0x0f000000, 0x0b000000
_LDR_PC_LITERAL = 0xe59ff000  # ldr pc, [pc, #imm12]
_SUB_LR = {0xe24ee004, 0xe24ee008}  # sub lr, lr, #4 / #8
# Undefined, prefetch abort, data abort and reserved vectors of the loader table.
_TERMINAL_VECTORS = {1: 'undefined instruction', 3: 'prefetch abort', 4: 'data abort', 5: 'reserved'}
# Updater state fields: byte offsets in the state record that the setter family publishes.
PUBLISHER_FIELDS = {'progress': 1, 'status': 540}


def _words(data):
    return [word for (word,) in struct.iter_unpack('<I', data[:len(data) // 4 * 4])]


def _self_branches(words):
    return [index * 4 for index, word in enumerate(words) if word == SELF_BRANCH]


def _row(address, basis, source):
    return dict(address=address, size=4, basis=basis, source=source)


def loader_terminal_loops(loader):
    """Exception-vector terminal loops and loops immediately after the loader failure call."""
    words = _words(loader)
    if len(words) < 16:
        raise ValueError('Loader is shorter than its exception vector table')
    rows = {}
    for vector, name in _TERMINAL_VECTORS.items():
        word = words[vector]
        if word & 0xfffff000 != _LDR_PC_LITERAL:
            raise ValueError(f'Loader {name} vector does not load PC from a literal')
        handler = words[(vector * 4 + 8 + (word & 0xfff)) // 4]
        if handler % 4 or handler // 4 + 1 >= len(words):
            raise ValueError(f'Loader {name} handler is outside the loader')
        if words[handler // 4] in _SUB_LR:
            handler += 4
        if words[handler // 4] != SELF_BRANCH:
            raise ValueError(f'Loader {name} handler is not a terminal loop')
        rows[handler] = f'loader {name} exception terminal loop'
    callees = set()
    for offset in _self_branches(words):
        call = words[offset // 4 - 1] if offset else 0
        if call & _BL_MASK == _BL and call >> 28 == 0xe:
            displacement = (call & 0xffffff) - ((call & 0x800000) << 1)
            callees.add(offset + 4 + displacement * 4)
            rows.setdefault(offset, 'loader terminal loop after the failure call')
    if len(callees) != 1:
        raise ValueError(f'Loader failure loops follow {len(callees)} distinct calls')
    return [_row(address, basis, dict(kind='loader', offset=address)) for address, basis in sorted(rows.items())]


def application_terminal_loops(units):
    """Every unconditional self-branch in the resident units that declare an entry."""
    rows = []
    for unit in units:
        for offset in _self_branches(_words(unit['data'])):
            rows.append(_row(unit['address'] + offset, 'resident application unconditional self-branch',
                             dict(kind='unit', unit=unit['id'], offset=offset)))
    if not rows:
        raise ValueError('Resident units have no terminal loops')
    return rows


def _setter(words, index):
    """Return (state global, field, width, notifier, event) for one change-publishing setter."""
    from capstone import CS_ARCH_ARM, CS_MODE_ARM, Cs
    from capstone.arm import ARM_OP_IMM, ARM_OP_MEM
    code = struct.pack(f'<{13}I', *words[index:index + 13])
    md = Cs(CS_ARCH_ARM, CS_MODE_ARM)
    md.detail = True
    ins = list(md.disasm(code, index * 4))
    shape = ('movw', 'movt', 'ldr', None, 'cmp', 'bxeq', 'push', 'add', None, 'mov', 'movw', 'bl', 'pop')
    if len(ins) != 13 or any(want and got.mnemonic != want for want, got in zip(shape, ins)):
        return None
    load, store = ins[3], ins[8]
    if (load.mnemonic, store.mnemonic) not in (('ldrb', 'strb'), ('ldr', 'str')):
        return None
    if (ins[0].op_str.split(',')[0] != 'r3' or ins[2].op_str != 'r3, [r3]' or ins[4].op_str != 'r2, r0'
            or ins[6].op_str != '{fp, lr}' or ins[12].op_str != '{fp, pc}' or ins[9].op_str != 'r1, #0'):
        return None
    if (load.operands[1].type != ARM_OP_MEM or store.operands[1].type != ARM_OP_MEM
            or load.reg_name(load.operands[0].reg) != 'r2' or store.reg_name(store.operands[0].reg) != 'r0'
            or load.reg_name(load.operands[1].mem.base) != 'r3' or store.reg_name(store.operands[1].mem.base) != 'r3'
            or load.operands[1].mem.disp != store.operands[1].mem.disp or ins[10].operands[1].type != ARM_OP_IMM):
        return None
    state = ins[0].operands[1].imm | ins[1].operands[1].imm << 16
    return state, load.operands[1].mem.disp, load.mnemonic, ins[11].operands[0].imm, ins[10].operands[1].imm


def updater_publishers(units):
    """Locate the progress and status setters of the one updater state record that publishes changes."""
    families = {}
    for unit in units:
        words = _words(unit['data'])
        for index, word in enumerate(words[:-13]):
            # cmp r2, r0; bxeq lr at setter offsets 16 and 20.
            if word != 0xe1520000 or words[index + 1] != 0x012fff1e or index < 4:
                continue
            found = _setter(words, index - 4)
            if found is None:
                continue
            state, field, width, notifier, event = found
            offset = (index - 4) * 4
            families.setdefault((unit['id'], state, notifier, event), {}).setdefault((field, width), []).append(
                dict(unit=unit, offset=offset))
    matches = []
    for key, fields in families.items():
        if all(len(fields.get((field, 'ldrb'), ())) == 1 for field in PUBLISHER_FIELDS.values()):
            matches.append(fields)
    if len(matches) != 1:
        raise ValueError(f'Updater publishers: {len(matches)} matching setter families')
    rows = []
    for name, field in PUBLISHER_FIELDS.items():
        (setter,) = matches[0][(field, 'ldrb')]
        unit, offset = setter['unit'], setter['offset']
        rows.append(dict(name=name, address=unit['address'] + offset, size=4,
                         basis=f'Updater {name} byte setter entry; r0 is the published value.',
                         source=dict(kind='unit', unit=unit['id'], offset=offset)))
    return rows


def locate(loader, units):
    """Return the fatal phases and publisher points for one decoded XP4 update."""
    units = [unit for unit in units if unit['role'] == 'resident' and unit.get('entry') is not None]
    if not units:
        raise ValueError('Update has no resident units with an entry')
    return dict(phases=dict(rom=[], loader=loader_terminal_loops(loader),
                            application=application_terminal_loops(units)),
                publishers=updater_publishers(units))
