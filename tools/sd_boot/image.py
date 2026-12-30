"""Static, fact-driven update-to-RAM transform. No CPU or device imports.

Firmware-specific addresses, extents and verified edits belong in update-load-map.json,
not here. Packaging is deliberately separate from RAM placement.
"""
import hashlib
import json
import os
from pathlib import Path

from tools import firmware_registry as registry
from tools.bringup.locators.facts import is_fact
from tools.firmware_bytes import read_inverted
from tools import stock_facts


def sha(data):
    return hashlib.sha256(data).hexdigest()


def extent(data, offset, size):
    if type(offset) is not int or type(size) is not int or offset < 0 or size < 0 or offset + size > len(data):
        raise ValueError(f'Invalid source extent {offset!r}+{size!r} in {len(data):#x} bytes')
    return data[offset:offset + size]


def source_bytes(inverted, spec):
    data = extent(inverted, spec['dat_offset'], spec['size'])
    if spec['compression'] == 'method4':
        data, header = registry._decoder().decompress(data)
        if header['packed_size'] > spec['size']:
            raise ValueError('Compressed stream exceeds its allocated extent')
    elif spec['compression'] != 'raw':
        raise ValueError('Unsupported compression: ' + spec['compression'])
    if len(data) != spec['decoded_size'] or sha(data) != spec['sha256']:
        raise ValueError('Decoded source differs from its located fact')
    if 'initialized_prefix' in spec:
        prefix = spec['initialized_prefix']
        selected = extent(data, 0, prefix['size'])
        if sha(selected) != prefix['sha256'] or any(data[prefix['size']:]):
            raise ValueError('Initialized prefix or zero decoded suffix differs from fact')
        data = selected
    return data


def load_facts(firmware_id, facts_path=None):
    entry = registry.load(firmware_id)
    path = Path(facts_path) if facts_path is not None else stock_facts.firmware_file(entry, 'update-load-map.json')
    document = json.loads(path.read_text())
    if (document['format_version'] != 2 or document['firmware_id'] != firmware_id
            or document['firmware_sha256'] != entry['source']['sha256']):
        raise ValueError('SD-boot facts do not identify this registered update')
    if not all(is_fact(item) for item in document['facts'].values()):
        raise ValueError('SD-boot fact must carry value, locator and execution confirmation')
    inverted = read_inverted(registry.source_path(entry), sha256=entry['source']['sha256'],
                             size=entry['source']['size'])
    return entry, document, inverted



def build(firmware_id, variant='full', *, managed_data=None, facts_path=None):
    entry, document, inverted = load_facts(firmware_id, facts_path)
    plans = document['facts']['ram_plans']['value']
    if variant == 'ram-storage':
        from . import storage
        base, _, _ = build(firmware_id, 'full', facts_path=facts_path)
        config = document['facts'].get('storage_redirect', {}).get('value')
        if config is None:
            reason=document['facts'].get('storage_redirect_refusal',{}).get('value','no verified interface')
            raise ValueError('RAM storage interfaces are not located: '+reason)
        key = sha(json.dumps(config, sort_keys=True).encode())[:16]
        return storage.build(base, document, inverted, registry.ROOT / '.tools/sd-transform/compile' / firmware_id / key,
                             managed_data=managed_data), document, inverted
    if managed_data is not None:
        raise ValueError('Managed storage input requires the ram-storage variant')
    if variant not in plans:
        raise ValueError(f'{firmware_id}: no located {variant} plan; choose explicitly from: '+', '.join(plans))
    if 'units' in plans[variant] or entry.get('unpack', {}).get('method') == 'len-sections':
        manifest = registry.mapped_manifest(entry)
        max_addr = max(s['address'] + s['size'] for s in manifest['sections'] if s['address'] < 0xc0000000)
        buf = bytearray(max_addr)
        for s in manifest['sections']:
            if s['address'] < 0xc0000000:
                data = (registry.ROOT / s['file']).read_bytes()
                buf[s['address']:s['address'] + len(data)] = data
        data_bytes = bytes(buf)
        manifest_dict = {
            'layout': [{'name': s['name'], 'ram': hex(s['address']), 'end': hex(s['address'] + s['size'])} for s in manifest['sections']],
            'edits': [],
            'entry': int(entry.get('unpack', {}).get('executable_mapping', {}).get('entry_point', '0x2000'), 0),
            'bytes': len(data_bytes),
            'sha256': sha(data_bytes),
        }
        from fujimod import recovery
        result = recovery.RamImage(data_bytes, manifest_dict)
    else:
        from fujimod import recovery
        result = recovery.transform(inverted, plans[variant])
    result.manifest.update(firmware=firmware_id, firmware_sha256=entry['source']['sha256'], variant=variant,
                           facts_sha256=sha(json.dumps(document, sort_keys=True).encode()),
                           qualification=document['facts']['qualification']['value'])
    return result, document, inverted


def write(output, result, document, inverted):
    from fujimod import recovery
    files, unresolved = recovery.package(result, document['facts']['sd_packaging']['value'], inverted)
    return write_files(output,result,files,unresolved)


def write_files(output, result, files, unresolved):
    output = Path(output)
    previous = output / 'manifest.json'
    if previous.exists() and json.loads(previous.read_text()).get('firmware') != result.manifest['firmware']:
        raise ValueError('Output belongs to a different firmware')
    if not files and any((output / name).exists() for name in ('ffsys.bin', 'ffboot.bin')):
        raise ValueError('Output contains stale SD packaging; use a fresh directory')
    output.mkdir(parents=True, exist_ok=True)
    for name, data in files.items():
        if Path(name).name != name:
            raise ValueError('Packaging filename is not a basename')
        (output / name).write_bytes(data)
    # The raw artifact remains usable for entry-stub execution independently of
    # whether the SD ROM's filename/header convention has been established.
    # A complete card's ffboot.bin is the same bytes: link it instead of
    # writing a second 32 MB copy.
    ram = output / 'ram.bin'
    ram.unlink(missing_ok=True)
    same = next((name for name, data in files.items() if data == result.data), None)
    try:
        if same is None:
            raise OSError('no identical packaged file')
        os.link(output / same, ram)
    except OSError:
        ram.write_bytes(result.data)
    manifest = dict(result.manifest, packaging_error=unresolved,
                    files={name:dict(bytes=len(data), sha256=sha(data))
                           for name,data in {'ram.bin':result.data, **files}.items()})
    (output / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    return manifest
