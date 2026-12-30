"""Verified isolated-call inputs from native configurations or browser graphs."""
from dataclasses import dataclass, replace
from pathlib import Path
from typing import Callable

from tools.emulator.prepare import firmware_profile
from emulator.boards.profile import ResolvedProfile, number, thaw
from .images import load_section, load_file_section


@dataclass(frozen=True)
class RoutineProfile:
    firmware_id: str
    update_sha256: str
    ram_size: int
    cpu_model: str
    cores: int
    cbar: int | None
    rom_file: Path | None
    rom_address: int
    rom_sha256: str | None
    rom_size: int | None
    dram_alias: int | None
    sram_address: int | None
    sram_size: int | None
    vector_aliases: tuple[int, ...]
    interrupt_bases: tuple[int, ...]
    execution: dict | None
    sections: tuple
    section_bytes: Callable
    identity: dict


def _prepare_known(profile: ResolvedProfile | firmware_profile.ResolvedProfile) -> RoutineProfile:
    """Select a concrete checked input format before constructing the runner."""
    if isinstance(profile, ResolvedProfile):
        return RoutineProfile(profile.firmware_id, profile.update_sha256, profile.ram_size,
            profile.cpu_model, profile.cores, profile.cbar, profile.inputs.boot_rom,
            profile.rom_address, profile.rom_sha256, profile.rom_size, profile.dram_alias, profile.sram_address,
            profile.sram_size, profile.vector_aliases, profile.interrupt_bases, thaw(profile.execution), profile.sections,
            lambda section: load_section(profile, section),
            dict(firmware_id=profile.firmware_id, configuration_id=profile.configuration_id,
                 body_id=profile.body_id, update_sha256=profile.update_sha256,
                 rom_sha256=profile.rom_sha256))
    if isinstance(profile, firmware_profile.ResolvedProfile):
        soc = profile.soc
        if soc.get('runtime_abi') == 'armv8a-shared-v1':
            raise ValueError('Use explicit AArch64 routine preparation; a boot profile cannot imply caller state')
        application = soc.get('runtime_abi') == 'armv7a-unicorn-v1'
        if application:
            execution, rom_file, rom_address, rom_sha256, rom_size = None, None, 0, None, None
            alias, sram, sram_size, vectors = None, None, None, ()
        else:
            from .exr2 import execution_graph
            execution = execution_graph(profile, 'rom', (), 1)
            rom_file, rom_address, rom_sha256 = profile.rom_file, number(soc['rom_address']), profile.rom_hash
            rom_size = number(profile.firmware['rom']['size'])
            alias, sram, sram_size = (number(soc[k]) for k in ('dram_alias', 'sram_address', 'sram_size'))
            vectors = tuple(number(base) for base in soc['vector_aliases'])
        return RoutineProfile(profile.firmware_id, profile.manifest['source_sha256'], profile.ram_size,
            'cortex-a7' if application else 'cortex-r5f', soc['cores'] if application else len(execution['processors']),
            number(soc['cbar']) if application else None, rom_file, rom_address, rom_sha256,
            rom_size, alias, sram, sram_size, vectors,
            () if application else tuple(sorted(
                number(row['base']) for row in soc['blocks']
                if row['kind'] == 'interrupt-controller' and row.get('processor_core_id'))),
            execution, tuple(profile.manifest['sections']),
            lambda section: load_file_section(section, root=profile.root),
            dict(firmware_id=profile.firmware_id,
                 configuration_id=getattr(profile.run_selection, 'id', None)))
    raise TypeError('profile must be an explicitly resolved native configuration or browser graph')


def prepare(profile, *, stock_units=()) -> RoutineProfile:
    """Prepare an isolated caller with explicitly selected registered units."""
    result = _prepare_known(profile)
    units = tuple(stock_units)
    if any(type(unit) is not str or not unit for unit in units) or len(set(units)) != len(units):
        raise ValueError('Choose distinct registered stock unit names')
    if not units:
        return result
    from tools import firmware_registry as registry
    entry = registry.load(result.firmware_id)
    if result.update_sha256 != entry['source']['sha256']:
        raise ValueError('Caller stock units belong to a different update')
    sections = list(result.sections)
    additional = {}
    receipts = {}
    fields = ('name', 'address', 'size', 'sha256')
    for unit in units:
        if unit not in registry.unit_names(entry):
            raise ValueError('Unknown registered stock unit: ' + unit)
        manifest = registry.mapped_manifest(entry, unit=unit)
        if manifest['source_sha256'] != result.update_sha256:
            raise ValueError('Stock unit manifest belongs to a different update: ' + unit)
        receipts[unit] = [{key: row[key] for key in fields} for row in manifest['sections']]
        for section in manifest['sections']:
            if not 0 <= section['address'] < section['address'] + section['size'] <= result.ram_size:
                raise ValueError('Stock unit section is outside caller RAM: ' + section['name'])
            matches = [row for row in sections if row['name'] == section['name']]
            if matches:
                if len(matches) != 1 or any(matches[0][key] != section[key] for key in fields):
                    raise ValueError('Stock unit section conflicts with caller profile: ' + section['name'])
                continue
            sections.append(section)
            additional[section['name']] = section

    def section_bytes(section):
        if section['name'] in additional:
            if section != additional[section['name']]:
                raise ValueError('Caller stock section differs from its selected manifest')
            return load_file_section(section, root=registry.ROOT)
        return result.section_bytes(section)

    return replace(result, sections=tuple(sections), section_bytes=section_bytes,
                   identity={**result.identity, 'additional_stock_units': receipts})


def prepare_aarch64(firmware, *, sections, caller):
    """Registry-checked initialized images with an explicit synthetic caller.

    Allocation metadata stays in the receipt. It supplies neither backing nor
    default contents; BSS/data inputs must be passed separately as RAM fixtures.
    """
    from fujimod.emulator.aarch64_harness import Aarch64Image, Aarch64Inputs
    from tools import firmware_registry as registry
    entry = registry.load(firmware)
    if entry['cpu']['arch'] != 'aarch64':
        raise ValueError('AArch64 routine preparation requires registered AArch64 code')
    if not isinstance(caller, dict) or set(caller) != {'stack', 'stack_pointer', 'return_address', 'scratch'}:
        raise ValueError('Supply explicit AArch64 caller stack, stack_pointer, return_address and scratch')
    names = tuple(sections)
    if not names or len(set(names)) != len(names):
        raise ValueError('Choose distinct initialized section names')
    manifest = registry.mapped_manifest(entry)
    expected = entry['source'].get('original', entry['source'])['sha256']
    if manifest.get('arch') != 'aarch64' or manifest['source_sha256'] != expected:
        raise ValueError('AArch64 initialized manifest differs from registered source')
    images = []
    for name in names:
        matches = [section for section in manifest['sections'] if section['name'] == name]
        if len(matches) != 1:
            raise ValueError('Unknown initialized AArch64 section: ' + str(name))
        section = matches[0]
        data = load_file_section(section, root=registry.ROOT)
        images.append(Aarch64Image(name, section['address'], data, executable=section['executable']))
    # The registry normalizes source.sha256 to the original DAT. Only a
    # compressed source has a separate storage identity; otherwise record None.
    storage = entry['source'].get('storage')
    return Aarch64Inputs(images=tuple(images), **caller,
        identity=dict(firmware_id=firmware, source_sha256=expected,
                      compressed_source_sha256=None if storage is None else storage['sha256'],
                      declared_allocations=manifest.get('allocations', []),
                      preparation='registry-initialized-images-explicit-routine-caller'))
