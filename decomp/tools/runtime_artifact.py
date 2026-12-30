"""Serialize checked ELF relocation facts for FujiMod's Rust runtime installer.

The builder writes a metadata file alongside the binary image. Metadata rendering
updates the build receipt after Rust placement; instruction relocation is in Rust.
"""
from copy import deepcopy
from hashlib import sha256
import io
import json
from pathlib import Path
import struct
import zlib

from elftools.elf.elffile import ELFFile
from elftools.elf.relocation import RelocationSection
from fujimod import usb

UNCACHED = 0x40000000


def metadata(build_dir, manifest):
    if manifest.get('arch') == 'aarch64':
        from decomp.tools.runtime_artifact_aarch64 import metadata as aarch64_metadata
        return aarch64_metadata(build_dir, manifest)
    source = Path(build_dir)
    region = manifest['regions'][0]
    original = int(region['address'], 16)
    data = (source / region['file']).read_bytes()
    if sha256(data).hexdigest() != region['sha256']:
        raise ValueError('Prepared runtime bytes differ from their manifest')
    elf_bytes = (source / 'mods.elf').read_bytes()
    if sha256(elf_bytes).hexdigest() != manifest['runtime']['elf_sha256']:
        raise ValueError('Prepared runtime ELF differs from its manifest')
    elf = ELFFile(io.BytesIO(elf_bytes))
    if elf['e_machine'] != 'EM_ARM' or elf.elfclass != 32 or not elf.little_endian:
        raise ValueError('Runtime artifact requires a little-endian ARM32 ELF')
    if manifest['mode'] != 'runtime' or len(manifest['regions']) != 1:
        raise ValueError('Runtime artifact requires one runtime region')

    def moved(value):
        return original <= (value & ~UNCACHED) <= original + len(data)

    records, hook_moves, split_hooks = [], {}, {}
    def record(destination, kind, value, moves, pair=None):
        records.append(dict(destination=destination, kind=kind, value=value,
                            moves=moves, pair=pair))
    found = False
    for relocations in elf.iter_sections():
        if not isinstance(relocations, RelocationSection):
            continue
        target = elf.get_section(relocations['sh_info'])
        symbols = elf.get_section(relocations['sh_link'])
        if target.name == '.x70mod.hooks':
            for relocation in relocations.iter_relocations():
                offset = relocation['r_offset'] - target['sh_addr']
                if offset % 20 != 8:
                    continue
                if relocations.is_RELA():
                    raise ValueError('Runtime hooks require ARM REL relocations')
                kind, site, value = struct.unpack_from('<3I', target.data(), offset - 8)
                symbol = symbols.get_symbol(relocation['r_info_sym'])
                relocation_kind = relocation['r_info_type']
                if relocation_kind in (2, 38):
                    hook_moves[site] = moved(symbol['st_value'])
                elif relocation_kind in (43, 44) and kind == 3:
                    if site in split_hooks:
                        raise ValueError('Duplicate runtime pointer instruction site')
                    split_hooks[site] = (relocation_kind, value, symbol['st_value'], relocation['r_info_sym'])
                else:
                    raise ValueError('Unsupported runtime hook relocation')
            continue
        if not target['sh_flags'] & 2 or not moved(target['sh_addr']):
            continue
        found = True
        if relocations.is_RELA():
            raise ValueError('Runtime artifact requires ARM REL relocations')
        rows = list(relocations.iter_relocations())
        pointer_pairs = {(row['r_offset'] & ~UNCACHED) - original: row for row in rows
                         if row['r_info_type'] in (43, 44)}
        paired = set()
        for offset, low in sorted(pointer_pairs.items()):
            if offset in paired:
                continue
            high = pointer_pairs.get(offset + 4)
            symbol = symbols.get_symbol(low['r_info_sym'])
            if (low['r_info_type'] == 43 and high is not None and high['r_info_type'] == 44
                    and high['r_info_sym'] == low['r_info_sym']):
                if not 0 <= offset <= len(data) - 8 or offset % 4:
                    raise ValueError('Relocation outside the prepared payload')
                record(dict(image=offset), 'arm_mov32', 0, moved(symbol['st_value']),
                       dict(image=offset + 4))
                paired.update((offset, offset + 4))
            elif moved(symbol['st_value']):
                # A lone MOVW or MOVT has no pair to carry a relocation. Stock
                # targets keep their linked half and need no runtime change.
                raise ValueError('Runtime MOVW/MOVT relocation to a moving symbol has no adjacent pair')
            else:
                paired.add(offset)
        for relocation in rows:
            offset = (relocation['r_offset'] & ~UNCACHED) - original
            if not 0 <= offset <= len(data) - 4 or offset % 4:
                raise ValueError('Relocation outside the prepared payload')
            kind = relocation['r_info_type']
            if kind in (43, 44):
                if offset not in paired:
                    raise ValueError('Runtime MOVW/MOVT relocation is outside its pair')
                continue
            symbol = symbols.get_symbol(relocation['r_info_sym'])
            word = struct.unpack_from('<I', data, offset)[0]
            destination = dict(image=offset)
            moves = moved(symbol['st_value'])
            if kind in (2, 38):
                record(destination, 'arm_abs32', word, moves)
            elif kind == 3:
                record(destination, 'arm_rel32', (word + original + offset) & 0xffffffff, moves)
            elif kind in (28, 29):
                # The linker can replace either a call or a tail branch to
                # an unresolved weak symbol with a NOP.
                if (word == 0xe320f000 and symbol['st_shndx'] == 'SHN_UNDEF'
                        and symbol['st_info']['bind'] == 'STB_WEAK' and symbol['st_value'] == 0):
                    continue
                displacement = (word & 0xffffff) << 2
                if displacement & 0x2000000:
                    displacement -= 0x4000000
                record(destination, 'arm_call' if kind == 28 else 'arm_jump24',
                       original + offset + displacement, moves)
            elif kind != 40:  # R_ARM_V4BX carries no address.
                raise ValueError(f'Unsupported prepared runtime relocation {kind}')
    if not found:
        raise ValueError('Runtime ELF has no retained relocations; prepare it again')
    indices = {int(word['address'], 16): i for i, word in enumerate(manifest['words'])}
    consumed = set()
    for site, (kind, low, symbol_value, symbol_index) in sorted(split_hooks.items()):
        if site in consumed:
            continue
        high = split_hooks.get(site + 4)
        if kind != 43 or high is None or high[0] != 44 or high[2:] != (symbol_value, symbol_index):
            raise ValueError('Runtime pointer hook needs adjacent MOVW/MOVT records for one symbol')
        if site not in indices or site + 4 not in indices:
            raise ValueError('Runtime pointer metadata has no selected word write')
        if any(int(manifest['words'][indices[address]]['new'], 16) != expected
               for address, expected in ((site, low), (site + 4, high[1]))):
            raise ValueError('Runtime pointer hook differs from its ELF instruction')
        record(dict(hook=indices[site]), 'arm_mov32', 0, moved(symbol_value), dict(hook=indices[site + 4]))
        consumed.update((site, site + 4))
    hooks = []
    for index, word in enumerate(manifest['words']):
        address, old, value = (int(word[key], 16) for key in ('address', 'old', 'new'))
        hooks.append(dict(address=address, old=old, new=value))
        if address in consumed:
            continue
        moves = hook_moves.get(address, False)
        if word['kind'] in ('b', 'bl', 'insn', 'insn_call', 'override-entry'):
            displacement = (value & 0xffffff) << 2
            if displacement & 0x2000000:
                displacement -= 0x4000000
            record(dict(hook=index), 'arm_call' if value & 0x1000000 else 'arm_jump24',
                   address + displacement, moves or word['kind'] == 'override-entry')
        elif word['kind'] == 'word':
            record(dict(hook=index), 'arm_abs32', value, moves)
        else:
            raise ValueError(f'Unsupported runtime word kind {word["kind"]}')
    runtime = manifest['runtime']
    for index, fini in enumerate(manifest.get('finis', [])):
        value = int(fini['address'], 16)
        record(dict(image=runtime['finis_offset'] + 4 * index), 'arm_abs32', value, moved(value))
    layout = runtime['state_layout']

    def runtime_int(name, default):
        value = runtime.get(name)
        return default if value is None else int(value, 0) if isinstance(value, str) else int(value)

    return dict(version=1, link_base=original, alignment=manifest['region']['alignment'],
                capacity=int(manifest['region']['size'], 16), hooks=hooks, relocations=records,
                hook_table=dict(offset=runtime['words_offset'], address_bytes=4),
                control=dict(control_offset=runtime['control_offset'], state_offset=runtime['state_offset'],
                    magic_offset=layout['magic'], nonce_offset=layout['nonce'], token_offset=layout['token'], operation_offset=None,
                    inits_done_offset=layout['inits_done'], installed_offset=layout['installed'],
                    magic=int(runtime['magic'], 16),
                    nonce=int(runtime['nonce'], 16), core=runtime_int('core', 0x4003),
                    init_count=runtime['inits_count'],
                    operations=runtime['operations'], read_alias=runtime_int('read_alias', UNCACHED),
                    code_size=runtime['code_size'],
                    mailbox=dict(offset=layout['control_mailbox'], size=layout['control_mailbox_size'],
                        nonce=0, operation=4, status=8, result=12, words_new=16, words_old=20,
                        core=24, token=28, inits_done=32, finis_done=36, live=40)))


