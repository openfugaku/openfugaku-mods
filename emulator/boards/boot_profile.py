"""Boot EXR II from explicit processor/body inputs and a registered update.

Firmware diagnostic profiles are optional. Loader headers are transport data;
no device behavior is selected by a firmware address or uploaded-code signature.
"""
import hashlib
import json
import os
import struct
import tempfile

from tools import firmware_registry as registry
from tools.firmware_bytes import read_inverted_input
from .profile import (ROOT, ProfileError, freeze, number, relative_path, validate_graph)
from tools.emulator.prepare.firmware_profile import ResolvedProfile, declared_firmware_inputs


def resolve_boot(firmware_id, *, configuration_id=None, overlays=(), private_overlays=(), root=ROOT):
    root = root.resolve()
    entry = registry.load(firmware_id)
    from tools.emulator.prepare.run_configuration import resolve as resolve_run
    selection = resolve_run(configuration_id or entry.get('configuration_id') or firmware_id, overlays=overlays,
                            private_overlays=private_overlays, firmware_id=firmware_id, root=root)
    from tools.emulator.prepare.reference_profiles import resolve_parts
    references = resolve_parts(entry, firmware_profile_id=selection.preset.get('firmware_profile_id'),
        power_on_inputs=selection.power_on_inputs, root=root)
    raw, refs = references.raw, references.refs
    run_inputs = selection.firmware_inputs
    if run_inputs is not None and run_inputs['source_sha256'] != entry['source']['sha256']:
        raise ProfileError('Run firmware inputs differ from the registered update')
    soc, body = references.parts['soc'], references.parts['board']
    if 'usb_connected' in selection.preset:
        body.setdefault('inputs', {})['usb_connected'] = selection.preset['usb_connected']
    if soc.get('runtime_abi') == 'armv8a-shared-v1':
        from dataclasses import replace
        from .aarch64_profile import resolve
        profile = resolve(entry, soc, body, raw, refs, root, firmware=references.parts['firmware'])
        return replace(profile, run_selection=selection)
    if soc.get('runtime_abi') == 'armv7a-unicorn-v1':
        from .armv7a_profile import resolve
        from dataclasses import replace
        profile = resolve(entry, soc, body, raw, refs, root)
        return replace(profile, boot_inputs=freeze(dict(configuration_id=selection.id,
            overlays=list(overlays), private_overlays=list(private_overlays))), run_selection=selection)
    if soc.get('runtime_abi') == 'c5931-arm926-v1':
        from .c5931_profile import resolve
        from dataclasses import replace
        profile = resolve(entry, soc, body, raw, refs, root, firmware=references.parts.get('firmware'))
        return replace(profile, boot_inputs=freeze(dict(configuration_id=selection.id,
            overlays=list(overlays), private_overlays=list(private_overlays))), run_selection=selection)
    if (soc['id'] != body['soc_id'] or soc['runtime_abi'] != 'exr2-r5f-fixed-map-v1'
            or entry['cpu']['arch'] != 'arm32'):
        raise ProfileError('Incompatible processor/body/update')
    validate_graph(body)
    from .connections import validate_connections
    validate_connections(body)
    projected_firmware = references.parts['firmware']
    layout = nand_loader_layout(references.rom, body)
    bias = number(projected_firmware['flash_dat_bias'])
    flash = read_inverted_input(registry.source_path(entry), size=entry['source']['size'], offset=bias)
    # Registry decoding remains the sole compressed-stream decoder. Missing
    # products are regenerated from the update, never from a sibling profile.
    manifest = registry.mapped_manifest(entry)
    sections = []
    for item in layout['images']:
        offset = number(item['offset'])
        # Only explicitly sized transport slices are materialized. The ROM and
        # stock loader consume NAND themselves; inferred headers never size or
        # authorize any part of that execution path.
        address, size = number(item['address']), number(item['size'])
        if not size or offset + size > len(flash) or address + size > number(body['dram_address_space']['limit_bytes']):
            raise ProfileError('Update boot image exceeds flash/DRAM address space')
        data = flash[offset:offset + size]
        path = root / '.tools' / 'firmware' / firmware_id / 'emulator' / layout['name'] / (item['name'] + '.bin')
        path.parent.mkdir(parents=True, exist_ok=True)
        if not path.exists():
            # Walkthrough workers and other checkouts' runs publish the same
            # slice concurrently; a reader must never see a partial file.
            with tempfile.NamedTemporaryFile(dir=path.parent, prefix='.'+path.name+'.', delete=False) as staged:
                staged.write(data)
            os.replace(staged.name, path)
        elif path.read_bytes() != data:
            raise ProfileError('Existing boot image differs from update')
        sections.append(dict(name=item['name'], address=address, size=size,
                             file=str(path.relative_to(root)),
                             sha256=item.get('sha256') or hashlib.sha256(data).hexdigest(),
                             native_flash_offset=offset))
    # Some registry layouts already contain the native boot images. Verify
    # equality rather than duplicating or silently replacing their mappings.
    for section in manifest['sections']:
        duplicate = next((s for s in sections if s['name'] == section['name']), None)
        if duplicate is not None:
            if (duplicate['address'] != section['address'] or duplicate['size'] != section['size']
                    or relative_path(root, duplicate['file']).read_bytes()
                    != relative_path(root, section['file']).read_bytes()):
                raise ProfileError('Registry boot image differs from configured flash slice')
        else:
            sections.append(section)
    spans = sorted((s['address'], s['address'] + s['size']) for s in sections)
    if any(a[1] > b[0] for a, b in zip(spans, spans[1:])):
        raise ProfileError('Overlapping update boot images')
    reference = entry.get('boot_reference')
    rom = dict(projected_firmware['rom'])
    if reference is not None:
        # A nearest-family ROM is explicit registry policy, independent of the
        # borrowed body's wiring and of any kernel header recognition.
        from tools.emulator.prepare.firmware_profile import resolve
        hero = resolve(reference)
        if hero.soc['id'] != soc['id']:
            raise ProfileError('Boot reference belongs to a different processor')
        rom = dict(hero.firmware['rom'])
    elif 'path' not in rom:
        try:
            rom['path'] = str(registry.boot_rom_path(entry).resolve().relative_to(root))
        except registry.BootRomMissing:
            pass  # `ResolvedProfile.rom_file` refuses when something reads it.
    firmware = dict(rom=rom, rom_reference_firmware_id=reference, entry_labels=projected_firmware['entry_labels'],
                    flash_dat_bias=projected_firmware['flash_dat_bias'], loader_layout=layout['name'],
                    reset_release=projected_firmware.get('reset_release'), loader_validation=None,
                    limits=['Assumed hero boot ROM; synthetic calibration/storage; body wiring explicitly selected.'])
    if run_inputs is not None:
        firmware.update(run_inputs['firmware'])
    return ResolvedProfile(firmware_id, None, freeze(soc), freeze(body), freeze(firmware),
                           freeze({**manifest, 'sections': sections,
                                   'boot_header_diagnostics': header_diagnostics(flash, projected_firmware.get('diagnostic_headers', ()))}), flash, root,
                           boot_inputs=freeze(dict(configuration_id=selection.id, overlays=list(overlays), private_overlays=list(private_overlays))),
                           run_selection=selection, reference_paths=freeze(refs),
                           firmware_inputs=declared_firmware_inputs(references.parts['firmware']))


