"""Checked firmware and hardware facts for native camera construction.

Resolution verifies caller assets and projects canonical catalog identities;
it constructs no CPU.
"""
from dataclasses import dataclass
from copy import deepcopy
import json
from pathlib import Path
import re
from tools import firmware_registry as registry
from emulator.boards.profile import (ROOT, ProfileError, number, freeze, thaw, relative_path,
                      checked_bytes, document, validate_graph)


class ProfileBootRomMissing(ProfileError, registry.BootRomMissing):
    """Something reads the boot ROM of a profile resolved in a checkout that holds none."""


def _private_blocks(soc):
    """The processor blocks the emulation document backs privately per CPU."""
    identity = soc.get('private_mmio') or ()
    blocks = {row['id']: row for row in soc['blocks']}
    missing = [item for item in identity if item not in blocks]
    if missing:
        raise ProfileError('Private MMIO names absent processor blocks: ' + ', '.join(missing))
    return [dict(base=blocks[item]['base'], size=blocks[item]['size']) for item in identity]

@dataclass(frozen=True)
class ResolvedProfile:
    firmware_id: str
    profile_file: Path | None
    soc: object
    board: object
    firmware: object
    _manifest: object
    flash_storage: bytes
    root: Path
    boot_inputs: object = None
    run_selection: object = None
    reference_paths: object = None
    firmware_inputs: object = None

    def __post_init__(self):
        if type(self.flash_storage) is not bytes:
            raise ProfileError('Resolved firmware flash storage must be immutable bytes')

    def __deepcopy__(self, memo):
        # Resolution recursively freezes every mapping/list; paths, scalars
        # and firmware bytes are immutable too. Rollback retains this exact
        # verified configuration while copying mutable board/device state.
        memo[id(self)] = self
        return self

    @property
    def ram_size(self):
        return number(self.board['dram_address_space']['limit_bytes'], positive=True)

    @property
    def bus_dram_limit(self):
        """End of the DRAM the bus masters address above `ram_size`, when the firmware declares one."""
        limit = self.board['dram_address_space'].get('bus_limit_bytes')
        return None if limit is None else number(limit, positive=True, bits=64)

    @property
    def dram_address_space_basis(self):
        return self.board['dram_address_space']['basis']

    @property
    def rom_file(self):
        rom = self.firmware['rom']
        if 'path' not in rom:
            raise ProfileBootRomMissing(f'{self.firmware_id}: this checkout holds no boot ROM {rom["sha256"]}')
        return relative_path(self.root, rom['path'])

    @property
    def rom_hash(self):
        return self.firmware['rom']['sha256']

    @property
    def entry_labels(self):
        return {number(a): label for a, label in self.firmware['entry_labels'].items()}

    @property
    def extra_mmio_ranges(self):
        return tuple((number(row['base']), number(row['size'], positive=True))
                     for row in _private_blocks(self.soc))

    @property
    def manifest(self):
        # Loader bookkeeping must not mutate shared resolved configuration.
        return thaw(self._manifest)

    @property
    def loader_validation(self):
        return thaw(self.firmware.get('loader_validation'))

    @property
    def reset_release(self):
        return thaw(self.firmware['reset_release'])


def declared_firmware_inputs(firmware):
    """Keep declared external firmware inputs separate from runtime firmware facts."""
    return freeze({key: value for key, value in firmware.items() if key.endswith('_inputs')})


def _resolve(firmware_id=None, *, entry=None, configuration_id=None, overlays=(), private_overlays=(), root=ROOT):
    root = Path(root)
    entry = registry.load(firmware_id) if entry is None else entry
    if firmware_id is not None and entry['id'] != firmware_id:
        raise ProfileError('Requested firmware differs from registry entry')
    firmware_id = entry['id']
    from tools.emulator.prepare.run_configuration import resolve as resolve_run
    selection = resolve_run(configuration_id or entry['configuration_id'], overlays=overlays,
                            private_overlays=private_overlays, firmware_id=firmware_id, root=root)
    path = selection.paths[0]
    from tools.emulator.prepare.reference_profiles import resolve_parts
    references = resolve_parts(entry, firmware_profile_id=selection.preset.get('firmware_profile_id'),
        power_on_inputs=selection.power_on_inputs,
        root=root)
    parts = references.parts
    if 'usb_connected' in selection.preset:
        parts['board'].setdefault('inputs', {})['usb_connected'] = selection.preset['usb_connected']
    return checked_profile(entry, selection, parts, path=path,
                           source_paths=references.refs, root=root)


