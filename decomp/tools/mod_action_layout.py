"""Read the compiler-owned FM_ActionDecl layout contract from a linked ELF."""
import struct

SECTION = '.x70mod.action_layout'
MAGIC = 0x58414c59
VERSION = 1
FIELDS = ('name', 'assign', 'run', 'choice_count', 'count', 'option_limit')
WORD_COUNT = 3 + len(FIELDS)


def inspect(elf):
    section = elf.get_section_by_name(SECTION)
    expected_size = WORD_COUNT * 4
    if (section is None or section['sh_flags'] & 2
            or section['sh_size'] != expected_size):
        raise ValueError('Rebuild controls: compiler action layout contract is missing or invalid')
    data = section.data()
    if len(data) != expected_size:
        raise ValueError('Compiler action layout contract is truncated')
    magic, version, size, *offsets = struct.unpack('<' + 'I' * WORD_COUNT, data)
    if magic != MAGIC or version != VERSION:
        raise ValueError('Unsupported compiler action layout contract')
    if not 4 <= size <= 4096:
        raise ValueError('Compiler action declaration size is outside its bounds')
    if (len(set(offsets)) != len(offsets)
            or any(offset % 4 or offset + 4 > size for offset in offsets)):
        raise ValueError('Compiler action declaration member offset is outside its bounds')
    return dict(size=size, **dict(zip(FIELDS, offsets, strict=True)))
