"""The mod build an X-Processor 5 walkthrough run executes, and how the run gets it into the camera."""
from dataclasses import dataclass
import hashlib
import json
import os
from pathlib import Path
import shutil

from elftools.elf.elffile import ELFFile


# How a run installs each build mode at REC.
ROUTES = {
    # FujiMod's emulator mod loader places the region and attaches every hook at once.
    'emulator': 'loader',
    # The camera queue's RAM trial (tools/runtime_install/trial_xp5.py) over the emulated stock
    # FF80 session; the guide runs while the trial holds, then the mod drains and rolls back.
    'runtime': 'trial',
    # The AArch64 image build composed into an SD card (tools.sd_boot.xp5_mods); the camera starts
    # from that card through the mask ROM, so the build's boot-time words are in place at REC.
    'image': 'sd-image',
}
# The runtime build of a release given with its bundle's SD card (`--card BUNDLE/sd-card`): it
# travels as the mod bundle of an SD boot v2 card (`tools.sd_boot.xp5_mods.compose_v2`). The camera
# starts from that card through the mask ROM and its resident loader installs the bundle, so the
# run's keyframe is that start's REC.
RELEASE_CARD = 'sd-card'


def bundle_card(build):
    """The SD card folder of the SD boot v2 bundle whose mod build is `build` (BUNDLE/mods beside
    BUNDLE/sd-card), or None when `build` is not part of a bundle. A card beside the build that
    carries another build is refused."""
    from tools.sd_boot import xp5_mods
    card = Path(build).parent / 'sd-card'
    if not (card / 'manifest.json').is_file():
        return None
    record = json.loads((card / 'manifest.json').read_text())
    if record.get('schema') != xp5_mods.SCHEMA_V2:
        return None
    built = hashlib.sha256((Path(build) / 'manifest.json').read_bytes()).hexdigest()
    if record.get('mods', {}).get('manifest_sha256') != built:
        raise ValueError(f'{card} carries another mod build than {build}')
    return card


def composed_card(build, firmware_id):
    """The SD card directory `tools.sd_boot.xp5_mods` composes from an image build, kept in the build
    root by the build's manifest digest and composed once."""
    from decomp.tools import build as build_tools
    from decomp.tools.build_gc import directory_lock
    from tools.sd_boot import xp5_mods
    digest = hashlib.sha256((Path(build) / 'manifest.json').read_bytes()).hexdigest()
    parent = Path(build_tools.build_root()).resolve() / 'walkthrough-sd-card'
    parent.mkdir(parents=True, exist_ok=True)
    card = parent / f'{firmware_id}-{digest[:24]}'
    with directory_lock(parent, name=f'.{card.name}.lock'):
        if not (card / 'manifest.json').is_file():
            staged = parent / f'.{card.name}.{os.getpid()}'
            shutil.rmtree(staged, ignore_errors=True)
            xp5_mods.compose(firmware_id, build, staged)
            staged.rename(card)
    return card


