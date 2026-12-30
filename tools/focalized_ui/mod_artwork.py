"""Read named menu artwork from a linked mod build's ELF and manifest."""
from functools import lru_cache
import json
from pathlib import Path
import struct

from elftools.elf.elffile import ELFFile

from tools import gvff


@lru_cache(maxsize=4)
def _build(path, elf_stamp, manifest_stamp):
    path = Path(path).resolve()
    with path.open('rb') as stream:
        elf = ELFFile(stream)
        sections = [(section['sh_addr'], section.data()) for section in elf.iter_sections()
                    if section['sh_flags'] & 2 and section['sh_type'] != 'SHT_NOBITS']
        table = elf.get_section_by_name('.symtab')
        symbols = {symbol.name: symbol['st_value'] for symbol in table.iter_symbols()
                   if symbol.name and symbol['st_value']}
    manifest_path = path.with_name('manifest.json')
    manifest = json.loads(manifest_path.read_text()) if manifest_path.is_file() else {}
    return sections, symbols, manifest


def vector(path, name):
    """Resolve an asset or menu-item name to its original GVFF resource.

    The ELF and optional sibling manifest are produced by the normal mod build;
    its menu artwork index makes this work for every linked mod, without an
    inventory of generator scripts or artwork names in the preview tool.
    """
    path = Path(path).resolve()
    status = path.stat()
    manifest_path = path.with_name('manifest.json')
    manifest_status = manifest_path.stat() if manifest_path.is_file() else None
    sections, symbols, manifest = _build(
        str(path), (status.st_size, status.st_mtime_ns),
        (manifest_status.st_size, manifest_status.st_mtime_ns) if manifest_status else None)
    matches = [entry['resource'] for entry in manifest.get('menu_artwork', {}).get('assets', [])
               if entry.get('role') == 'menu' and entry.get('option') is None and
               entry.get('item') in (name, name + '_item') and entry.get('resource')]
    rows = [entry.get('icon_resource', 0) for entry in manifest.get('menu_artwork', {}).get('items', [])
            if entry.get('name') in (name, name + '_item') and entry.get('icon_resource')]
    address = matches[0] if matches else (rows[0] if rows else
              symbols.get(name, symbols.get(name + '_icon', 0)))
    if not address:
        raise ValueError(f'Menu artwork {name!r} is not present in {path}')
    if address >> 24 == 0xff:
        from tools import fdl
        firmware = fdl.stock_firmware()
        entry = gvff.catalog(firmware).get(address)
        if entry is None or entry.kind not in (1, 2):
            raise ValueError(f'{name!r} is not stock vector artwork')
        return gvff.GVFF.parse(entry.read(firmware))

    def read(address, size):
        for start, data in sections:
            if start <= address and address + size <= start + len(data):
                return data[address - start:address - start + size]
        raise ValueError(f'Artwork address {address:#x} is outside {path}')

    magic, width, height, pointer, size = struct.unpack('<IHHII', read(address, 16))
    if magic != 0x58424d52 or not width or not height or not pointer or not size:
        raise ValueError(f'{name!r} is not a bitmap resource in {path}')
    return gvff.GVFF.parse(read(pointer, size))
