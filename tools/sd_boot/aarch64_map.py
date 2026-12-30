"""Mixed-width, rooted AArch64 cold-load descriptors and reset copy proof.

This is a static initialized-region RAM candidate with source-checked reset
preload selection. ROM entry and later flash dependencies remain unqualified.
"""
import struct

from tools.bringup.locators.facts import fact
from .image import extent, sha
from .locate import source


def qwords(data, at, count):
    return struct.unpack('<' + 'Q' * count, extent(data, at, count * 8))


def tables(data):
    found = []
    marker = struct.pack('<Q', 0x1234)
    at = data.find(marker)
    while at >= 0:
        for count in range(1, 25):
            start = at - 0x50 - count * 64
            if start < 0 or start + 0x800 > len(data):
                continue
            roots = qwords(data, start, 4)
            base = roots[0] - 0x50
            if base < 0 or base & 0x7ff or roots[3] != base + at - start:
                continue
            if roots[2] not in (0, 1 << 32):
                continue
            raw = [qwords(data, start + 0x50 + n * 64, 8) for n in range(count)]
            if raw[-1] != (0xffffffff, 0, 0, 0, 0, 0, 0, 0):
                continue
            raw = raw[:-1]
            if not raw or raw[0][0] != 0 or len({r[0] for r in raw}) != len(raw):
                continue
            if any(r[0] > 255 or r[4] >> 32 or r[7] not in (0, 1) for r in raw):
                continue
            rows = [[r[0], r[1], r[2], r[3], r[4], r[5], r[6] & 0xffffffff,
                     r[6] >> 32, r[7]] for r in raw]
            table = dict(dat_offset=start, pointer_base=base, rows=rows,
                         maintenance=bool(roots[2] >> 32), banks=[])
            if roots[1]:
                group = roots[1] - base
                if not 0x20 <= group <= 0x7d0:
                    continue
                pointer, arena, size = qwords(data, start + group, 3)
                pos = pointer - base
                if not arena or not size or not group + 24 <= pos < 0x800:
                    continue
                while pos + 40 <= 0x800:
                    ident, address, length, bss, packed = qwords(data, start + pos, 5)
                    if ident == 0xffffffff:
                        break
                    if ident > 255 or not arena <= address < address + length <= arena + size:
                        table['banks'] = []
                        break
                    table['banks'].append(dict(id=ident, address=address, size=length, bss=bss,
                        bss_size=packed & 0xffffffff, semaphore=packed >> 32, table_offset=pos))
                    pos += 40
                else:
                    continue
                if not table['banks']:
                    continue
                table.update(arena=arena, arena_size=size)
            elif not table['maintenance']:
                continue
            found.append(table)
        at = data.find(marker, at + 8)
    return found


