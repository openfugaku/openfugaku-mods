"""An X-T3 FujiMod SD card image and the xp4_mods build it was made from.

`tools.sd_boot.xp4_mods card` writes the card directory (ffboot.bin, ffinit.bin and
its manifest.json); `xp4_mods build` writes the mods directory (manifest.json, mods.map,
mods.elf, region.bin). A walkthrough names both: the card is what the board runs, the
build supplies the linked mod symbols that state checks read. Both must name the
catalog's firmware.
"""
from dataclasses import dataclass
from functools import cached_property
import hashlib
import json
from pathlib import Path
import re

# `  0xADDRESS  name` and linker assignments `  0xADDRESS  name = (expression)`.
_MAP_SYMBOL = re.compile(r'\s+0x([0-9a-f]{8,16})\s+([A-Za-z_][\w.]*)(?:\s+=\s.*)?')


def map_symbols(text):
    """name -> address from a GNU ld map (symbol and assignment lines, first wins)."""
    symbols = {}
    for line in text.splitlines():
        match = _MAP_SYMBOL.fullmatch(line)
        if match and int(match.group(1), 16):
            symbols.setdefault(match.group(2), int(match.group(1), 16) & 0xffffffff)
    return symbols


@dataclass(frozen=True)
class CardBuild:
    card: Path
    build: Path
    ffboot_sha256: str
    manifest: dict
    symbols: dict

    @classmethod
    def load(cls, card, build, *, firmware_id, firmware_sha256):
        card, build = Path(card), Path(build)
        ffboot = card / 'ffboot.bin'
        if not ffboot.is_file():
            raise FileNotFoundError(f'No ffboot.bin in the SD card image directory {card}')
        manifest = json.loads((build / 'manifest.json').read_text())
        if manifest.get('target') != firmware_id or manifest.get('firmware_sha256') != firmware_sha256:
            raise ValueError('The mods build is for another firmware than the walkthrough catalog')
        if manifest.get('mode') != 'image':
            raise ValueError('Walkthroughs run image builds only')
        card_manifest = card / 'manifest.json'
        if card_manifest.is_file():
            data = json.loads(card_manifest.read_text())
            if data.get('firmware_id', firmware_id) != firmware_id:
                raise ValueError('The SD card image is for another firmware than the walkthrough catalog')
        return cls(card=card, build=build,
                   ffboot_sha256=hashlib.sha256(ffboot.read_bytes()).hexdigest(),
                   manifest=manifest, symbols=map_symbols((build / 'mods.map').read_text(errors='replace')))

    @cached_property
    def symbol_sizes(self):
        """The byte size of each object `symbols` names, from the linked image: the map has no sizes."""
        from elftools.elf.elffile import ELFFile
        with (self.build / 'mods.elf').open('rb') as stream:
            return {symbol.name: symbol['st_size'] for symbol in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()
                    if symbol['st_info']['type'] == 'STT_OBJECT' and symbol['st_value'] == self.symbols.get(symbol.name)}

    @property
    def start_mode(self):
        """`rom` for a flash-loader card (the boot ROM reads its first stage from the SD card), else `route`."""
        from tools.emulator.prepare.xp4_rom_start import is_flash_loader_card
        return 'rom' if is_flash_loader_card(self.card) else 'route'

    @property
    def components(self):
        """Mod and library names as the build manifest lists them ('lib-NAME' for libraries)."""
        return frozenset(row['name'] if isinstance(row, dict) else row for row in self.manifest['mods'])

    def identity(self):
        return dict(card=str(self.card), build=str(self.build), ffboot_sha256=self.ffboot_sha256,
                    mods_map_sha256=hashlib.sha256((self.build / 'mods.map').read_bytes()).hexdigest())
