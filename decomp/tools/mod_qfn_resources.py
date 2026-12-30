"""Size the Fn text storage from compiler-checked menu choice bounds.

The glyphs are leased from spare memory while the Fn view draws
(qfn_frontend.c), so only the column ids stay resident."""
import io
import struct

from elftools.elf.elffile import ELFFile

SECTION = '.x70mod.qfn_text_layout'
ACTION_ROWS_SECTION = '.x70mod.qfn_action_rows'
MAGIC = 0x58514654
FIELDS = ('magic', 'version', 'glyph_bytes', 'glyphs', 'id_bytes', 'max_choices')


class DeclarationError(ValueError):
    pass


def _action_items(elf):
    section = elf.get_section_by_name(ACTION_ROWS_SECTION)
    if section is None:
        return []
    data = section.data()
    if len(data) % 4:
        raise DeclarationError('Fn action row metadata size differs')
    return [dict(name=f'action popup {index}', choice_entries=value[0])
            for index, value in enumerate(struct.iter_unpack('<I', data))]


def plan(contract, items):
    if contract is None:
        return dict(enabled=False, rows=0, glyph_bytes=0, ids_bytes=0, bytes=0)
    if len(contract) != 4 * len(FIELDS):
        raise DeclarationError('Fn text layout contract size differs')
    layout = dict(zip(FIELDS, struct.unpack('<6I', contract)))
    if layout['magic'] != MAGIC or layout['version'] != 1:
        raise DeclarationError('unsupported Fn text layout contract')
    if layout['glyph_bytes'] != 2 or layout['id_bytes'] != 4 or not layout['glyphs'] or not layout['max_choices']:
        raise DeclarationError('invalid Fn text element sizes or choice limit')
    maximum = 0
    for item in items:
        count = item['choice_entries']
        if type(count) is not int or not 0 <= count <= layout['max_choices']:
            raise DeclarationError(item['name'] + ': choices exceed the Fn text limit')
        maximum = max(maximum, count)
    # One active Fn view shares these buffers. Its largest declared choice
    # list needs a hidden blank; the title has a separate caption slot. The
    # captions and columns are a lease of glyph_bytes; the ids are resident.
    rows = maximum + 1 if maximum else 0
    stride = layout['glyph_bytes'] * layout['glyphs']
    ids = rows * layout['id_bytes']
    return dict(enabled=True, rows=rows, glyph_bytes=(2 * rows + 1) * stride,
                ids_bytes=ids, bytes=ids)


def from_objects(objects, summary, items):
    contracts = []
    action_items = []
    for _, path in objects:
        sizes = summary(path)['sizes']
        if ACTION_ROWS_SECTION in sizes:
            with path.open('rb') as stream:
                action_items.extend(_action_items(ELFFile(stream)))
        if SECTION not in sizes:
            continue
        with path.open('rb') as stream:
            elf = ELFFile(stream)
            if elf.elfclass != 32 or not elf.little_endian:
                raise DeclarationError('Fn text sizing requires a 32-bit little-endian compiler contract')
            contracts.append(elf.get_section_by_name(SECTION).data())
    if len(contracts) > 1:
        raise DeclarationError('multiple Fn text layout contracts')
    return plan(contracts[0] if contracts else None, [*items, *action_items])


def inspect(data, items):
    elf = ELFFile(io.BytesIO(data))
    action_items = _action_items(elf)
    section = elf.get_section_by_name(SECTION)
    if section is None or not section['sh_size']:
        return plan(None, [*items, *action_items])
    if elf.elfclass != 32 or not elf.little_endian or section['sh_flags'] & 2:
        raise DeclarationError('Fn text metadata must be unloaded 32-bit little-endian data')
    return plan(section.data(), [*items, *action_items])
