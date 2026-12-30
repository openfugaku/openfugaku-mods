"""Passive ownership and selection reads for the linked confirmation dialog."""
from functools import lru_cache
from io import BytesIO
import struct
from elftools.elf.elffile import ELFFile
from capstone import Cs,CS_ARCH_ARM,CS_MODE_ARM,CS_MODE_THUMB
from capstone.arm import (ARM_CC_AL, ARM_INS_B, ARM_INS_CBNZ, ARM_INS_CBZ, ARM_OP_IMM,
                          ARM_REG_PC)
from tools.bringup.ui_readiness import constant_reads


def _read_addresses(code, read_literal, *, thumb=False):
    """Follow the forward paths of a compiled dialog check to its loads."""
    if not code:
        return set()
    instructions = {ins.address: ins for ins in code}
    pending = [(code[0].address, ())]
    reads = set()
    paths = 0
    while pending:
        address, path = pending.pop()
        while (ins := instructions.get(address)) is not None:
            path += (ins,)
            address += ins.size
            if ins.id == ARM_INS_B:
                target = ins.operands[0].imm
                if ins.cc != ARM_CC_AL:
                    pending.append((address, path))
                if target <= ins.address:
                    break
                address = target
            elif ins.id in (ARM_INS_CBZ, ARM_INS_CBNZ):
                pending.append((ins.operands[1].imm, path))
            elif (ARM_REG_PC in ins.regs_access()[1] and ins.mnemonic not in ('bl', 'blx')
                    and ins.cc == ARM_CC_AL):
                break
        paths += 1
        if paths > 512:
            raise ValueError('Dialog observation exceeds its compiled path bound')
        for read in constant_reads(path, read_literal=read_literal, thumb=thumb):
            reads.update(range(read['address'], read['address'] + read['size'], 4))
    return reads


@lru_cache(maxsize=4)
def layout(build,input_address):
    raw=(build/'mods.elf').read_bytes()
    elf=ELFFile(BytesIO(raw));table=elf.get_section_by_name('.symtab')
    functions=table.get_symbol_by_name('x70_dialog_input') or []
    if len(functions)!=1 or functions[0]['st_value']!=input_address:
        raise ValueError('Dialog observation lacks its compiled input entry')

    def inspect(function):
        section = elf.get_section(function['st_shndx'])
        data = section.data()
        base = section['sh_addr']
        # An odd entry is Thumb code; the bit is not part of its address.
        thumb = bool(function['st_value'] & 1)
        entry = function['st_value'] & ~1
        offset = entry - base
        decoder = Cs(CS_ARCH_ARM, CS_MODE_THUMB if thumb else CS_MODE_ARM)
        decoder.detail = True
        code = list(decoder.disasm(data[offset:offset + function['st_size']], entry))

        def read_literal(address):
            index = address - base
            if index % 4 == 0 and 0 <= index <= len(data) - 4:
                return struct.unpack_from('<I', data, index)[0]
            return None

        return code, _read_addresses(code, read_literal, thumb=thumb)

    instructions, reads = inspect(functions[0])
    groups=[];group=[];source=None
    for symbol in table.iter_symbols():
        if symbol['st_info']['type']=='STT_FILE':
            if group:groups.append((source,group))
            source=symbol.name;group=[]
        else:group.append(symbol)
    if group:groups.append((source,group))
    owners=[symbols for source,symbols in groups if source=='dialog.c']
    if len(owners)!=1:raise ValueError('Dialog observation lacks one compiled input owner')
    calls={ins.operands[0].imm for ins in instructions
           if ins.mnemonic in ('bl','blx') and ins.operands[0].type==ARM_OP_IMM}
    # A target build may keep the ownership check out of line. Only directly
    # called functions from this same compilation unit contribute read proof.
    for helper in owners[0]:
        if helper['st_info']['type']!='STT_FUNC' or helper['st_value'] & ~1 not in calls:continue
        _, helper_reads = inspect(helper)
        reads.update(helper_reads)
    result={}
    for name in ('kind','selected','owner','owner_row'):
        matches=[s for s in owners[0] if s.name==name and s['st_size']==4
            and s['st_info']['bind']=='STB_LOCAL' and s['st_info']['type']=='STT_OBJECT']
        if len(matches)!=1:raise ValueError('Dialog observation lacks one owned field: '+name)
        result[name]=matches[0]['st_value']
        if result[name] not in reads:
            raise ValueError('Dialog input does not read its owned field: '+name)
    if len(set(result.values()))!=4:raise ValueError('Dialog observation fields overlap')
    return result


def owned_confirmation(camera):
    inventory=camera.inventory
    fields=layout(inventory.build,camera.symbols['x70_dialog_input'])
    state={name:camera.word(address) for name,address in fields.items()}
    menu=camera.menu()
    if (state['kind']!=1 or state['owner']!=menu['pointer']
            or state['owner_row']!=menu['cursor']):return None
    if state['selected'] not in (0,1):raise ValueError('Dialog observation has an invalid selection')
    return state['selected']


def owned_review(camera):
    import struct
    address = camera.symbols.get('x70_dialog_review_state')
    if not address:
        return None
    active, count, selected_button, top, owner, row = struct.unpack(
        '<6I', bytes(camera.board.read_memory(address, 24, 0)))
    if not active:
        return None
    menu = camera.menu()
    if owner != menu['pointer'] or row != menu['cursor']:
        return None
    return dict(count=count, selected_button=selected_button, top=top)