def prepare(build_dir, manifest):
    facts = metadata(build_dir, manifest)
    raw = (json.dumps(facts, indent=2) + '\n').encode()
    path = Path(build_dir) / 'runtime-image.json'
    path.write_bytes(raw)
    manifest['runtime_image'] = dict(file=path.name, sha256=sha256(raw).hexdigest())


def check_extension_pair(build_dir, manifest, data, base):
    """Validate an existing pack, without changing its CRC or fixed imports.

    The pack's relocation list moves its own storage, not resident imports.
    Rebasing only the resident or just replacing the pack CRC is unsafe.
    """
    pack = manifest.get('extensions')
    if not pack:
        return
    name = pack['file']
    if Path(name).name != name or name in ('', '.', '..'):
        raise ValueError('Invalid extension pack path')
    raw = (Path(build_dir) / name).read_bytes()
    if sha256(raw).hexdigest() != pack['sha256']:
        raise ValueError('Extension pack differs from prepared manifest')
    if len(raw) < 32:
        raise ValueError('Truncated extension pack')
    magic, version, crc, resident_size = struct.unpack_from('<4I', raw)
    if magic != 0x50584d46 or version != 1 or not 0 < resident_size <= len(data):
        raise ValueError('Invalid extension pack resident header')
    if base != int(manifest['regions'][0]['address'], 16):
        raise ValueError('Extension pack has no resident-import relocation metadata')
    if zlib.crc32(data[:resident_size]) != crc:
        raise ValueError('Placed resident bytes do not match the prepared extension pack')


