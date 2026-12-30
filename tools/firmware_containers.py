"""Extract verified outer container sections without inventing a load map."""
import hashlib
import json
from pathlib import Path
import re
import struct

ROOT = Path(__file__).resolve().parents[1]


def digest(data):
    return hashlib.sha256(data).hexdigest()


def ghs_lzss_decompress(data: bytes, expected_size: int) -> bytes:
    """Okumura 1989 / Green Hills CROM LZSS decompression (N=4096, F=18, T=2)."""
    N = 4096
    text_buf = bytearray(N)
    r = 4078
    out = bytearray()
    in_idx = 0
    in_len = len(data)
    flags = 0

    while len(out) < expected_size and in_idx < in_len:
        flags >>= 1
        if (flags & 256) == 0:
            flags = data[in_idx] | 0xff00
            in_idx += 1
        if flags & 1:
            if in_idx >= in_len:
                break
            c = data[in_idx]
            in_idx += 1
            out.append(c)
            text_buf[r] = c
            r = (r + 1) & 0xfff
        else:
            if in_idx + 1 >= in_len:
                break
            b0 = data[in_idx]
            b1 = data[in_idx + 1]
            in_idx += 2
            offset = b0 | ((b1 & 0xf0) << 4)
            length = (b1 & 0x0f) + 3
            for k in range(length):
                c = text_buf[(offset + k) & 0xfff]
                out.append(c)
                text_buf[r] = c
                r = (r + 1) & 0xfff
                if len(out) == expected_size:
                    break

    if len(out) != expected_size:
        raise ValueError(f"Decompressed size {len(out)} != expected {expected_size}")
    trailing = data[in_idx:]
    if trailing and set(trailing) != {0xff}:
        raise ValueError(f"Unconsumed trailing bytes in compressed stream: {len(trailing)}")
    return bytes(out)


def parse_ghs_secinfo(section_data, secinfo_offset, secinfo_size, rom_base):
    """Parse and validate the Green Hills .secinfo linked list."""
    if isinstance(secinfo_offset, str):
        secinfo_offset = int(secinfo_offset, 0)
    if isinstance(secinfo_size, str):
        secinfo_size = int(secinfo_size, 0)
    if isinstance(rom_base, str):
        rom_base = int(rom_base, 0)

    records = {}
    curr = secinfo_offset
    limit = secinfo_offset + secinfo_size
    while curr:
        if not (secinfo_offset <= curr < limit):
            raise ValueError(f"secinfo record pointer out of bounds: {curr:#x}")
        next_ptr, name_ptr, vaddr, sec_size, flags, rom_src = struct.unpack('<6I', section_data[curr:curr + 24])
        if name_ptr >= len(section_data):
            raise ValueError(f"secinfo name pointer out of bounds: {name_ptr:#x}")
        null_pos = section_data.find(b'\0', name_ptr)
        if null_pos < 0:
            raise ValueError(f"Unterminated string in secinfo table at {name_ptr:#x}")
        name = section_data[name_ptr:null_pos].decode('ascii')
        records[curr] = {
            'name': name,
            'vaddr': vaddr,
            'size': sec_size,
            'flags': flags,
            'rom_src': rom_src
        }
        curr = next_ptr

    result = []
    for offset, r in records.items():
        name = r['name']
        if name.startswith('.ROM.') and r['size'] > 0:
            clean_name = name[5:]
            target = records.get(r['rom_src'])
            if not target:
                raise ValueError(f"Missing target record for {name} at {r['rom_src']:#x}")
            section_offset = r['vaddr'] - rom_base
            packed_size = r['size']
            base = target['vaddr']
            size = target['size']
            executable = bool(target['flags'] & 1)
            compression = 'raw section bytes' if packed_size == size else 'ghs-lzss'
            result.append((clean_name, hex(section_offset), packed_size, hex(base), size, executable, compression))
    return result


