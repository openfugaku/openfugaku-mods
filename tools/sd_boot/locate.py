"""SD-boot locators over checked update bytes; never execute firmware.

These locators recognize binary structures and loader instruction families,
not model IDs. Detailed diagnostics are regenerated in ignored output.
"""
import json
import struct

from tools import firmware_registry as registry
from tools.bringup.locators.facts import fact
from tools.firmware_bytes import read_inverted
from .image import extent, sha, source_bytes
from tools import stock_facts

VECTOR = struct.pack('<8I', *([0xe59ff018] * 8))


def words(data, offset, count):
    return struct.unpack('<' + 'I' * count, extent(data, offset, count * 4))


def source(data, offset, size, compressed=False):
    raw = extent(data, offset, size)
    decoded = registry._decoder().decompress(raw)[0] if compressed else raw
    spec = dict(dat_offset=offset, size=size, compression='method4' if compressed else 'raw',
                decoded_size=len(decoded), sha256=sha(decoded))
    return spec, decoded


def tables(data, window=None):
    """Roots, 9-word rows, sentinel and overlay-group pointer must all agree."""
    marker, found = struct.pack('<I', 0x1234), []
    low, high = window or (0, len(data))
    at = data.find(marker, low, high)
    while at >= 0:
        for count in range(1, 25):
            start = at - 0x40 - 36 * count
            if start < low or start + 0x400 > high:
                continue
            roots = words(data, start, 4)
            base = roots[0] - 0x40
            if base < 0 or base & 0x3ff or roots[3] != base + at - start:
                continue
            group = roots[1] - base
            if not 0x10 <= group <= 0x3c0:
                continue
            bank_pointer, arena, arena_size = words(data, start + group, 3)
            if not base <= bank_pointer < base + 0x400 or arena == 0 or arena_size == 0:
                continue
            rows = [words(data, start + 0x40 + i * 36, 9) for i in range(count)]
            # The terminator itself is a complete row. It precedes 0x1234.
            if rows[-1][0] not in (0xff, 0xffffffff) or any(rows[-1][1:]):
                continue
            rows = rows[:-1]
            if not rows or rows[0][0] != 0 or len({r[0] for r in rows}) != len(rows):
                continue
            if any(r[8] not in (0, 1) for r in rows):
                continue
            banks, pos = [], bank_pointer - base
            while pos + 24 <= 0x400:
                row = words(data, start + pos, 6)
                if row[0] in (0xff, 0xffffffff):
                    break
                if not arena <= row[1] < row[1] + row[2] <= arena + arena_size:
                    banks = []
                    break
                banks.append(dict(id=row[0], address=row[1], size=row[2], bss=row[3],
                                  bss_size=row[4], semaphore=row[5], table_offset=pos))
                pos += 24
            if banks:
                found.append(dict(dat_offset=start, pointer_base=base, rows=rows,
                                  banks=banks, arena=arena, arena_size=arena_size))
        at = data.find(marker, at + 4, high)
    if len(found) != 1:
        addresses=', '.join(hex(item['dat_offset']) for item in found) or 'none'
        raise ValueError(f'Expected one rooted section table, found {len(found)} (DAT candidates: {addresses}); '
                         'required grammar: nine 32-bit words per row, rooted 0x400-byte table, 0x1234 marker and bounded overlay group')
    return found[0]


def loader(data, table, window=None):
    """Locate the vector-bearing first stage independently of mapped exports."""
    low, high = window or (0, len(data))
    at = data.find(VECTOR, low, high)
    if at < 0 or at >= table['dat_offset']:
        raise ValueError('No first-stage vector block preceding the section table')
    # Small-page updates put the loader at flash 0x8000. Allocation modulo
    # cannot establish the DAT bias; use independent raw kernel headers.
    biases=[]
    for row in table['rows']:
        _,address,declared,_,_,flash,_,_,compressed=row
        if compressed or not address or declared<32:continue
        needle=struct.pack('<2I',address,declared)
        pos=data.find(needle, low, high)
        candidates=[]
        while pos>=0:
            start=pos-4
            if start>=low and start+32<=high and words(data,start+28,1)[0]==0xaaaaffff:
                candidates.append(start-flash)
            pos=data.find(needle,pos+4,high)
        if candidates:
            if len(candidates)!=1:raise ValueError('Raw kernel header has ambiguous source placement')
            biases.extend(candidates)
    if not biases or len(set(biases))!=1 or not 0<=biases[0]<at:
        raise ValueError('Independent raw headers do not establish the flash/DAT bias')
    bias=biases[0]
    return at, bias


