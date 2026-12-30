"""Share parsed ELF sections and symbols across build-time validators."""

from bisect import bisect_right
from collections import OrderedDict
from functools import lru_cache
from io import BytesIO
from pathlib import Path
import struct
import threading


_SYMBOL_TABLES = OrderedDict()
_SYMBOL_TABLE_LOCK = threading.Lock()


# X70_SHARED_READ: SD card and NAND read destinations, which never spill.
SHARED_READ_PREFIX = '.x70mod.shared.read.'
LINES_PREFIX = '.bss.x70mod.lines.'  # FM_CROSS_CORE (fm_mod_declarations.h)

def read_subscriber_label(image, address, label):
    """Read a bounded ASCII diagnostic label from linked event metadata."""
    name = bytearray()
    for offset in range(512):
        byte = image.read(address + offset, 1)
        if byte is None:
            raise ValueError(f'{label}: subscriber label is outside the image')
        if byte == b'\0':
            break
        name.extend(byte)
    else:
        raise ValueError(f'{label}: subscriber label is too long')
    try:
        text = name.decode('ascii')
    except UnicodeDecodeError as error:
        raise ValueError(f'{label}: invalid subscriber label') from error
    if not text or not text.isprintable():
        raise ValueError(f'{label}: invalid subscriber label')
    return text


class Symbol:
    """A symbol table entry with pyelftools' decoded fields: st_info's bind and
    type and st_shndx's special indexes are enum names."""
    __slots__ = ("name", "entry")

    def __init__(self, name, entry):
        self.name = name
        self.entry = entry

    def __getitem__(self, key):
        return self.entry[key]

    def __repr__(self):
        return f"Symbol({self.name!r}, {self.entry!r})"


def _enum_names(table):
    return {value: name for name, value in table.items() if isinstance(value, int)}


@lru_cache(maxsize=1)
def _symbol_enums():
    from elftools.elf import enums

    return (_enum_names(enums.ENUM_ST_INFO_BIND), _enum_names(enums.ENUM_ST_INFO_TYPE),
            _enum_names(enums.ENUM_ST_VISIBILITY), _enum_names(enums.ENUM_ST_SHNDX))


def _parse_symbols(elf, table, strings):
    """The symbol table in one struct pass; pyelftools' per-entry parsing
    dominated whole-image builds."""
    binds, types, visibilities, indexes = _symbol_enums()
    order = "<" if elf.little_endian else ">"
    layout = "IIIBBH" if elf.elfclass == 32 else "IBBHQQ"
    data = table.data()
    size = struct.calcsize(order + layout)
    count = len(data) // size
    symbols = []
    for fields in struct.iter_unpack(order + layout, data[:count * size]):
        if elf.elfclass == 32:
            name, value, length, info, other, index = fields
        else:
            name, info, other, index, value, length = fields
        end = strings.find(b"\0", name)
        text = strings[name:end if end >= 0 else len(strings)].decode("utf-8", errors="replace")
        symbols.append(Symbol(text, {
            "st_name": name, "st_value": value, "st_size": length,
            "st_info": {"bind": binds.get(info >> 4, info >> 4),
                        "type": types.get(info & 15, info & 15)},
            "st_other": {"local": 0, "visibility": visibilities.get(other & 3, other & 3)},
            "st_shndx": indexes.get(index, index),
        }))
    return tuple(symbols)


class ElfImage:
    def __init__(self, data):
        from elftools.elf.elffile import ELFFile

        self._elf = ELFFile(BytesIO(data))
        self._sections = tuple(self._elf.iter_sections())
        self._sections_by_name = {}
        for section in self._sections:
            self._sections_by_name.setdefault(section.name, section)
        self.elfclass = self._elf.elfclass
        self.little_endian = self._elf.little_endian

        table = self._sections_by_name.get(".symtab")
        self._symbols = ()
        if table is not None:
            strings = self.get_section(table['sh_link']).data()
            if self._elf['e_type'] == 'ET_REL':
                self._symbols = _parse_symbols(self, table, strings)
            else:
                # Patching executable words preserves the linked symbol and
                # string tables. Reuse those exact bytes across validators.
                identity = (self.elfclass, self.little_endian, self._elf['e_machine'],
                            self._elf['e_type'], self._elf['e_ident']['EI_OSABI'],
                            table['sh_entsize'], table.data(), strings)
                with _SYMBOL_TABLE_LOCK:
                    symbols = _SYMBOL_TABLES.get(identity)
                    if symbols is None:
                        symbols = _parse_symbols(self, table, strings)
                        if len(_SYMBOL_TABLES) >= 8:
                            _SYMBOL_TABLES.popitem(last=False)
                        _SYMBOL_TABLES[identity] = symbols
                self._symbols = symbols
        self._symbols_by_name = {}
        for symbol in self._symbols:
            self._symbols_by_name.setdefault(symbol.name, []).append(symbol)

        readable = []
        for order, section in enumerate(self._sections):
            if section["sh_flags"] & 2 and section["sh_type"] != "SHT_NOBITS":
                start = section["sh_addr"]
                readable.append((start, start + section["sh_size"], order, section.data()))
        readable.sort(key=lambda item: (item[0], item[2]))
        self._readable = tuple(readable)
        self._starts = tuple(item[0] for item in readable)
        maximum = 0
        self._prefix_max_end = []
        for _, end, _, _ in readable:
            maximum = max(maximum, end)
            self._prefix_max_end.append(maximum)
        self._prefix_max_end = tuple(self._prefix_max_end)

    def __getattr__(self, name):
        return getattr(self._elf, name)

    def get_section(self, index):
        return self._sections[index]

    def get_section_by_name(self, name):
        return self._sections_by_name.get(name)

    def iter_sections(self):
        return iter(self._sections)

    def iter_symbols(self):
        return iter(self._symbols)

    def get_symbol(self, index):
        return self._symbols[index]

    def get_symbol_by_name(self, name):
        return list(self._symbols_by_name.get(name, ()))

    def read(self, address, size):
        end = address + size
        index = bisect_right(self._starts, address) - 1
        match = None
        while index >= 0 and self._prefix_max_end[index] >= end:
            start, section_end, order, data = self._readable[index]
            if start <= address and end <= section_end:
                if match is None or order < match[0]:
                    match = (order, start, data)
            index -= 1
        if match is None:
            return None
        _, start, data = match
        return data[address - start:end - start]