def nand_loader_layout(rom, body):
    """Select declared transport bytes from the same reset inputs as the ROM.

    This is the explicit loader-entry fixture, not a decoder or a signature
    check. The normal ROM path still reads the unmodified NAND bytes itself.
    """
    gpio = body['inputs']['gpio']
    port0 = number(gpio.get('gpio_inputs', {}).get('0', gpio.get('boot_gpio', 0xc00)))
    source = number(gpio.get('boot_source', 1)) & 7
    layout = (rom.get('nand_layouts') or {}).get(str(source)) if port0 & 0xc00 else None
    if layout is None:
        raise ProfileError('Reset inputs have no declared NAND loader layout')
    return layout


def header_diagnostics(flash, probes):
    """Observe an assumed header grammar; never select an execution mapping."""
    rows = []
    for probe in probes:
        offset, address = number(probe['offset']), number(probe['address'])
        raw = flash[offset:offset + 32]
        words = list(struct.unpack('<8I', raw)) if len(raw) == 32 else []
        rows.append(dict(name=probe['name'], flash_offset=offset, raw_hex=raw.hex(),
                         words=words, recognized=bool(words and words[1] == address
                             and words[3] == address + 0x20 and words[7] == 0xaaaaffff),
                         limit='Assumed kernel grammar only; not used to load or admit execution'))
    return rows


def discovery_mmio_gaps(profile):
    """Reserve the declared peripheral aperture minus the ABI's existing maps."""
    mapped = [(0xfff00000, 0x100000000), *[(a, a + n) for a, n in profile.extra_mmio_ranges]]
    gaps = []
    peripheral_floor = number(profile.soc['dram_alias']) + profile.ram_size
    rom_start = number(profile.soc['rom_address'])
    rom_end = rom_start + number(profile.soc['rom_size'])
    for row in profile.soc.get('discovery_mmio', ()):
        begin, size = number(row['address']), number(row['size'], positive=True)
        if (begin < peripheral_floor or begin & 0xfff or size & 0xfff or begin + size > 0xffff0000
                or (begin < rom_end and begin + size > rom_start)):
            raise ProfileError('Discovery aperture must be bounded peripheral pages below high vectors')
        spans = [(begin, begin + size)]
        for low, high in mapped:
            spans = [part for start, end in spans for part in
                     ((start, min(end, low)), (max(start, high), end)) if part[0] < part[1]]
        gaps.extend(spans)
    return tuple(gaps)