def load(build_dir, manifest, *, capacity=None):
    region = manifest['regions'][0]
    data = (Path(build_dir) / region['file']).read_bytes()
    if sha256(data).hexdigest() != region['sha256']:
        raise ValueError('Prepared runtime bytes differ from their manifest')
    check_extension_pair(build_dir, manifest, data, int(region['address'], 16))
    artifact = manifest['runtime_image']
    if Path(artifact['file']).name != artifact['file']:
        raise ValueError('Invalid runtime artifact path')
    raw = (Path(build_dir) / artifact['file']).read_bytes()
    if sha256(raw).hexdigest() != artifact['sha256']:
        raise ValueError('Prepared runtime artifact differs from its manifest')
    facts = json.loads(raw)
    if capacity is not None:
        facts['capacity'] = capacity
    return usb.RuntimeImage(data, json.dumps(facts))


def render(image, manifest, out):
    """Write a placed receipt from Rust's image, updating metadata addresses."""
    result = deepcopy(manifest)
    facts = json.loads(image.metadata)
    base, size = facts['link_base'], facts['capacity']
    original = int(manifest['regions'][0]['address'], 16)
    data = bytes(image.data)
    delta = base - original
    if manifest.get('extensions') and delta:
        raise ValueError('Extension pack has no resident-import relocation metadata')
    alias = facts['control']['read_alias']
    def address(value):
        return value + delta if original <= (value & ~alias) <= original + len(data) else value
    for key in ('menu_text', 'menu_rows', 'qfn_text'):
        if 'storage_address' in result.get(key, {}):
            result[key]['storage_address'] = f"0x{address(int(result[key]['storage_address'], 16)):08x}"
    for asset in result.get('menu_artwork', {}).get('assets', []):
        asset['resource'] = address(asset['resource'])
    for word, placed in zip(result['words'], facts['hooks'], strict=True):
        word['new'] = f"0x{placed['new']:08x}"
    for entry in (*result.get('inits', []), *result.get('finis', [])):
        entry['address'] = f"0x{address(int(entry['address'], 16)):08x}"
        if 'subscriber' in entry:
            entry['subscriber'] = f"0x{address(int(entry['subscriber'], 16)):08x}"
    runtime = result['runtime']
    runtime['state_address'] = f"0x{address(int(runtime['state_address'], 16)):08x}"
    for symbol in result['symbols']:
        for key in ('address', 'load_address'):
            if key in symbol:
                symbol[key] = f'0x{address(int(symbol[key], 16)):08x}'
    for override in result['overrides']:
        override['address'] = f"0x{address(int(override['address'], 16)):08x}"
    result['region'] = dict(address=f'0x{base:08x}', size=f'0x{size:x}',
                            used=f'0x{len(data):x}', alignment=manifest['region']['alignment'])
    region = result['regions'][0]
    region.update(address=f'0x{base:08x}', file=f'region-{base:08x}.bin', sha256=sha256(data).hexdigest())
    result['sections'] = {}
    destination = Path(out)
    destination.mkdir(parents=True, exist_ok=True)
    (destination / region['file']).write_bytes(data)
    raw = (json.dumps(facts, indent=2) + '\n').encode()
    (destination / 'runtime-image.json').write_bytes(raw)
    result['runtime_image'] = dict(file='runtime-image.json', sha256=sha256(raw).hexdigest())
    (destination / 'manifest.json').write_text(json.dumps(result, indent=2) + '\n')
    return base, data, result


def place(build_dir, manifest, base, size, out, nonce):
    if nonce != int(manifest['runtime']['nonce'], 16):
        raise ValueError('Runtime nonce differs from prepared image')
    image = load(build_dir, manifest, capacity=size).relocate(base)
    check_extension_pair(build_dir, manifest, bytes(image.data), base)
    return render(image, manifest, out)