def checked_profile(entry, selection, parts, *, path, source_paths, root=ROOT):
    """Prepare firmware inputs against one resolved constructor graph."""
    root = Path(root)
    firmware_id = entry['id']
    raw = {role: json.dumps(value, sort_keys=True).encode() for role, value in parts.items()}
    soc, board, firmware = (parts[k] for k in ('soc', 'board', 'firmware'))
    if firmware.get('firmware_id') != firmware_id or firmware.get('source_sha256') != entry['source']['sha256']:
        raise ProfileError('Firmware part differs from registry identity')
    if board.get('soc_id') != soc.get('id') or firmware.get('soc_id') != soc.get('id') or firmware.get('board_id') != board.get('id'):
        raise ProfileError('Incompatible SoC/board/firmware parts')
    if soc.get('runtime_abi') == 'armv8a-shared-v1':
        from emulator.boards.aarch64_profile import resolve as resolve_aarch64
        refs = source_paths
        profile = resolve_aarch64(entry, soc, board, raw, refs, root,
                               firmware=firmware, profile_file=path)
        from dataclasses import replace
        return replace(profile, run_selection=selection, reference_paths=freeze(source_paths),
                       firmware_inputs=declared_firmware_inputs(firmware))
    registry.source_path(entry)
    dat_ref = dict(path=entry['source']['path'], sha256=entry['source']['sha256'], size=number(entry['source']['size'], positive=True))
    address_space = board['dram_address_space']
    size = number(address_space['limit_bytes'], positive=True)
    if size & 0xfff or size > 0x3fff0000 or not isinstance(address_space.get('basis'), str):
        raise ProfileError('DRAM address-space limit/basis unsupported by current EXR II runtime')
    if soc.get('architecture') != 'arm32' or soc.get('dram_alias') != '0x40000000':
        raise ProfileError('Unsupported SoC execution/memory-map contract')
    fixed = {'rom_address': 0x80000000, 'rom_size': 0x4000,
             'sram_address': 0xfff00000, 'sram_size': 0x1000}
    if (soc.get('runtime_abi') != 'exr2-r5f-fixed-map-v1'
            or any(number(soc[k]) != v for k, v in fixed.items())
            or [number(a) for a in soc['vector_aliases']] != [0x3fff0000, 0x7fff0000]):
        raise ProfileError('Unsupported SoC fixed-map ABI')
    private = _private_blocks(soc)
    for row in private:
        address, length = number(row['base']), number(row['size'], positive=True)
        if address & 0xfff or length & 0xfff or address + length > 2**32:
            raise ProfileError('Private MMIO range must be page-aligned and bounded')
    spans = sorted((number(r['base']), number(r['base']) + number(r['size'])) for r in private)
    if any(a[1] > b[0] for a, b in zip(spans, spans[1:])):
        raise ProfileError('Overlapping private MMIO ranges')
    rom = firmware.get('rom')
    if (not isinstance(rom, dict) or not re.fullmatch('[0-9a-f]{64}', str(rom.get('sha256', '')))
            or number(rom.get('size', 0), positive=True) != 0x4000):
        raise ProfileError('Current EXR II runtime requires a declared 16 KiB ROM reference')
    labels = firmware.get('entry_labels')
    if not isinstance(labels, dict) or not labels or any(number(a) & 1 or not isinstance(v, str) or not v for a, v in labels.items()):
        raise ProfileError('Invalid firmware entry labels')
    if len({number(a) for a in labels}) != len(labels):
        raise ProfileError('Duplicate normalized entry addresses')
    manifest = registry.mapped_manifest(entry)
    if manifest['source_sha256'] != entry['source']['sha256']:
        raise ProfileError('Manifest firmware identity mismatch')
    bias = number(firmware['flash_dat_bias'])
    if bias >= dat_ref['size']:
        raise ProfileError('Flash-storage DAT bias exceeds source')
    from tools.firmware_bytes import read_inverted_input
    try:
        flash_storage = read_inverted_input(relative_path(root, dat_ref['path']),
                                            size=dat_ref['size'], offset=bias)
    except (OSError, ValueError) as exc:
        raise ProfileError(f'Cannot read checked firmware container: {exc}') from exc
    if 'boot_layout' in firmware:
        from emulator.boards.profile_layout import boot_layout
        manifest = boot_layout(entry, firmware, manifest, flash_storage, root)
    for section in manifest['sections']:
        checked_bytes(root, dict(path=section['file'], size=section['size']))
        if not 0 <= section['address'] < size or section['address'] + section['size'] > size:
            raise ProfileError('Mapped section exceeds board DRAM')
    names = {s['name'] for s in manifest['sections']}
    validation = firmware['loader_validation']
    if number(validation['entry']) not in {number(a) for a in labels} or any(n not in names for n in validation['sections']):
        raise ProfileError('Loader validation requires known entry/section names')
    reset = firmware['reset_release']
    if number(reset['source']) >= 128:
        raise ProfileError('Reset release source exceeds interrupt-controller grammar')
    for key in ('register', 'mask', 'target'):
        number(reset[key], positive=True)
    runtime_firmware = deepcopy(firmware)
    runtime_firmware['rom'] = dict(rom)
    try:
        rom_path = registry.boot_rom_path(entry)
    except registry.BootRomMissing:
        # Only a start that runs the ROM reads the file: `rom_file` refuses then.
        pass
    else:
        runtime_firmware['rom']['path'] = str(rom_path.resolve().relative_to(root.resolve()))
    validate_graph(board)
    from emulator.boards.connections import validate_connections
    validate_connections(board)
    return ResolvedProfile(firmware_id, path, freeze(soc), freeze(board),
                           freeze(runtime_firmware), freeze(manifest), flash_storage, root, run_selection=selection,
                           reference_paths=freeze(source_paths),
                           firmware_inputs=declared_firmware_inputs(firmware))


def resolve(firmware_id=None, *, entry=None, configuration_id=None, overlays=(), private_overlays=(), root=ROOT):
    try:
        return _resolve(firmware_id, entry=entry, configuration_id=configuration_id, overlays=overlays,
                        private_overlays=private_overlays, root=root)
    except ProfileError:
        raise
    except (KeyError, TypeError, OSError, ValueError) as exc:
        raise ProfileError(f'Incomplete or malformed emulator profile: {exc}') from exc