@dataclass(frozen=True)
class ModBuild:
    """A `mod.py build --mode emulator` or `--mode runtime` output for one XP5 firmware. A run
    restores the strict REC keyframe and installs the build there by its mode's route (`ROUTES`).
    An `image` build starts from an SD card (`card`), so its keyframe is the SD start's REC: the
    card of the SD boot v2 bundle the build belongs to (`bundle_card`), or else the SD boot v1 card
    composed from it. `--card` is not needed because the card follows from the build, except for
    the runtime build of a FujiMod bundle, which starts from the bundle's SD card (`RELEASE_CARD`)."""
    build: Path
    manifest: dict
    card: Path | None = None
    needs_card = False

    @staticmethod
    def release_card(build):
        """The SD card folder of the FujiMod bundle whose runtime build is `build` (BUNDLE/mods beside
        BUNDLE/sd-card), or None: a runtime build on its own is the camera trial's."""
        build = Path(build)
        record = build.parent / RELEASE_CARD / 'manifest.json'
        if not record.is_file() or json.loads((build / 'manifest.json').read_bytes()).get('mode') != 'runtime':
            return None
        return record.parent if json.loads(record.read_bytes()).get('bundle') else None

    @classmethod
    def load(cls, card, build, *, firmware_id, firmware_sha256):
        build = Path(build)
        raw = (build / 'manifest.json').read_bytes()
        manifest = json.loads(raw)
        if manifest.get('target') != firmware_id or manifest.get('firmware_sha256') != firmware_sha256:
            raise ValueError('The mods build is for another firmware than the walkthrough catalog')
        if card is not None:
            if manifest.get('mode') != 'runtime':
                raise ValueError('XP5 mod walkthroughs install a build at REC or compose the SD card of an '
                                 'image build themselves; --card applies only to the runtime build of a '
                                 'FujiMod bundle (its sd-card directory)')
            card = Path(card)
            record = json.loads((card / 'manifest.json').read_bytes())
            packed = (record.get('bundle') or {}).get('manifest_sha256')
            if record.get('firmware') != firmware_id or packed != hashlib.sha256(raw).hexdigest():
                raise ValueError(f'The SD card {card} holds no bundle packed from the build {build}')
            return cls(build=build, manifest=manifest, card=card)
        if manifest.get('mode') not in ROUTES:
            raise ValueError('XP5 mod walkthroughs run emulator-mode, runtime-mode or image-mode builds '
                             '(mod.py build --mode emulator, --mode runtime for the camera trial, or '
                             '--mode image for the SD card start)')
        return cls(build=build, manifest=manifest,
                   card=(bundle_card(build) or composed_card(build, firmware_id))
                   if manifest['mode'] == 'image' else None)

    @property
    def symbols(self):
        """The mod build's symbol addresses by name, as walkthroughs look them up. A name the
        link holds at more than one address (file-local) is left out. The feature registry's
        bounds are link script symbols, so they come from the linked image."""
        found = {}
        for row in self.manifest.get('symbols', ()):
            found.setdefault(row['name'], set()).add(int(row['address'], 16))
        symbols = {name: addresses.pop() for name, addresses in found.items() if len(addresses) == 1}
        return {**self._registry_bounds(), **symbols}

    @property
    def symbol_sizes(self):
        """The byte size of each symbol `symbols` names, from the build manifest."""
        found = {}
        for row in self.manifest.get('symbols', ()):
            found.setdefault(row['name'], set()).add((int(row['address'], 16), row['size']))
        return {name: rows.pop()[1] for name, rows in found.items() if len(rows) == 1}

    def _registry_bounds(self):
        image = self.build / 'mods.elf'
        if not image.is_file():
            return {}
        with image.open('rb') as stream:
            table = ELFFile(stream).get_section_by_name('.symtab')
            return {symbol.name: symbol['st_value'] for symbol in table.iter_symbols()
                    if symbol.name.startswith('__fm_feature_registry_')}

    @property
    def route(self):
        if self.manifest['mode'] == 'runtime' and self.card is not None:
            return RELEASE_CARD
        return ROUTES[self.manifest['mode']]

    @property
    def components(self):
        """Mod and library names as the build manifest lists them ('lib-NAME' for libraries)."""
        names = [row['name'] for row in self.manifest['mods']]
        if self.route == RELEASE_CARD:
            # A runtime build lists its libraries apart.
            names += ['lib-' + row['name'] for row in self.manifest.get('libs', ())]
        return frozenset(names)

    def identity(self):
        return dict(build=str(self.build), route=self.route,
                    manifest_sha256=hashlib.sha256((self.build / 'manifest.json').read_bytes()).hexdigest(),
                    # An image build has one file per region, all named by its manifest.
                    **({} if not (self.build / 'region.bin').is_file() else dict(
                        region_sha256=hashlib.sha256((self.build / 'region.bin').read_bytes()).hexdigest())),
                    **({} if self.card is None else dict(
                        card_manifest_sha256=hashlib.sha256((self.card / 'manifest.json').read_bytes()).hexdigest())))