def sections(entry, data):
    method = entry['unpack']['method']
    result = []
    if method == 'len-sections':
        previous = None
        for index, item in enumerate(entry['unpack']['sections']):
            header, start, size = item['header_offset'], item['dat_offset'], item['size']
            end = start + size
            if (header < 0 or start != header + 256 or size <= 0 or end > len(data)
                    or (previous is not None and header != previous)):
                raise ValueError('LEN section extent differs from the registry')
            raw_header, body = data[header:start], data[start:end]
            if digest(raw_header) != item['header_sha256'] or digest(body) != item['sha256']:
                raise ValueError('LEN section hash differs from the registry')
            if sum(body) != int(item['fields']['SUM']):
                raise ValueError('LEN section checksum differs')
            result.append((f'section-{index:02d}', start, end))
            previous = end
        if not result or previous != len(data):
            raise ValueError('LEN sections do not cover the container')
    elif method == 'sunp-container':
        def word(offset):
            return int.from_bytes(data[offset:offset + 4], 'little')
        if len(data) < 0x28 or not data.startswith(b'SUNP BURN FILE\0'):
            raise ValueError('SUNP container header differs')
        declared, hdr1, hdr2, main, end = (word(i) for i in (0x10, 0x14, 0x18, 0x1c, 0x24))
        if not (0 < hdr1 < hdr2 < main < end < declared <= len(data)):
            raise ValueError('SUNP container section extents differ')
        for offset, marker in ((hdr1, b'SUNP BURN HDR 1\0'), (hdr2, b'SUNP BURN HDR 2\0'),
                               (end, b'SUNP BURN HDR 3\0')):
            if data[offset:offset + len(marker)] != marker:
                raise ValueError('SUNP section signature differs')
        if data[main + 0x40:main + 0x58] != b'SPCA6500 V000\0DRAM CODE\0':
            raise ValueError('SUNP initialized image marker differs')
        result = [('header-1', hdr1, hdr2), ('header-2', hdr2, main),
                  ('initialized-image', main, end), ('trailer', end, len(data))]
    else:
        raise ValueError(f'Unsupported container method {method}')
    return result


