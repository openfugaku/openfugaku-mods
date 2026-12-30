"""Locate the selected update's checked stock font catalog table."""
from hashlib import sha256
import struct

from .corpus import Corpus

SOURCE_FIRMWARE = 'x70-110'
SOURCE_FUNCTION = 'ov48b_initialize_font_library'
XPP_FILE_LOOKUP = 0x0266b194
XPP_FILE_LOOKUP_SIZE = 316
XPP_FILE_LOOKUP_SHA256 = '7bd7d221874f9055e86bab4fa6ffffb3b0261dd3f0b1c864ad6978a78b182921'
ICON_FONT_NAME = 'FONT_ICON.FDL'


def _table_contract(corpus, entry):
    row = corpus.families.find(firmware=corpus.entry['id'], unit=corpus.unit, address=entry)
    if len(row) != 1:
        raise ValueError('Font catalog initializer is not one complete supported instruction body')
    instruction_count = row[0].get('instructions')
    if instruction_count is None:
        # Committed bounds give the function's ranges instead of a count.
        instruction_count = sum(end - start for start, end in corpus.function_ranges(entry)) // 4
    if instruction_count == 79:
        return _x70_table_contract(corpus, entry)
    if corpus.entry['id'] == 'xt20-211' and instruction_count == 80:
        return _xpp_table_contract(corpus, entry)
    raise ValueError('Font catalog initializer is not one complete supported instruction body')