@lru_cache(maxsize=4)
def _load_elf(data):
    return ElfImage(data)


@lru_cache(maxsize=1024)
def _load_object_elf(data):
    return ElfImage(data)


def load_elf(data):
    """Return a shared view for the same immutable linked ELF bytes."""
    if not isinstance(data, bytes):
        data = bytes(data)
    # Relocatable objects are small and revisited by several whole-build scans.
    # Keep their working set separate from the few much larger linked images.
    byte_order = 'little' if data[5:6] == b'\x01' else 'big'
    loader = _load_object_elf if int.from_bytes(data[16:18], byte_order) == 1 else _load_elf
    return loader(data)


def clear_object_facts_cache():
    _facts_for_bytes.cache_clear()


def _parse_object_facts(data):
    elf = load_elf(data)
    sizes, names = {}, {}
    sections = tuple(elf.iter_sections())
    table = hooks = None
    for index, section in enumerate(sections):
        name = section.name
        names[index] = name
        sizes[name] = section["sh_size"]
        if name == ".symtab" and table is None:
            table = section
        elif name == ".x70mod.hooks" and hooks is None:
            hooks = section

    defined = {}
    undefined = []
    if table is not None:
        for symbol in elf.iter_symbols():
            section_index = symbol["st_shndx"]
            if section_index == 'SHN_UNDEF' and symbol.name:
                undefined.append(symbol.name)
            if (symbol["st_info"]["bind"] == "STB_LOCAL"
                    or (not isinstance(section_index, int) and section_index != "SHN_ABS") or not symbol.name):
                continue
            defined[symbol.name] = dict(
                type=symbol["st_info"]["type"], section=names[section_index] if isinstance(section_index,int) else section_index,
                weak=symbol["st_info"]["bind"] == "STB_WEAK")

    hook_data = hooks.data() if hooks is not None else b""
    kinds = [struct.unpack_from("<I", hook_data, offset)[0]
             for offset in range(0, len(hook_data) - 20 + 1, 20)]
    relocated = {section['sh_info'] for section in sections
                 if section['sh_type'] in ('SHT_REL', 'SHT_RELA')}
    bss_sections = []
    zero_storage_sections = []
    for index, section in enumerate(sections):
        name = section.name
        bss = name == '.bss' or name.startswith('.bss.')
        shared = name == '.x70mod.shared' or name.startswith('.x70mod.shared.')
        if bss:
            bss_sections.append([name, section['sh_size']])
        if (not (bss or shared) or not section['sh_size'] or index in relocated
                or name.startswith(SHARED_READ_PREFIX)):
            continue
        if section['sh_type'] == 'SHT_NOBITS' or not any(section.data()):
            size = section['sh_size']
            if name.startswith(LINES_PREFIX):  # FM_CROSS_CORE: the object owns its last line too
                size = (size + 31) & ~31
            zero_storage_sections.append(dict(section=name, size=size,
                alignment=max(1, section['sh_addralign']), shared=shared))
    from decomp.tools import mod_picture_metadata, mod_thumb
    picture_tags = next((s for s in sections if s.name == mod_picture_metadata.SECTION), None)
    return dict(sizes=sizes, defined=defined, kinds=kinds,
                picture_tags=mod_picture_metadata.declarations(picture_tags.data()) if picture_tags else [],
                undefined=sorted(set(undefined)), bss_sections=bss_sections,
                zero_storage_sections=zero_storage_sections,
                references=_loaded_references(elf, table),
                thumb_pointers=mod_thumb.object_pointers(elf))


def _loaded_references(elf, table):
    """Undefined symbols that loaded code or data of one object references
    (declaration records in .x70mod.* name hook sites, not callees)."""
    from elftools.elf.relocation import RelocationSection

    names = set()
    if table is None:
        return []
    for section in elf.iter_sections():
        if not isinstance(section, RelocationSection):
            continue
        target = elf.get_section(section["sh_info"])
        if target.name.startswith(".x70mod.") or not target["sh_flags"] & 2:
            continue
        for relocation in section.iter_relocations():
            symbol = elf.get_symbol(relocation["r_info_sym"])
            if symbol.name and symbol["st_shndx"] == "SHN_UNDEF":
                names.add(symbol.name)
    return sorted(names)


@lru_cache(maxsize=4096)
def _facts_for_bytes(data):
    """Share parsing of immutable bytes within one validator process."""
    return _parse_object_facts(data)


def object_facts(paths):
    """Read current object bytes; Ninja owns the persisted facts outputs."""
    return [_facts_for_bytes(Path(path).read_bytes()) for path in paths]