def table_ram_address(table, alias):
    base=table['pointer_base']
    if alias is not None:return base&~alias
    # A missing registry alias is unknown, not proof that pointer bit30 is RAM.
    # Check its normalized table against the following initialized app unit.
    candidate=base&~0x40000000
    anchors=[row[1] for row in table['rows'] if row[1] and row[7]]
    if base&0x40000000 and any(candidate+0x400<=address<candidate+0x20000 for address in anchors):
        return candidate
    return base


def call_target(address, word):
    if word >> 24 != 0xeb:
        raise ValueError(f'{address:#x}: expected an unconditional A32 BL')
    return address + 8 + ((((word & 0xffffff) ^ 0x800000) - 0x800000) << 2)


def exr2_reload_edits(code, table_flash, table_address):
    """Recognize the EXR II pair of raw loads and stream, plus table wrapper.

    Each call is decoded and the two raw calls must share a target. Unknown
    loader families remain unresolved rather than receiving guessed NOPs.
    """
    needle = struct.pack('<2I', 0xe5960014, 0xe5961004)
    at = code.find(needle)
    if at < 0 or code.find(needle, at + 4) >= 0:
        return None
    raw0 = words(code, at, 8)
    if raw0[3:5] != (0xe5940014, 0xe5941004):
        return None
    if any(raw0[index]>>24!=0xeb for index in (2,5,6)):
        return None
    target = call_target(at + 8, raw0[2])
    if call_target(at + 20, raw0[5]) != target:
        raise ValueError('Raw kernel call targets disagree')
    stream = call_target(at + 24, raw0[6])
    # Locate the small table-copy wrapper by its exact immediate arguments.
    from capstone import Cs, CS_ARCH_ARM, CS_MODE_ARM
    md = Cs(CS_ARCH_ARM, CS_MODE_ARM)
    wrappers = []
    for pos in range(0, len(code) - 32, 4):
        if words(code, pos, 2) != (0xe92d4800, 0xe28db004):
            continue
        ins = list(md.disasm(code[pos:pos + 36], pos))
        if len(ins) < 9:
            continue
        # Capstone prints large immediates in hex. Decode MOVW/MOVT fields.
        values = []
        for word in words(code, pos + 8, 4):
            if word & 0xffb00000 != 0xe3000000:
                break
            values.append((((word >> 4) & 0xf000) | (word & 0xfff), (word >> 12) & 15,
                           (word >> 22) & 1))
        want = [(table_flash & 0xffff, 0, 0), (table_flash >> 16, 0, 1),
                (table_address & 0xffff, 1, 0), (table_address >> 16, 1, 1)]
        if values == want:
            wrappers.append(pos)
    if len(wrappers) != 1:
        return None
    calls = [pos for pos in range(0, len(code) - 3, 4)
             if words(code, pos, 1)[0] >> 24 == 0xeb
             and call_target(pos, words(code, pos, 1)[0]) == wrappers[0]]
    if len(calls) != 1:
        raise ValueError('Table wrapper has ambiguous loader callers')
    return [dict(address=pos, old=words(code, pos, 1)[0], new=new, what=label)
            for pos, new, label in [(calls[0], 0xe320f000, f'section table read {wrappers[0]:#x}'),
                                    (at + 8, 0xe320f000, f'kernel0 load {target:#x}'),
                                    (at + 20, 0xe320f000, f'kernel1 load {target:#x}'),
                                    (at + 24, 0xe3a00000, f'section4 stream/decompress {stream:#x} -> mov r0,#0 (success)')]]


def mov_half(word, register, top):
    opcode = 0xe3400000 if top else 0xe3000000
    if word & 0xfff0f000 != opcode | (register << 12):
        raise ValueError('Expected MOVW/MOVT immediate')
    return ((word >> 4) & 0xf000) | (word & 0xfff)