def unpack(entry, data, output):
    output = Path(output)
    if output.exists():
        raise ValueError(f'{output} already exists')
    spans = sections(entry, data)
    output.mkdir(parents=True)
    records = []
    section_map = {}
    for name, start, end in spans:
        body = data[start:end]
        file = output / f'{name}.bin'
        file.write_bytes(body)
        records.append(dict(name=name, file=file.name, dat_offset=start, size=len(body), sha256=digest(body)))
        section_map[name] = body
    container_manifest = dict(firmware_id=entry['id'], source_sha256=entry['source']['sha256'],
                              method=entry['unpack']['method'], sections=records,
                              notes='Verified outer container sections; no executable load map or hardware behavior is asserted.')
    (output / 'container-manifest.json').write_text(json.dumps(container_manifest, indent=2) + '\n')

    exec_map = entry['unpack'].get('executable_mapping')
    if not exec_map:
        return container_manifest

    sec_idx = exec_map.get('section_index', 0)
    sec_name = f'section-{sec_idx:02d}'
    if sec_name not in section_map:
        raise ValueError(f'Container section {sec_name} not found')
    section_data = section_map[sec_name]

    parsed = parse_ghs_secinfo(section_data, exec_map['secinfo_offset'],
                               exec_map['secinfo_size'], exec_map['rom_base'])
    declared_sections = exec_map['sections']
    if len(declared_sections) != len(parsed):
        raise ValueError(f"Declared sections count {len(declared_sections)} != parsed count {len(parsed)}")

    for decl, (p_name, p_offset, p_packed_size, p_base, p_size, p_exec, p_comp) in zip(declared_sections, parsed):
        d_offset = int(decl['section_offset'], 0) if isinstance(decl['section_offset'], str) else decl['section_offset']
        po_int = int(p_offset, 0) if isinstance(p_offset, str) else p_offset
        d_base = int(decl['base'], 0) if isinstance(decl['base'], str) else decl['base']
        pb_int = int(p_base, 0) if isinstance(p_base, str) else p_base
        if (decl['name'] != p_name or d_offset != po_int or decl['packed_size'] != p_packed_size
                or d_base != pb_int or decl['size'] != p_size or decl['executable'] != p_exec
                or decl['compression'] != p_comp):
            raise ValueError(f"Declared section {decl['name']} differs from parsed secinfo")

    manifest_sections = []
    segments = []
    strings = []
    for decl in declared_sections:
        s_off = int(decl['section_offset'], 0) if isinstance(decl['section_offset'], str) else decl['section_offset']
        p_size = decl['packed_size']
        packed = section_data[s_off : s_off + p_size]
        if digest(packed) != decl['packed_sha256']:
            raise ValueError(f"Packed sha256 mismatch for section {decl['name']}")
        if decl['compression'] == 'raw section bytes':
            unpacked = packed
        elif decl['compression'] == 'ghs-lzss':
            unpacked = ghs_lzss_decompress(packed, decl['size'])
        else:
            raise ValueError(f"Unsupported compression {decl['compression']}")
        if digest(unpacked) != decl['sha256']:
            raise ValueError(f"Decompressed sha256 mismatch for section {decl['name']}")

        bin_file = output / f"{decl['name']}.bin"
        bin_file.write_bytes(unpacked)

        base_addr = int(decl['base'], 0) if isinstance(decl['base'], str) else decl['base']
        is_exec = decl['executable']
        segments.append((base_addr, unpacked, len(unpacked), 7 if is_exec else 6))
        strings.extend(f"{decl['name']}\t0x{base_addr + m.start():08x}\t{m.group().decode('ascii')}\n"
                       for m in re.finditer(rb'[\x20-\x7e]{4,}', unpacked))

        try:
            rel_file = str(bin_file.relative_to(ROOT))
        except ValueError:
            rel_file = str(bin_file)

        manifest_sections.append(dict(
            file=rel_file,
            name=decl['name'],
            address=base_addr,
            size=len(unpacked),
            sha256=digest(unpacked),
            executable=is_exec,
            compression=decl['compression'],
            section_offset=s_off,
            packed_size=p_size
        ))

    (output / 'strings.tsv').write_text(''.join(strings))

    from tools import firmware_registry as registry
    segments.sort(key=lambda s: s[0])
    entry_point = int(exec_map.get('entry_point', 0), 0) if isinstance(exec_map.get('entry_point', 0), str) else exec_map.get('entry_point', 0)
    elf_file = output / f"{entry['id']}.elf"
    elf_file.write_bytes(registry.elf(entry['cpu']['arch'], entry_point, segments))

    try:
        rel_elf = str(elf_file.relative_to(ROOT))
    except ValueError:
        rel_elf = str(elf_file)

    mapped_manifest = dict(
        firmware_id=entry['id'],
        source_sha256=entry['source']['sha256'],
        arch=entry['cpu']['arch'],
        aliases=registry.aliases(entry),
        elf=rel_elf,
        sections=manifest_sections,
        unmapped_BSS=[],
        notes='Verified Green Hills .secinfo table and Okumura LZSS decompression; static ROM layout.'
    )
    (output / 'manifest.json').write_text(json.dumps(mapped_manifest, indent=2) + '\n')
    return mapped_manifest


def verify(entry, data, output):
    output = Path(output)
    manifest = json.loads((output / 'container-manifest.json').read_text())
    if (manifest['firmware_id'] != entry['id'] or manifest['source_sha256'] != entry['source']['sha256']
            or manifest['method'] != entry['unpack']['method']):
        raise ValueError('Container manifest identity differs')
    spans = sections(entry, data)
    if len(spans) != len(manifest['sections']):
        raise ValueError('Container manifest section count differs')
    for (name, start, end), item in zip(spans, manifest['sections']):
        body = data[start:end]
        if (item != dict(name=name, file=f'{name}.bin', dat_offset=start, size=len(body), sha256=digest(body))
                or (output / f'{name}.bin').read_bytes() != body):
            raise ValueError(f'Container section {name} differs')
    return len(spans)
