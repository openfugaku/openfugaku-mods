"""The catalog menu manifest of an AArch64 (X-Processor 5) image.

Read once from the linked ELF, after the image's regions are verified and written, as
`mod_menu_manifest_xpp` does for X-Processor Pro images: the installed regions as the build's
memory, the ELF's defined symbols, the owner layout constants, and the declared menu tree that
`lib-actions`' generated assets carry (the image manifest's `libs` rows). An AArch64 image has no
legacy `.x70mod.menu_settings` declarations: its rows are menu-tree declarations that
`lib/menu-projection/xp5` projects into stock's menu, so `items` is empty and the walkthrough
observers are null. Pure host inspection: no guest execution.
"""
import hashlib
import json
import struct

from decomp.tools.mod_elf import load_elf
from decomp.tools.mod_menu_manifest import SCHEMA_URI, _declared_menu_tree, validate

FILE = 'menu-manifest.json'
OWNER_LAYOUT_SECTION = '.x70mod.walkthrough_owner_layout'


def owner_constants(elf):
    """The unloaded u32 owner layout constants, by symbol name."""
    constants = {}
    for symbol in elf.iter_symbols():
        if (not symbol.name or symbol['st_info']['type'] != 'STT_OBJECT'
                or type(symbol['st_shndx']) is not int):
            continue
        section = elf.get_section(symbol['st_shndx'])
        if section.name != OWNER_LAYOUT_SECTION:
            continue
        if symbol['st_size'] != 4 or section['sh_flags'] & 2:
            raise ValueError('Owner layout constant must be an unloaded u32: ' + symbol.name)
        if symbol.name in constants:
            raise ValueError('Ambiguous owner layout constant: ' + symbol.name)
        constants[symbol.name] = struct.unpack_from('<I', section.data(), symbol['st_value'] - section['sh_addr'])[0]
    return constants


def inspect(build, manifest, elf_bytes):
    """The manifest document of the verified image in `build` described by `manifest`."""
    elf = load_elf(elf_bytes)
    if elf.elfclass != 64 or not elf.little_endian:
        raise ValueError('AArch64 mods must be little-endian ELF64')
    artifacts, memory = [], []
    for region in manifest['regions']:
        if 'file' not in region:   # uninitialized storage without installed bytes
            continue
        raw = (build / region['file']).read_bytes()
        digest = hashlib.sha256(raw).hexdigest()
        if len(raw) != region['size'] or digest != region['sha256']:
            raise ValueError('Mod region bytes differ from the manifest: ' + region['file'])
        artifacts.append(dict(file=region['file'], size=len(raw), sha256=digest))
        memory.append(dict(address=int(region['address'], 16), size=len(raw), file=region['file'], offset=0))
    symbols = {symbol.name: dict(address=symbol['st_value'], size=symbol['st_size'])
               for symbol in elf.iter_symbols()
               if symbol.name and symbol['st_shndx'] != 'SHN_UNDEF'}
    document = {
        '$schema': SCHEMA_URI, 'schema': 1, 'firmware_id': manifest['target'],
        'firmware_sha256': manifest['firmware_sha256'], 'elf_sha256': hashlib.sha256(elf_bytes).hexdigest(),
        'artifacts': artifacts, 'items': [], 'symbols': symbols, 'memory': memory,
        'owner_constants': owner_constants(elf),
        'walkthrough': dict(menu=None, qfn=None, binding=None, canvas=None, choice_sets={}, binding_choices={},
                            action_choice_owners={}, qfn_action_bindings=[], canvas_hosts={},
                            requirements=[], option_requirements=[], screen_requirements=[]),
    }
    tree = _declared_menu_tree(manifest)
    if tree is not None:
        document['menu_tree'] = tree
    document = json.loads(json.dumps(document))
    validate(document)
    return document


def write(build, manifest, elf_bytes):
    """Write the document beside the image manifest and reference it from `manifest`."""
    data = (json.dumps(inspect(build, manifest, elf_bytes), indent=2) + '\n').encode()
    (build / FILE).write_bytes(data)
    manifest['menu_manifest'] = dict(file=FILE, sha256=hashlib.sha256(data).hexdigest())