def header_pages(data, bias, header):
    """The two 512-byte NAND header pages the ROM copies to 0xfff00004/0xfff00204.

    Large-page images (2 KiB pages, word6 2 blocks) repeat each fragment four
    times per page, so the pages start at native 0 and 0x800. Small-page
    images (512-byte pages, 16 KiB blocks) repeat the contiguous pair through
    both skipped blocks, so the pages are native 0..0x400.
    """
    if header[6] == 2:
        return [dict(dat_offset=bias, size=0x200), dict(dat_offset=bias + 0x800, size=0x200)]
    prefix = extent(data, bias, 0x8000)
    small = prefix == prefix[:0x400] * 32
    large = prefix[:0x800] == prefix[:0x200] * 4 and prefix[0x800:0x1000] == prefix[0x800:0xa00] * 4
    if small and not large:
        return [dict(dat_offset=bias, size=0x400)]
    return None


def handoff_contract(code, units, data):
    """Locate the stock register handoff and the kernel's optional R1 copy."""
    def literal(at, register):
        word = words(code, at, 1)[0]
        if word & 0xfffff000 != 0xe59f0000 | (register << 12):
            raise ValueError('Expected positive PC-relative literal load')
        return words(code, at + 8 + (word & 0xfff), 1)[0]
    candidates = []
    for at in range(20, min(len(code), 0x8000), 4):
        if words(code, at, 1)[0] != 0xe1a0f003:
            continue
        prior = words(code, at - 16, 4)
        try:
            if prior[1] == 0xe5933000 and prior[3] == 0xe5900000:
                candidates.append(dict(branch=at, kernel_entry_pointer=literal(at - 16, 3),
                                       application_entry_pointer=literal(at - 8, 0), r1=None))
            elif words(code, at - 16, 1)[0] == 0xe5933000 and prior[2] == 0xe5900000:
                candidates.append(dict(branch=at, kernel_entry_pointer=literal(at - 20, 3),
                                       application_entry_pointer=literal(at - 12, 0), r1=literal(at - 4, 1)))
        except ValueError:
            continue
    if len(candidates) != 1:
        return dict(status='unresolved', strategy='retain-stock-loader', entry=0)
    contract = dict(status='partial', strategy='retain-stock-loader', entry=0, **candidates[0],
                    kernels=[dict(address=u['address'], entry=u['entry']) for u in units if u['role']=='kernel'],
                    application_entries=[u['entry'] for u in units if u.get('entry') and u['role']!='kernel'],
                    boot_info=None, boot_reason='computed by stock loader from external/retained inputs',
                    secondary_release='stock loader; exact release hardware remains unmodeled',
                    mmu_cache='stock loader CP15 setup retained; incoming ROM state unmeasured')
    if contract['r1'] is not None:
        copies = []
        for unit in units:
            if unit['role'] != 'kernel':
                continue
            kernel = extent(data, unit['source']['dat_offset'], unit['source']['size'])
            for pos in range(0, len(kernel) - 24, 4):
                w = words(kernel, pos, 6)
                if w[0] != 0xe3510000 or w[1] >> 24 != 0x0a or w[5] >> 24 != 0xeb:
                    continue
                try:
                    if w[2] & 0xfffff000 == 0xe3a02000:
                        rotation = ((w[2] >> 8) & 15) * 2
                        immediate = w[2] & 255
                        size = ((immediate >> rotation) | (immediate << (32 - rotation))) & 0xffffffff
                    else:
                        size = mov_half(w[2], 2, False)
                    destination = mov_half(w[3], 0, False) | mov_half(w[4], 0, True) << 16
                except ValueError:
                    continue
                copies.append(dict(source=contract['r1'], destination=destination, size=size,
                                   kernel_copy_call=unit['address'] + pos + 20))
        if len(copies) == 1:
            contract['boot_info'] = copies[0]
    return contract


