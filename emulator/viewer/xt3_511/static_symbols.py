"""File-local statics of a linked build's mods.elf: where the tooling reads state a mod does not publish."""
from elftools.elf.elffile import ELFFile


def local_symbols(elf_path, wanted):
    """{(source file, name): (address, size)} of file-local symbols of the linked mods.elf; `wanted` is a set of those
    keys; each must be linked exactly once."""
    found, source = {}, None
    with open(elf_path, 'rb') as handle:
        for symbol in ELFFile(handle).get_section_by_name('.symtab').iter_symbols():
            if symbol['st_info']['type'] == 'STT_FILE':
                source = symbol.name
            elif (source, symbol.name) in wanted:
                if (source, symbol.name) in found:
                    raise ValueError(f'{symbol.name} of {source} is linked twice')
                found[source, symbol.name] = (symbol['st_value'], symbol['st_size'])
    missing = sorted(f'{name} ({source})' for source, name in wanted - found.keys())
    if missing:
        raise ValueError('The build lacks the file-local symbols ' + ', '.join(missing))
    return found