def reset_copy(code, table, bias):
    """Validate the stock table-pointer install and exact 0x800-byte copy."""
    from capstone import Cs, CS_ARCH_ARM64, CS_MODE_ARM
    md = Cs(CS_ARCH_ARM64, CS_MODE_ARM)
    md.skipdata = True
    ins = list(md.disasm(code, 0))
    matches = []
    base_page, base_low = table['pointer_base'] & ~0xfff, table['pointer_base'] & 0xfff
    for n in range(len(ins) - 9):
        want = [('adrp', f'x0, #{table["dat_offset"] - bias:#x}'), ('add', 'x0, x0, #0'),
                ('bl', None), ('mov', 'x3, #0'), ('mov', 'w2, #0x800'), ('mov', 'x1, x0'),
                ('adrp', f'x0, #{base_page:#x}'), ('add', f'x0, x0, #{base_low:#x}'.replace('#0x0', '#0')),
                ('bl', None)]
        if all(x.mnemonic == m and (s is None or x.op_str == s) for x, (m, s) in zip(ins[n:], want)):
            matches.append(dict(address=ins[n].address, flash=table['dat_offset']-bias,
                destination=table['pointer_base'], size=0x800, pointer_install_call=None,
                translate_call=ins[n+2].address, copy_call=ins[n+8].address,
                instructions=code[ins[n].address:ins[n+8].address+4].hex()))
    for n in range(4, len(ins) - 8):
        i = ins[n]
        if i.mnemonic != 'adrp' or i.op_str != f'x0, #{table["dat_offset"] - bias:#x}':
            continue
        prior, after = ins[n-4:n], ins[n+1:n+8]
        register = prior[0].op_str.split(',')[0]
        expected = [('adrp', f'{register}, #{table["pointer_base"] & ~0xfff:#x}'),
                    ('add', f'{register}, {register}, #{table["pointer_base"] & 0xfff:#x}'),
                    ('mov', f'x0, {register}')]
        # Capstone prints zero as #0, rather than #0x0.
        expected = [(m, s.replace('#0x0', '#0')) for m, s in expected]
        if [(x.mnemonic, x.op_str) for x in prior[:3]] != expected or prior[3].mnemonic != 'bl':
            continue
        wanted = [('add', 'x0, x0, #0'), ('bl', None), ('mov', 'x3, #0'),
                  ('mov', 'w2, #0x800'), ('mov', 'x1, x0'), ('mov', f'x0, {register}'), ('bl', None)]
        if all(x.mnemonic == m and (s is None or x.op_str == s) for x, (m, s) in zip(after, wanted)):
            matches.append(dict(address=prior[0].address, flash=table['dat_offset']-bias,
                destination=table['pointer_base'], size=0x800,
                pointer_install_call=prior[3].address, copy_call=after[-1].address,
                instructions=code[prior[0].address:after[-1].address+4].hex()))
    if len(matches) != 1:
        raise ValueError('No unique stock AArch64 reset copy for rooted cold table')
    return matches[0]