def _x70_table_contract(corpus, entry):
    instruction_count = 79
    body_size = instruction_count * 4
    if corpus.function_ranges(entry) != ((entry, entry + body_size),):
        raise ValueError('Font catalog initializer is not one complete 79-instruction body')
    body = corpus.read(entry, body_size)
    code = corpus.instructions(entry, len(body))
    if len(code) != instruction_count:
        raise ValueError('Font catalog initializer body is truncated')

    matches = []
    for index in range(len(code) - 6):
        loop = code[index:index + 7]
        if ([(item.mnemonic, item.op_str) for item in loop[2:6]] != [
                ('ldr', 'r2, [r4, r1]'), ('str', 'r2, [r3, #4]!'),
                ('add', 'r4, r4, #0x18'), ('cmp', 'r4, #0xc0')]
                or loop[0].mnemonic != 'movw' or loop[0].operands[0].reg != loop[1].operands[0].reg
                or loop[1].mnemonic != 'movt' or loop[0].reg_name(loop[0].operands[0].reg) != 'r1'
                or loop[1].reg_name(loop[1].operands[0].reg) != 'r1'
                or loop[6].mnemonic != 'bne' or loop[6].operands[0].imm != loop[2].address):
            continue
        low, high = loop[0].operands[1], loop[1].operands[1]
        if low.type != 2 or high.type != 2 or not (0 <= low.imm <= 0xffff and 0 <= high.imm <= 0xffff):
            continue
        matches.append(dict(address=low.imm | high.imm << 16,
                            loop_start=loop[0].address, load=loop[2].address,
                            count=0xc0 // 0x18, stride=0x18))
    if len(matches) != 1:
        raise ValueError(f'Font catalog initializer has {len(matches)} checked table loops')
    result = matches[0]
    if result['address'] % 4:
        raise ValueError('Font catalog table is not word-aligned')
    result.update(function=entry, unit=corpus.unit, size=len(body), sha256=sha256(body).hexdigest())
    return result, {}


def _xpp_loop_contract(code):
    """Check X-T20's complete initializer prologue and eight-entry loop."""
    if len(code) != 80:
        raise ValueError('X-Processor Pro font initializer body is truncated')
    if any(item.address != code[0].address + index * 4 for index, item in enumerate(code)):
        raise ValueError('X-Processor Pro font initializer body is not contiguous ARM code')
    if [(item.mnemonic, item.op_str) for item in code[:3]] != [
            ('push', '{r4, r5, fp, lr}'),
            ('add', 'fp, sp, #0xc'),
            ('sub', 'sp, sp, #8')]:
        raise ValueError('X-Processor Pro font initializer has an unexpected prologue')
    if ((code[4].mnemonic, code[4].op_str) != ('mov', 'r5, #0')
            or len(code[4].operands) != 2
            or code[4].reg_name(code[4].operands[0].reg) != 'r5'
            or code[4].operands[1].type != 2
            or code[4].operands[1].imm != 0):
        raise ValueError('X-Processor Pro font initializer does not zero its loop offset')

    matches = []
    # This is the checked X-T20 2.11 body shape: setup loads the output array
    # and resets r1 from the zeroed r5 offset. Do not admit a merely similar
    # seven-instruction sequence elsewhere in the 80-instruction body.
    for index in (13,):
        loop = code[index:index + 7]
        if (loop[0].mnemonic != 'movw'
                or loop[1].mnemonic != 'movt'
                or len(loop[0].operands) != 2 or len(loop[1].operands) != 2
                or loop[0].operands[0].reg != loop[1].operands[0].reg
                or loop[0].reg_name(loop[0].operands[0].reg) not in ('ip', 'r12')
                or loop[1].reg_name(loop[1].operands[0].reg) not in ('ip', 'r12')
                or [(item.mnemonic, item.op_str.replace('ip', 'r12')) for item in loop[2:6]] != [
                    ('ldr', 'r2, [r1, r12]'),
                    ('str', 'r2, [r3, #4]!'),
                    ('add', 'r1, r1, #0x18'),
                    ('cmp', 'r1, #0xc0')]
                or loop[6].mnemonic != 'bne'
                or len(loop[6].operands) != 1 or loop[6].operands[0].type != 2
                or loop[6].operands[0].imm != loop[2].address):
            continue
        if ((code[11].mnemonic, code[11].op_str) != ('ldr', 'r3, [pc, #0x10c]')
                or (code[index - 1].mnemonic, code[index - 1].op_str) != ('mov', 'r1, r5')
                or len(code[index - 1].operands) != 2
                or code[index - 1].reg_name(code[index - 1].operands[0].reg) != 'r1'
                or code[index - 1].reg_name(code[index - 1].operands[1].reg) != 'r5'):
            continue
        low, high = loop[0].operands[1], loop[1].operands[1]
        if (low.type != 2 or high.type != 2
                or not (0 <= low.imm <= 0xffff and 0 <= high.imm <= 0xffff)):
            continue
        matches.append(dict(address=low.imm | high.imm << 16,
                            loop_start=loop[0].address, load=loop[2].address,
                            count=0xc0 // 0x18, stride=0x18))
    if len(matches) != 1:
        raise ValueError(f'X-Processor Pro font initializer has {len(matches)} checked table loops')
    result = matches[0]
    if result['address'] % 4:
        raise ValueError('X-Processor Pro font table is not word-aligned')
    return result


def _xpp_table_contract(corpus, entry):
    body = corpus.read(entry, 80 * 4)
    code = corpus.instructions(entry, len(body))
    result = _xpp_loop_contract(code)
    result.update(function=entry, unit=corpus.unit, size=len(body), sha256=sha256(body).hexdigest())
    return result, {}


def _file_lookup_contract(corpus):
    """Pin X-T20's complete filename lookup and its row data/size loads."""
    ranges = tuple(corpus.function_ranges(XPP_FILE_LOOKUP))
    if ranges != ((XPP_FILE_LOOKUP, XPP_FILE_LOOKUP + XPP_FILE_LOOKUP_SIZE),):
        raise ValueError('X-Processor Pro file lookup lacks its complete bounded body')
    body = corpus.read(XPP_FILE_LOOKUP, XPP_FILE_LOOKUP_SIZE)
    body_hash = sha256(body).hexdigest()
    if body_hash != XPP_FILE_LOOKUP_SHA256:
        raise ValueError('X-Processor Pro file lookup code hash differs from its proof')
    code = corpus.instructions(XPP_FILE_LOOKUP, XPP_FILE_LOOKUP_SIZE)
    if len(code) != XPP_FILE_LOOKUP_SIZE // 4:
        raise ValueError('X-Processor Pro file lookup body is truncated')
    by_offset = {item.address - XPP_FILE_LOOKUP: item for item in code}

    # The lookup dereferences each row's name pointer and bounded name length,
    # compares that name to the requested filename, then loads the matched
    # row's data pointer with writeback and its size from the next word.
    expected = {
        0x30: ('ldr', 'ip, [r2, r4]!'),
        0x34: ('ldr', 'r5, [r2, #4]'),
        0xd4: ('ldr', 'r2, [sb, #8]!'),
        0xd8: ('ldr', 'r3, [sb, #4]'),
        0xdc: ('str', 'r2, [r8, #0x64]'),
        0xe0: ('str', 'r3, [r8, #0x68]'),
    }
    for offset, shape in expected.items():
        item = by_offset.get(offset)
        if item is None or (item.mnemonic, item.op_str) != shape:
            raise ValueError('X-Processor Pro file lookup field instruction differs')
    pointer_load, size_load = by_offset[0xd4], by_offset[0xd8]
    pointer_memory, size_memory = pointer_load.operands[1].mem, size_load.operands[1].mem
    if (not pointer_load.writeback or pointer_memory.disp != 8
            or pointer_memory.index or size_memory.disp != 4 or size_memory.index
            or pointer_load.reg_name(pointer_memory.base) != size_load.reg_name(size_memory.base)):
        raise ValueError('X-Processor Pro file lookup does not prove data/size fields')
    data_address_offset = pointer_memory.disp
    data_size_offset = data_address_offset + size_memory.disp
    return dict(entry=XPP_FILE_LOOKUP, size=XPP_FILE_LOOKUP_SIZE, sha256=body_hash,
                name_pointer_offset=0, name_length_offset=4,
                data_address_offset=data_address_offset, data_size_offset=data_size_offset)


def _icon_font_registry(corpus, registry):
    """Resolve the unique icon-font row by its checked ASCII descriptor name."""
    lookup = _file_lookup_contract(corpus)
    if registry.get('stride') != 24 or not 0 < registry.get('count', 0) <= 64:
        raise ValueError('X-Processor Pro file registry lacks its checked 24-byte row layout')

    matches = []
    for index in range(registry['count']):
        row = registry['address'] + index * registry['stride']
        name_pointer, name_length = struct.unpack('<II', corpus.read(row, 8))
        if not name_pointer or not 0 < name_length <= 64:
            raise ValueError('X-Processor Pro file registry has an invalid descriptor name extent')
        raw_name = corpus.read(name_pointer, name_length + 1)
        if raw_name[-1:] != b'\0' or b'\0' in raw_name[:-1]:
            raise ValueError('X-Processor Pro file registry name is not bounded and terminated')
        try:
            name = raw_name[:-1].decode('ascii')
        except UnicodeDecodeError as error:
            raise ValueError('X-Processor Pro file registry name is not ASCII') from error
        if len(name) != name_length:
            raise ValueError('X-Processor Pro file registry name length differs')
        if name == ICON_FONT_NAME:
            matches.append((index, raw_name[:-1]))
    if len(matches) != 1:
        raise ValueError(f'X-Processor Pro registry has {len(matches)} unique {ICON_FONT_NAME} rows')

    icon_index, name_bytes = matches[0]
    binding = dict(registry_address=registry['address'], record_size=registry['stride'],
                   icon_index=icon_index, data_address_offset=lookup['data_address_offset'],
                   data_size_offset=lookup['data_size_offset'])
    provenance = dict(descriptor_name=ICON_FONT_NAME,
                      descriptor_name_sha256=sha256(name_bytes).hexdigest(),
                      matched_row_index=icon_index,
                      lookup_function=dict(entry=lookup['entry'], size=lookup['size'],
                                            sha256=lookup['sha256']),
                      descriptor_name_fields=dict(pointer_offset=lookup['name_pointer_offset'],
                                                  length_offset=lookup['name_length_offset']))
    return binding, provenance


def locate(firmware_id):
    """Resolve one family-checked initializer and its table in this firmware."""
    # Committed bounds and peers identify the function without a corpus index.
    target = Corpus(firmware_id)
    candidates = target.families.find(SOURCE_FUNCTION, firmware=firmware_id)
    if len(candidates) != 1:
        raise ValueError(f'Font catalog initializer has {len(candidates)} target candidates')
    entry = candidates[0]['key']['address']
    unit = candidates[0]['key']['unit']
    view = target.in_unit(unit)
    result, _ = _table_contract(view, entry)
    if firmware_id == 'xt20-211':
        binding, provenance = _icon_font_registry(view, result)
        result = dict(result, icon_font_registry=binding,
                      provenance=dict(icon_font_registry=provenance))
    return result
