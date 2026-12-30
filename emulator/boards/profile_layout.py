"""Assemble explicitly selected registry units and firmware flash-storage slices.

Only ignored, regenerable slice files are materialized for the existing
manifest consumer. There is no header decoder, model switch or section rename.
"""
import os
import re
import sys
import tempfile
from pathlib import Path


def boot_layout(entry, firmware, manifest, flash_storage, root):
    from tools import firmware_registry as registry
    from .profile import ProfileError, number
    layout = firmware.get('boot_layout')
    if layout is None:
        return manifest
    root = Path(root).resolve()
    sections, selected_units = [], set()
    for item in layout['units']:
        unit = item['unit']
        if unit == 'main' or unit in selected_units or unit not in registry.unit_names(entry):
            raise ProfileError('Boot layout requires unique explicit sibling units')
        selected_units.add(unit)
        value = registry.mapped_manifest(entry, unit=unit)
        if value.get('unit') != unit or value['source_sha256'] != entry['source']['sha256']:
            raise ProfileError('Boot unit manifest identity differs')
        # This remains the registry's unit decoder/validator, not a second one.
        if value != registry.mapped_manifest(entry, unit=unit):
            raise ProfileError('Boot unit manifest differs from registry resolution')
        sections.extend(value['sections'])
    for item in layout['flash_slices']:
        fields = {'name', 'offset', 'size', 'address', 'sha256'}
        if not isinstance(item, dict):
            raise ProfileError('Boot flash slice must be an object')
        unknown = set(item) - fields
        if unknown:
            raise ProfileError(
                f'Unknown boot flash slice fields: {sorted(unknown)}; build artifact paths are derived')
        if set(item) != fields:
            raise ProfileError('Boot flash slice requires name, offset, size, address and sha256')
        name = item['name']
        if not isinstance(name, str) or not re.fullmatch(r'[a-z][a-z0-9_-]*', name):
            raise ProfileError('Boot flash slice name must be a safe identifier')
        offset = number(item['offset'])
        size = number(item['size'], positive=True)
        address = number(item['address'])
        digest = item['sha256']
        if size == 0 or offset + size > len(flash_storage):
            raise ProfileError('Boot firmware flash-storage slice exceeds firmware')
        data = flash_storage[offset:offset + size]
        tools_root = (root / '.tools').resolve()
        firmware_root = (root / '.tools' / 'firmware').resolve()
        if not firmware_root.is_relative_to(tools_root):
            raise ProfileError('Boot flash slice output must be a firmware build artifact')
        generated_root = (firmware_root / entry['id']).resolve()
        if not generated_root.is_relative_to(firmware_root):
            raise ProfileError('Boot flash slice output must be a firmware build artifact')
        path = (generated_root / 'emulator' / f'{name}.bin').resolve()
        if not path.is_relative_to(generated_root):
            raise ProfileError('Boot flash slice output must be a firmware build artifact')
        item_file = (Path('.tools/firmware') / path.relative_to(firmware_root)).as_posix()
        if path.exists() and path.read_bytes() != data:
            raise ProfileError('Existing boot slice differs; regenerate in a fresh build location')
        if not path.exists():
            path.parent.mkdir(parents=True, exist_ok=True)
            with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as handle:
                temporary = handle.name
                handle.write(data)
            try:
                # A concurrent materialization can only install the same verified bytes.
                if sys.platform == 'emscripten':
                    # One synchronous Python worker owns this in-memory FS;
                    # Emscripten has no os.link. Exclusive creation retains
                    # the refusal to replace an existing different slice.
                    with path.open('xb') as target:
                        target.write(data)
                else:
                    os.link(temporary, path)
            except FileExistsError:
                if path.read_bytes() != data:
                    raise ProfileError('Concurrent boot slice materialization differs')
            finally:
                os.unlink(temporary)
        sections.append(dict(name=name, address=address, size=size,
                             file=item_file, sha256=digest, native_flash_offset=offset))
    sections.extend(manifest['sections'])
    if len({s['name'] for s in sections}) != len(sections):
        raise ProfileError('Boot layout section names must be unique')
    spans = sorted((s['address'], s['address'] + s['size']) for s in sections)
    if any(lo < previous_hi for (_, previous_hi), (lo, _) in zip(spans, spans[1:])):
        raise ProfileError('Boot layout contains overlapping mapped sections')
    return {**manifest, 'sections': sections}