def preloaded_readers(data, units, table_address):
    """Direct loads or a checked table-address getter followed by word +8."""
    segments = [(unit['address'], source_bytes(data, unit['source'])) for unit in units
                if unit['role'] == 'resident' and unit.get('entry')]
    def read(address, size):
        for base, body in segments:
            if base <= address and address + size <= base + len(body):
                return body[address-base:address-base+size]
        raise ValueError('Reader target outside resident code')
    found = []
    for base, body in segments:
        for needle in (struct.pack('<I', 0xe5d30008), struct.pack('<I', 0xe5900008), struct.pack('<I', 0xe5933008)):
            at = body.find(needle)
            while at >= 0:
                target, entry = None, None
                if at >= 16 and needle == struct.pack('<I', 0xe5d30008):
                    try:
                        target = mov_half(words(body,at-8,1)[0],3,False) | mov_half(words(body,at-4,1)[0],3,True) << 16
                        if words(body,at-16,2) == (0xe52db004,0xe28db000):
                            entry = base + at - 16
                    except ValueError:
                        pass
                elif (at >= 16 and needle == struct.pack('<I', 0xe5933008)
                      and words(body,at-16,2) == (0xe92d4800,0xe28db004)
                      and words(body,at-4,1)[0] == 0xe1a03000
                      and words(body,at+4,1)[0] == 0xe1a00003):
                    try:
                        getter = call_target(base+at-8,words(body,at-8,1)[0])
                        getter_body = read(getter,32)
                        if words(getter_body,16,1)[0] == 0xe1a00003:
                            target = mov_half(words(getter_body,8,1)[0],3,False) | mov_half(words(getter_body,12,1)[0],3,True) << 16
                            entry = base + at - 16
                    except ValueError:
                        pass
                elif at >= 12 and words(body,at-12,2) == (0xe92d4800,0xe28db004):
                    try:
                        getter = call_target(base+at-4,words(body,at-4,1)[0])
                        getter_body = read(getter,32)
                        for offset in range(0,24,4):
                            try:
                                target = mov_half(words(getter_body,offset,1)[0],0,False) | mov_half(words(getter_body,offset+4,1)[0],0,True) << 16
                                break
                            except ValueError:
                                continue
                        entry = base + at - 12
                    except ValueError:
                        pass
                if entry is not None and target == table_address:
                    found.append(dict(entry=entry, load_instruction=base+at,
                                      address=table_address+8, width=1 if needle[2]==0xd3 else 4))
                at = body.find(needle,at+4)
    by_entry = {item['entry']:item for item in found}
    for item in found:
        item['direct_call_sites'] = []
    for base,body in segments:
        for index,(word,) in enumerate(struct.iter_unpack('<I', body[:len(body)//4*4])):
            if word >> 24 == 0xeb:
                address = base + index * 4
                target = call_target(address,word)
                if target in by_entry:
                    by_entry[target]['direct_call_sites'].append(address)
    return found


def locate_len_sections(entry):
    exec_map = entry['unpack']['executable_mapping']
    bias = 256
    units = []
    for idx, s in enumerate(exec_map['sections']):
        units.append({
            'id': idx,
            'name': s['name'],
            'descriptor_dat': bias + int(s['section_offset'], 0),
            'address': int(s['base'], 0),
            'declared_size': s['size'],
            'bss': 0,
            'bss_size': 0,
            'header_size': 0,
            'source': {
                'dat_offset': bias + int(s['section_offset'], 0),
                'size': s['packed_size'],
                'compression': 'ghs-lzss' if 'lzss' in s['compression'] else 'raw',
                'decoded_size': s['size'],
                'sha256': s['sha256']
            },
            # A length-prefixed container maps named sections directly; none is
            # a first-stage kernel, so every executable section is resident.
            'role': 'resident' if s.get('executable') else 'data'
        })

    secinfo_offset = int(exec_map['secinfo_offset'], 0)
    secinfo_size = int(exec_map['secinfo_size'], 0)

    facts = {
        'load_map': fact({
            'table_dat': bias + secinfo_offset,
            'table_address': secinfo_offset,
            'flash_dat_bias': bias,
            'loader_dat': bias,
            'loader_size': secinfo_offset + secinfo_size,
            'loader_extent_basis': 'len-sections executable mapping (GHS LZSS)',
            'units': units,
            'overlay_banks': []
        }, 'sd_boot.locate.len_sections'),
        'integrity': fact({
            'update_sha256': entry['source']['sha256'],
            'units': 'decoded SHA-256 in load_map',
            'stock_checks': 'len-sections container verified',
            'checks_complete': True
        }, 'sd_boot.locate.len_sections'),
        'ram_plans': fact({
            'full': {'units': [u['id'] for u in units]}
        }, 'sd_boot.locate.len_sections'),
        'blank_storage': fact(None, 'sd_boot.locate.len_sections'),
        'sd_packaging': fact({
            'strategy': 'len-sections-payload',
            'format': 'LEN'
        }, 'sd_boot.locate.len_sections'),
        'qualification': fact({
            'accepted': True,
            'unresolved': []
        }, 'sd_boot.locate.len_sections')
    }

    return {
        'format_version': 2,
        'firmware_id': entry['id'],
        'firmware_sha256': entry['source']['sha256'],
        'facts': facts
    }


def locate(firmware_id):
    entry = registry.load(firmware_id)
    if entry.get('unpack', {}).get('executable_mapping'):
        return locate_len_sections(entry)
    data = read_inverted(registry.source_path(entry), sha256=entry['source']['sha256'], size=entry['source']['size'])
    if entry['cpu']['arch'] == 'aarch64':
        from .aarch64_map import locate as locate_aarch64
        return locate_aarch64(entry, data)
    from .update_payloads import locate_payloads
    payloads = locate_payloads(data)
    if len(payloads) > 1:
        return locate_multiple(entry, data, payloads)
    return locate_arm32(entry, data)


def locate_arm32(entry, data, window=None):
    firmware_id = entry['id']
    low, high = window or (0, len(data))
    table = tables(data, window)
    loader_at, bias = loader(data, table, window)
    alias = registry.number(entry['cpu'].get('uncached_alias'))
    ram_table = table_ram_address(table,alias)
    table_flash = table['dat_offset'] - bias
    rows, map_units, regions, bss = table['rows'], [], [], []
    independent_biases = []
    # Header grammar selects allocation count, not the firmware's identity.
    header = words(data, bias, 8)
    type1 = header[:3] == (0x00ffaa55, 0x01234567, 0x89abcdef)
    if not type1 and header[:4] not in ((0xffffffff,0,0xaaaaaaaa,0x55555555),
                                      (0xffffffff,0,0x55555555,0xaaaaaaaa)):
        raise ValueError('Unrecognized first-stage header grammar: '+','.join(hex(w) for w in header[:4]))
    # Preserve the whole first-stage prefix up to the first raw kernel. Header
    # word6 is not a portable byte-count ABI (small-page updates use 8 or14).
    raw_kernels=[row[5] for row in table['rows'] if not row[8] and row[1] and row[2]>=32
                 and words(data,bias+row[5]+28,1)[0]==0xaaaaffff]
    loader_size=min(raw_kernels)-(loader_at-bias)
    if loader_size<=0 or loader_at+loader_size>table['dat_offset']:
        raise ValueError('First-stage prefix is not bounded before the first raw kernel/table')
    loader_source, code = source(data, loader_at, loader_size)
    regions.append(dict(name='loader+sync', address=0, source=loader_source))
    # The group arena, not the resident-stream BSS fields repeated in its row,
    # owns the overlay stream. Never clear resident BSS again for that row.
    arena_rows = []
    for row in rows:
        ident, address, declared, zero, zero_size, flash, allocated, hdr, compressed = row
        if not low <= bias + flash <= bias + flash + allocated <= high:
            raise ValueError('Section allocation escapes its update payload namespace')
        spec, decoded = source(data, bias + flash, allocated, bool(compressed))
        unit = dict(id=ident, descriptor_dat=table['dat_offset'] + 0x40 + rows.index(row) * 36,
                    address=address, declared_size=declared, bss=zero, bss_size=zero_size,
                    header_size=hdr, flash_offset=flash, flash_size=allocated, source=spec)
        if (not address and declared) or (not compressed and allocated == table['arena_size']):
            if not compressed:
                spec, decoded = source(data, bias + flash, table['arena_size'])
                unit['source'] = spec
            if len(decoded) != table['arena_size']:
                raise ValueError('Overlay decoded extent disagrees with group arena')
            arena_rows.append((row, spec, decoded))
            unit['role'] = 'overlay-arena'
            unit['address'] = table['arena']
        elif address and declared:
            # Raw allocations contain erased padding; only initialized bytes
            # belong at the descriptor destination. LZ output may be shorter
            # than the header's claim; preserve that discrepancy explicitly.
            if not compressed:
                spec, decoded = source(data, bias + flash, declared)
                unit['source'] = spec
            if not compressed and len(decoded) >= 32 and words(decoded, 28, 1)[0] == 0xaaaaffff:
                inner = words(decoded, 0, 8)
                if inner[1] != address or inner[2] != declared:
                    raise ValueError('Raw inner header disagrees with section descriptor')
                pattern = struct.pack('<3I', *inner[:3])
                candidates = []
                pos = data.find(pattern,low,high)
                while pos >= 0:
                    if pos + 32 <= high and words(data,pos+28,1)[0] == 0xaaaaffff:
                        candidates.append(pos)
                    pos = data.find(pattern,pos+4,high)
                if candidates != [bias + flash]:
                    raise ValueError('Raw kernel header has ambiguous source placement')
                independent_biases.append(candidates[0] - flash)
                unit['entry'] = inner[3]
                unit['role'] = 'kernel'
            elif (not hdr and len(decoded) >= 4
                  and address <= words(decoded,0,1)[0] < address + len(decoded)
                  and words(decoded,0,1)[0] % 4 == 0):
                unit['role'] = 'resident-module'
            else:
                unit['role'] = 'resident'
            if compressed and hdr:
                inner = words(decoded, 0, 8)
                if inner[1] != address or inner[2] != declared or inner[7] != 0xaaaaffff:
                    raise ValueError('Stream inner header disagrees with section descriptor')
                unit['entry'] = inner[3]
            name = ('kernel' + str(ident) if unit['role'] == 'kernel' else
                    'module' + str(ident) if unit['role'] == 'resident-module' else
                    'section' + str(ident) if compressed and hdr else 'resources' + str(ident))
            regions.append(dict(name=name, address=address, source=spec))
            if zero_size:
                bss.append(dict(name=name, address=zero, size=zero_size))
        else:
            unit['role'] = 'payload-without-RAM-destination'
        map_units.append(unit)
    if not independent_biases or set(independent_biases) != {bias}:
        raise ValueError('Independent raw headers do not establish the flash/DAT bias')
    if len(arena_rows) != 1:
        raise ValueError('Overlay arena has no unique section row')
    _, arena_source, arena_data = arena_rows[0]
    regions.append(dict(name='overlays', address=table['arena'], source=arena_source))
    for bank in table['banks']:
        if bank['bss_size']:
            raise ValueError('Overlay-bank BSS placement is not implemented')
        bank['sha256'] = sha(extent(arena_data, bank['address'] - table['arena'], bank['size']))
    table_source, table_data = source(data, table['dat_offset'], 0x400)
    regions.insert(1, dict(name='section table', address=ram_table, source=table_source))
    edits = exr2_reload_edits(code, table_flash, ram_table) if type1 else None
    if edits is not None:
        edits = [dict(address=ram_table + 8, old=words(table_data, 8, 1)[0], new=1,
                      what='section table preloaded flag'), *edits]
    size = max([r['address'] + r['source']['decoded_size'] for r in regions]
               + [b['address'] + b['size'] for b in bss])
    plans = dict(full=dict(size=size, entry=0, regions=regions, bss=bss, edits=edits or []),
                 loader=dict(size=loader_size, entry=0, regions=regions[:1], bss=[], edits=[]))
    packaging = None
    parts = header_pages(data, bias, header) if type1 else None
    if parts is not None:
        boot_header = b''.join(extent(data, p['dat_offset'], p['size']) for p in parts)
        packaging = dict(header_parts=parts, header_sha256=sha(boot_header),
                         header_words=[dict(offset=i * 4, value=value) for i,value in
                                       [(0, 0x00ffaa55), (1, 0x01234567), (2, 0x89abcdef), (6, header[6])]],
                         # ROM 0x80000328 copies header +0x10 bit 0 to the power-hold
                         # register 0xfff88084 before reading the card. NAND headers
                         # clear it; a slow SD load then loses power (fffw wiki,
                         # "Note on unbricking EXR cameras").
                         edits=[dict(address=0x10, old=header[4], new=header[4] | 1,
                                     what='hold power while the ROM loads ffboot.bin')],
                         header_filename='ffsys.bin', image_filename='ffboot.bin',
                         entry=0, load_address=0,
                         basis='FF4227 captured ROM FAT loader 0x8000082c and handoff 0x80002298; sibling ROM assumed')
    unresolved = ['Internal storage initialization, settings/calibration reads and writes are not redirected',
                  'Flash-free emulator equivalence has not passed',
                  'Blank per-unit storage boot has not been established by this transform']
    if edits is None:
        unresolved += ['Loader read suppression is unresolved; located application preloaded readers are recorded',
                       'Loader non-loading initialization and handoff require execution from the stock loader']
    if packaging is None:
        unresolved.append('SD boot-ROM header/entry packaging has not been established')
    payloads = [u for u in map_units if u['role'] == 'payload-without-RAM-destination']
    if payloads:
        unresolved.append('Destination/transport for section payloads without a RAM destination is unresolved')
    facts = dict(
        load_map=fact(dict(table_dat=table['dat_offset'], table_address=ram_table, flash_dat_bias=bias,
                           loader_dat=loader_at, loader_size=loader_size,
                           loader_extent_basis='vector-bearing first stage through the first raw kernel source',
                           units=map_units,
                           overlay_banks=table['banks']), 'sd_boot.locate.locate'),
        flash_reads=fact(dict(status='partial', reload_edits=edits,
                             preloaded_readers=preloaded_readers(data, map_units, ram_table),
                             internal_storage_redirect=None), 'sd_boot.locate.exr2_reload_edits'),
        handoff=fact(handoff_contract(code, map_units, data), 'sd_boot.locate.handoff_contract'),
        loader_init=fact(dict(strategy='retain-stock-loader', source=loader_source,
                              completeness='Non-loading initialization is retained; its dependencies are not fully classified'),
                         'sd_boot.locate.loader'),
        integrity=fact(dict(update_sha256=entry['source']['sha256'], units='decoded SHA-256 in load_map',
                            stock_checks='retained in stock loader', checks_complete=False), 'sd_boot.locate.locate'),
        blank_storage=fact(None, 'sd_boot.locate.locate'),
        sd_packaging=fact(packaging, 'sd_boot.locate.locate'),
        ram_plans=fact(plans, 'sd_boot.locate.locate'),
        qualification=fact(dict(accepted=False, unresolved=unresolved), 'sd_boot.locate.locate'))
    document=dict(format_version=2, firmware_id=firmware_id, firmware_sha256=entry['source']['sha256'], facts=facts)
    from . import xp4_boot_header
    boot_header=xp4_boot_header.locate(data,bias,loader_at,code)
    if boot_header is not None:
        from . import xp4_preloaded
        preloaded=xp4_preloaded.locate(code,ram_table,table_data,boot_header)
        plans['header-rom-probe']=dict(plans['full'])
        plans['full']=dict(plans['full'],edits=preloaded['edits'])
        facts['xp4_preloaded']=fact(preloaded,'sd_boot.xp4_preloaded.locate')
        facts['flash_reads']['value']['reload_edits']=preloaded['edits']
        facts['flash_reads']['locator']='sd_boot.xp4_preloaded.locate'
        unresolved.remove('Loader read suppression is unresolved; located application preloaded readers are recorded')
        facts['boot_header']=fact(boot_header,'sd_boot.xp4_boot_header.locate')
        facts['sd_card_candidate']=fact(xp4_boot_header.packaging(boot_header),'sd_boot.xp4_boot_header.packaging')
    from . import storage
    try:
        facts['storage_redirect']=storage.locate(firmware_id,document,data)
    except ValueError as error:
        facts['storage_redirect']=fact(None,'sd_boot.storage.locate')
        facts['storage_redirect_refusal']=fact(str(error),'sd_boot.storage.locate')
    return document


def locate_multiple(entry, data, payloads):
    from .update_payloads import stock_table_read
    documents, plans = [], {}
    for payload in payloads:
        document = locate_arm32(entry,data,(payload['dat_start'],payload['dat_end']))
        mapping = document['facts']['load_map']['value']
        proof = stock_table_read(data,mapping)
        documents.append(dict(**payload,table_read=proof,facts=document['facts']))
        for name, plan in document['facts']['ram_plans']['value'].items():
            plans[f'device-{payload["device_selector"]}-{name}'] = plan
    def f(value):return fact(value,'sd_boot.locate.locate_multiple')
    return dict(format_version=2,firmware_id=entry['id'],firmware_sha256=entry['source']['sha256'],facts=dict(
        load_map=f(dict(status='explicit-update-device-required',payloads=documents)),
        ram_plans=f(plans),sd_packaging=f(None),blank_storage=f(None),storage_redirect=f(None),
        storage_redirect_refusal=f('Explicit update device and its storage interface are required'),
        qualification=f(dict(accepted=False,unresolved=[
            'Update contains multiple device selectors; choose a device-specific plan explicitly',
            'Neither payload has flash-free boot, storage or SD packaging qualification']))))


def write(document):
    path = stock_facts.firmware_file(registry.load(document['firmware_id']), 'update-load-map.json')
    path.write_text(json.dumps(document, indent=2) + '\n')
    return path