def locate(entry, data):
    candidates = tables(data)
    cold = [t for t in candidates if not t['maintenance']]
    if len(cold) != 1:
        raise ValueError(f'Expected one rooted AArch64 cold table, found {len(cold)}')
    table = cold[0]
    first = table['rows'][0]
    needle = struct.pack('<3Q', 0, first[1], first[2])
    positions, at = [], data.find(needle)
    while at >= 0:
        if at + 64 <= len(data) and qwords(data, at + 56, 1)[0] == 0xaaaaffff:
            positions.append(at)
        at = data.find(needle, at + 8)
    if len(positions) != 1:
        raise ValueError('Raw AArch64 loader header does not establish one DAT bias')
    bias = positions[0] - first[5]
    reset_signature = b''.join(struct.pack('<I', 0xaa1f03e0 | n) for n in range(1, 31))
    reset_at = data.find(reset_signature)
    if reset_at < bias or data.find(reset_signature, reset_at+4) >= 0 or (reset_at-bias) & 0xfff:
        raise ValueError('No unique aligned AArch64 reset register-clear sequence')
    reset_spec, code = source(data, reset_at, 0x20000)
    proof = reset_copy(code, table, bias)
    from .aarch64_reset import locate as locate_reset
    preload = locate_reset(code, table, proof)
    from . import xp5_boot_header
    header = xp5_boot_header.locate(data, bias, reset_at)
    regions = [dict(name='reset stage', address=0, source=reset_spec)]
    table_spec, _ = source(data, table['dat_offset'], 0x800)
    regions.append(dict(name='cold section table', address=table['pointer_base'], source=table_spec))
    units, bss, overlays, resident = [], [], [], []
    for n, row in enumerate(table['rows']):
        ident, address, declared, zero, zero_size, flash, allocated, header_size, compressed = row
        unit = dict(id=ident, descriptor_dat=table['dat_offset']+0x50+n*64, address=address,
                    declared_size=declared, bss=zero, bss_size=zero_size, flash_offset=flash,
                    flash_size=allocated, header_size=header_size)
        if not allocated:
            if declared or zero_size or header_size:
                raise ValueError('Empty AArch64 section declares initialized or zeroed bytes')
            # Optional descriptors may retain the encoded flag without any
            # allocation. There is no compressed stream to inspect.
            unit['source'] = source(data, bias+flash, 0)[0]
            unit['role'] = 'empty'
            units.append(unit)
            continue
        spec, decoded = source(data, bias+flash, allocated, bool(compressed))
        unit['source'] = spec
        if not address and compressed and len(decoded) == table['arena_size']:
            unit.update(role='overlay-arena', address=table['arena'])
            overlays.append(ident)
            regions.append(dict(name='overlays', address=table['arena'], source=spec))
            for bank in table['banks']:
                if bank['bss_size']:
                    raise ValueError('AArch64 overlay-bank BSS is not implemented')
                bank['sha256'] = sha(extent(decoded, bank['address']-table['arena'], bank['size']))
        elif address and declared:
            if not compressed:
                spec, decoded = source(data, bias+flash, declared)
                unit['source'] = spec
            if header_size or (not compressed and len(decoded) >= 64 and qwords(decoded, 56, 1)[0] == 0xaaaaffff):
                inner = qwords(decoded, 0, 8)
                if header_size not in (0, 64) or inner[1:3] != (address, declared) or inner[7] != 0xaaaaffff:
                    raise ValueError('AArch64 section inner header disagrees with descriptor')
                unit['entry'] = inner[3]
            if len(decoded) > declared:
                if any(decoded[declared:]):
                    raise ValueError('Nonzero decoded suffix outside initialized AArch64 section')
                spec['initialized_prefix'] = dict(size=declared, sha256=sha(decoded[:declared]))
                unit['zero_decoded_suffix'] = len(decoded)-declared
            unit['role'] = 'resident'
            resident.append((address, decoded[:declared]))
            regions.append(dict(name=f'section{ident}', address=address, source=spec))
            if zero_size:
                bss.append(dict(name=f'section{ident}', address=zero, size=zero_size))
        else:
            unit['role'] = 'payload-without-A53-RAM-destination'
        units.append(unit)
    if len(overlays) != 1:
        raise ValueError('No unique AArch64 overlay stream exactly matching its group arena')
    from .aarch64_cache import locate as locate_caches
    caches = locate_caches(resident, table['pointer_base'])
    for cache in caches:
        spec, _ = source(data, bias+cache['flash_offset'], cache['size'])
        regions.append(dict(name='controller payload cache', address=cache['address'], source=spec))
    size = max([r['address']+r['source'].get('initialized_prefix', {}).get('size',r['source']['decoded_size']) for r in regions]
               + [r['address']+r['size'] for r in bss])
    unresolved = ['Reset preload selection is static only; later flash accesses remain unqualified',
                  'Auxiliary processor, pre-reset register data and destinationless payload transports are unresolved',
                  'SD ROM container and entry contract are unresolved',
                  'Decoded zero suffix placement/timing is not execution validated',
                  'No flash-free boot or blank per-unit storage qualification']
    def f(value):
        return fact(value, 'sd_boot.aarch64_map.locate')
    return dict(format_version=2, firmware_id=entry['id'], firmware_sha256=entry['source']['sha256'], facts=dict(
        load_map=f(dict(table_dat=table['dat_offset'],table_address=table['pointer_base'],flash_dat_bias=bias,
                        row_size=64,table_size=0x800,overlay_row_size=40,reset_dat=reset_at,
                        reset_copy=proof,reset_preload=preload,preloaded_caches=caches,
                        maintenance_tables=[t for t in candidates if t['maintenance']],
                        units=units,overlay_banks=table['banks'])),
        ram_plans=f({'full':dict(size=size,entry=0,regions=regions,bss=bss,edits=preload['edits']),
                     'loader':dict(size=0x20000,entry=0,regions=regions[:1],bss=[],edits=[]),
                     'header-rom-probe':dict(size=size,entry=0,regions=regions,bss=bss,edits=[])}),
        boot_header=f(header),sd_card_candidate=f(xp5_boot_header.packaging(header)),
        flash_reads=f(dict(status='reset-preload-selection-only',reload_edits=preload['edits'],
                           preloaded_readers=[],internal_storage_redirect=None)),
        handoff=f(dict(status='static-preloaded-entries',strategy='retain-stock-reset-and-loader',entry=0)),
        loader_init=f(dict(strategy='retain-stock-reset-and-loader',source=reset_spec,completeness='Dependencies unresolved')),
        integrity=f(dict(update_sha256=entry['source']['sha256'],checks_complete=False)),
        blank_storage=f(None),sd_packaging=f(None),storage_redirect=f(None),
        storage_redirect_refusal=f('AArch64 storage interface is not located'),
        qualification=f(dict(accepted=False,unresolved=unresolved))))
