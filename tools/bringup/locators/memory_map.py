"""Static EXR II recording reservations and conservative DRAM exclusions.

Names provide candidates at every corpus grade. Mapped instructions and table
contents establish the layout; no firmware is executed and no USB is opened.
All intervals are half-open physical DRAM intervals, never allocation promises.
"""
import csv
import hashlib
import struct

from capstone.arm import ARM_CC_AL, ARM_CC_INVALID, ARM_SFT_LSR

from tools import firmware_registry as registry


def digest(data):
    return hashlib.sha256(data).hexdigest()


def merge(spans):
    result = []
    for lo, hi in sorted((a, b) for a, b in spans):
        if lo < 0 or hi <= lo:
            raise ValueError('Invalid memory interval')
        if result and lo <= result[-1][1]:
            result[-1][1] = max(result[-1][1], hi)
        else:
            result.append([lo, hi])
    return result


def complement(spans, limit, *, minimum=1, alignment=1):
    if limit <= 0 or minimum <= 0 or alignment <= 0 or alignment & (alignment-1):
        raise ValueError('Invalid DRAM interval policy')
    cursor, result = 0, []
    for lo, hi in [*merge(spans), [limit, limit]]:
        start = (cursor + alignment-1) & -alignment
        end = min(lo, limit) & -alignment
        if end-start >= minimum:
            result.append(dict(address=start, size=end-start))
        cursor = max(cursor, hi)
    return result


def physical(address, alias):
    if alias <= address < alias * 2:
        return address-alias
    return address


def reservation_span(address, size, stride, height, limit):
    """Exclude declared storage and a signed image view's possible footprint."""
    if not size:
        if stride and height:
            raise ValueError('Image view has no declared capacity')
        return None
    signed_height = height if height < 0x80000000 else height - 0x100000000
    other = address + stride*signed_height if stride and height else address
    low, high = min(address, other), max(address+size, other)
    if not 0 <= low < high <= limit:
        raise ValueError('Recording size/view footprint escapes DRAM')
    return [low, high]


def function_code(view, entry, maximum=0x2000):
    owner, end = view.function_at(entry)
    if owner != entry or not 0 < end-entry <= maximum:
        raise ValueError('Missing bounded function body')
    return view.instructions(entry, end-entry), dict(entry=entry, end=end,
        sha256=digest(view.read(entry, end-entry)), unit=view.unit)


def _sum(left, right, scale=1):
    return tuple(a + scale*b for a, b in zip(left, right))


def _getter(view, entry, stride, indirect=False):
    """Prove affine table addressing: common[g], extended[m*N+g-common]."""
    code, proof = function_code(view, entry, 0x100)
    tests = [i for i in code if i.mnemonic == 'cmp' and i.op_str.startswith('r0, #')]
    if len(tests) != 1 or not 1 <= tests[0].operands[1].imm < 128:
        raise ValueError('Group getter lacks a bounded common-table split')
    common_count = tests[0].operands[1].imm + 1
    answers, cells = [], set()
    for common in (True, False):
        known = {'r0': (0, 1, 0)}
        answer = None
        for ins in code:
            conditional = ins.cc not in (ARM_CC_AL, ARM_CC_INVALID)
            if conditional and (not common or ins.mnemonic.endswith('hi')):
                continue
            if common and ins.mnemonic == 'bls':
                break
            ops = ins.operands
            base = next((n for n in ('movw', 'movt', 'ldr', 'add', 'sub', 'rsb', 'lsl', 'mov')
                         if ins.mnemonic.startswith(n)), None)
            value = None
            reg = ins.reg_name(ops[0].reg) if ops and ops[0].type == 1 else None
            if base in ('mov', 'movw') and len(ops) == 2:
                value = (ops[1].imm, 0, 0) if ops[1].type == 2 else known.get(ins.reg_name(ops[1].reg))
            elif base == 'movt' and reg in known and ops[1].type == 2:
                old = known[reg]
                if old[1:] != (0, 0):
                    raise ValueError('Wide table constant overwrites an affine value')
                value = ((old[0] & 0xffff) | ops[1].imm << 16, 0, 0)
            elif base in ('add', 'sub', 'rsb', 'lsl') and len(ops) == 3:
                left = known.get(ins.reg_name(ops[1].reg))
                right = ((ops[2].imm, 0, 0) if ops[2].type == 2 else
                         known.get(ins.reg_name(ops[2].reg)))
                if left is not None and right is not None:
                    if base == 'lsl':
                        value = tuple(v << ops[2].imm for v in left)
                    elif base == 'rsb':
                        value = _sum(tuple(v << ops[2].shift.value for v in right), left, -1)
                    else:
                        value = _sum(left, right, (-1 if base == 'sub' else 1) << ops[2].shift.value)
            elif base == 'ldr' and len(ops) == 2 and ops[1].type == 3:
                mem = ops[1].mem
                if ins.reg_name(mem.base) == 'pc':
                    value = (view.words(ins.address+8+mem.disp, 1)[0], 0, 0)
                else:
                    left = known.get(ins.reg_name(mem.base))
                    right = known.get(ins.reg_name(mem.index)) if mem.index else (0, 0, 0)
                    if left is not None and right is not None:
                        address = _sum(_sum(left, right, 1 << ops[1].shift.value), (mem.disp, 0, 0))
                        if reg == 'r0' and indirect:
                            answer = address
                        elif address[1:] == (0, 0) and reg != 'r0':
                            cells.add(address[0])
                            value = (0, 0, 1)
            for written in ins.regs_access()[1]:
                known.pop(ins.reg_name(written), None)
            if value is not None:
                known[reg] = value
                if reg == 'r0' and not indirect:
                    answer = value
        if answer is None or answer[1] != stride:
            raise ValueError('Group getter lacks the checked record stride')
        answers.append(answer)
    common, extended = answers
    if common[2] or extended[2] <= 0 or extended[2] % stride or len(cells) != 1:
        raise ValueError('Group getter lacks a unique mode cell or mode stride')
    return dict(common=common[0], extended=extended[0]+common_count*stride,
                common_count=common_count, mode_groups=extended[2]//stride,
                mode_cell=next(iter(cells))), proof


def recording_tables(corpus):
    layout, getter = corpus.verified('record_object_group', lambda e: _getter(corpus, e, 16))
    candidates = list(corpus.families.find('record_object_group_name', firmware=corpus.entry['id'], unit=corpus.unit))
    seen = {c['key']['address'] for c in candidates}
    # The name family is absent on several bodies. Search checked instructions,
    # then require the same selector algebra and genuine client-name tables.
    needle = struct.pack('<I', 0xe3500000 | (layout['common_count']-1))
    for base, raw in corpus.regions:
        offset = raw.find(needle)
        while offset >= 0:
            address = base+offset
            if address % 4 == 0:
                try:
                    entry, end = corpus.function_at(address)
                    if address-entry <= 16 and end-entry <= 0x100 and entry not in seen:
                        candidates.append(dict(key=dict(address=entry, unit=corpus.unit), family=None))
                        seen.add(entry)
                except ValueError:
                    pass
            offset = raw.find(needle, offset+4)

    def name_probe(view, entry):
        value, proof = _getter(view, entry, 4, True)
        if any(value[k] != layout[k] for k in ('common_count', 'mode_groups', 'mode_cell')):
            raise ValueError('Name getter uses a different mode/group layout')
        labels = [cstring(view, p) for p in view.words(value['common'], value['common_count'])]
        if not {'JPEG', 'DMA'} <= set(labels):
            raise ValueError('Name table lacks the checked JPEG/DMA resource labels')
        return value, proof
    total = layout['common_count'] + layout['mode_groups']
    try:
        names, name_getter = corpus.verify_candidates('record_object_group_name', candidates, name_probe)
        name_layout = dict(kind='banked', common=names['common'], extended=names['extended'])
    except ValueError as error:
        # Earlier builds have a single English diagnostic label vector rather
        # than a per-mode Japanese getter. Label absence never hides sizes.
        labels = flat_names(corpus, total, layout['common_count'])
        name_getter = dict(banked_lookup_unavailable=str(error), flat_tables=labels)
        name_layout = dict(kind='flat', address=labels[0]['address']) if labels else dict(kind='unavailable')

    def selector(entry):
        code, proof = function_code(corpus, entry)
        initial = [i for i in code[:10] if i.mnemonic == 'cmp' and len(i.operands) == 2
                   and i.operands[1].type == 2]
        if len(initial) != 1 or not 0 < initial[0].operands[1].imm < 32:
            raise ValueError('Mode switch lacks its checked upper mode bound')
        modes = initial[0].operands[1].imm + 1
        reads = list(corpus.load_references(entry, min(0x30, proof['end']-entry)))
        if layout['mode_cell'] not in [a for _, a in reads]:
            raise ValueError('Mode switch uses a different mode cell')
        bounds = [i.operands[1].imm for i in code if i.mnemonic == 'cmp'
                  and len(i.operands) == 2 and i.operands[1].type == 2]
        calls = [i.operands[0].imm for i in code if i.mnemonic == 'bl']
        if total-1 not in bounds or getter['entry'] not in calls:
            raise ValueError('Mode switch disagrees with the group-table extent')
        return modes, proof
    modes, selection = corpus.verified('record_select_object_group_set', selector)
    layout.update(total_groups=total, mode_count=modes, names=name_layout)
    return layout, dict(group_getter=getter, name_getter=name_getter, mode_selection=selection)


def cstring(view, address):
    if not address:
        return ''
    raw = bytearray()
    for i in range(256):
        b = view.read(address+i, 1)
        if b == b'\0':
            return raw.decode('cp932', errors='replace')
        raw.extend(b)
    raise ValueError('Unterminated recording client name')


def flat_names(view, count, common):
    anchors = []
    for base, raw in view.regions:
        at = raw.find(b'ObjRecfrm\0')
        while at >= 0:
            anchors.append(base+at)
            at = raw.find(b'ObjRecfrm\0', at+1)
    result = []
    for base, raw in view.regions:
        for anchor in anchors:
            needle = struct.pack('<I', anchor)
            at = raw.find(needle)
            while at >= 0:
                address = base+at
                try:
                    labels = [cstring(view, p) for p in view.words(address, count)]
                    if (address % 4 == 0 and {'UniJpeg', 'UniMedia', 'ExeCpu'} <= set(labels[:common])
                            and sum(bool(s) for s in labels) > common
                            and all('\ufffd' not in s for s in labels)):
                        result.append(dict(address=address, size=count*4,
                                           sha256=digest(view.read(address, count*4)), labels=labels))
                except ValueError:
                    pass
                at = raw.find(needle, at+4)
    if len({tuple(r['labels']) for r in result}) > 1:
        raise ValueError('Conflicting flat recording label vectors')
    return result


def recording_reservations(corpus, dram_size):
    layout, proofs = recording_tables(corpus)
    alias = registry.number(corpus.entry['cpu']['uncached_alias'])
    all_spans, all_declared, modes, table_proofs = [], [], [], {}
    for mode in range(layout['mode_count']):
        clients, spans, declared = [], [], []
        for group in range(layout['total_groups']):
            common = group < layout['common_count']
            index = group if common else mode*layout['mode_groups']+group-layout['common_count']
            row = (layout['common'] if common else layout['extended']) + index*16
            name_layout = layout['names']
            name_at = ((name_layout['common'] if common else name_layout['extended']) + index*4
                       if name_layout['kind'] == 'banked' else
                       name_layout['address']+group*4 if name_layout['kind'] == 'flat' else None)
            if name_at is not None:
                table_proofs[name_at] = dict(address=name_at, size=4,
                    sha256=digest(corpus.read(name_at, 4)))
            raw = corpus.read(row, 16)
            handle, packed, share, entries = corpus.words(row, 4)
            count = packed & 0xffff
            if packed >> 16 or count > 4096 or not handle and count:
                raise ValueError(f'Invalid recording group header at {row:#x}')
            client = dict(group=group, name=cstring(corpus, corpus.words(name_at, 1)[0]) if name_at is not None else None,
                          common=common, semaphore=handle, count=count, shared_bucket=share,
                          table_address=row, entries_address=entries, reservations=[])
            table_proofs[row] = dict(address=row, size=16, sha256=digest(raw))
            if entries and count:
                raw = corpus.read(entries, count*28)
                table_proofs[entries] = dict(address=entries, size=len(raw), sha256=digest(raw))
                for slot in range(count):
                    words = corpus.words(entries+slot*28, 7)
                    kind, address, size, stride, width, height, flags = words
                    start = physical(address, alias)
                    if size and not 0 <= start < start+size <= dram_size:
                        raise ValueError(f'Recording reservation outside DRAM at {entries+slot*28:#x}')
                    item = dict(slot=slot+1, descriptor=entries+slot*28, kind=kind,
                                address=address, physical_address=start, size=size, stride=stride,
                                width=width, height=height, flags=flags)
                    span = reservation_span(start, size, stride, height, dram_size)
                    if size:
                        declared.append((start, start+size))
                        item['exclusion'] = span
                        spans.append(span)
                    client['reservations'].append(item)
            client['reservation_bytes'] = sum(r['size'] for r in client['reservations'])
            clients.append(client)
        canonical_handles = {}
        for client in clients:
            if client['semaphore']:
                canonical_handles.setdefault(client['semaphore'], client['group'])
        for client in clients:
            client['canonical'] = bool(client['semaphore']) and \
                canonical_handles[client['semaphore']] == client['group']
        occupied = merge(spans)
        declared_union = merge(declared)
        modes.append(dict(mode=mode, clients=clients, union=occupied, declared_union=declared_union,
                          declared_union_bytes=sum(b-a for a, b in declared_union),
                          logical_reservation_bytes=sum(c['reservation_bytes'] for c in clients),
                          union_bytes=sum(b-a for a, b in occupied)))
        all_spans.extend(spans)
        all_declared.extend(declared)
    occupied = merge(all_spans)
    declared = merge(all_declared)
    if not occupied:
        raise ValueError('Recording tables have no memory reservations')
    return dict(layout=layout, proofs=proofs, table_proofs=list(table_proofs.values()),
                modes=modes, union=occupied, union_bytes=sum(b-a for a, b in occupied),
                declared_union=declared, declared_union_bytes=sum(b-a for a, b in declared),
                envelope=[occupied[0][0], occupied[-1][1]],
                semantics='Fixed shared reservations; logical sizes overlap. No malloc-style free tail.')


def stored_constants(view, entry):
    code, proof = function_code(view, entry)
    found = []
    for ins, before, _ in view.dataflow(entry, proof['end']-entry):
        ops = ins.operands
        if ins.mnemonic != 'str' or len(ops) != 2 or ops[1].type != 3:
            continue
        value = before.get(ins.reg_name(ops[0].reg))
        if value is not None:
            found.append(dict(value=value[0], offset=ops[1].mem.disp,
                              base=ins.reg_name(ops[1].mem.base), site=ins.address))
    return found, proof


def main_heap(corpus, dram_size):
    def probe(view, entry):
        code, proof = function_code(view, entry, 0x100)
        cells = [(ins, a) for ins, a in view.load_references(entry, proof['end']-entry)
                 if ins.mnemonic == 'ldr' and ins.reg_name(ins.operands[1].mem.base) != 'pc']
        if len(cells) != 1:
            raise ValueError('sbrk lacks one initial-break pointer cell')
        cell = cells[0][1]
        start = physical(view.words(cell, 1)[0], registry.number(view.entry['cpu']['uncached_alias']))
        limits = set()
        for ins, before, _ in view.dataflow(entry, proof['end']-entry):
            if ins.mnemonic == 'cmp' and len(ins.operands) == 2 and ins.operands[1].type == 1:
                value = before.get(ins.reg_name(ins.operands[1].reg))
                if value and start < value[0] <= dram_size:
                    limits.add(value[0])
        if len(limits) != 1 or not any(i.mnemonic == 'add' and i.operands[-1].type == 2
                                     and i.operands[-1].imm == 32 for i in code):
            raise ValueError('sbrk lacks the checked break limit and 32-byte guard')
        return dict(address=start, size=next(iter(limits))-start, cursor_cell=cell,
                    end_guard=32), proof
    return corpus.verified_any_unit('dispatch_linear_heap_allocate', probe)


def graphics_heap(corpus, dram_size):
    alias = registry.number(corpus.entry['cpu']['uncached_alias'])
    def probe(view, entry):
        stores, proof = stored_constants(view, entry)
        matches = set()
        for base in stores:
            if base['offset'] != 20 or not alias <= base['value'] < alias+dram_size:
                continue
            for size in stores:
                if size['base'] == base['base'] and size['offset'] == 24 and 0 < size['value'] < dram_size:
                    if any(s['base'] == base['base'] and s['offset'] == 28 and s['value'] == 1 for s in stores):
                        matches.add((base['value']-alias, size['value']))
        if len(matches) != 1:
            raise ValueError('Graphics heap lacks one base/size/free chunk initializer')
        address, size = next(iter(matches))
        if address+size > dram_size:
            raise ValueError('Graphics heap escapes DRAM')
        return dict(address=address, size=size), proof
    return corpus.verified_any_unit('graphics_initialize_fixed_heap_pool', probe)


def cleared_buffer(corpus, symbol, dram_size):
    """A zero-fill with a constant DRAM destination establishes its full extent."""
    alias = registry.number(corpus.entry['cpu']['uncached_alias'])
    def probe(view, entry):
        _, proof = function_code(view, entry)
        spans = set()
        for site, target, args in view.call_arguments(entry, proof['end']-entry):
            address, size = args.get('r0'), args.get('r2')
            if address is None or size is None or args.get('r1') != 0:
                continue
            address = physical(address, alias)
            if 0x1000000 <= address < address+size <= dram_size and size >= 0x4000:
                spans.add((address, size, site, target))
        if len(spans) != 1:
            raise ValueError('Initializer lacks one constant external-buffer clear')
        address, size, site, target = next(iter(spans))
        return dict(address=address, size=size, clear_site=site, clear_target=target), proof
    return corpus.verified_any_unit(symbol, probe)


def configuration_buffer(corpus, dram_size):
    alias = registry.number(corpus.entry['cpu']['uncached_alias'])
    def probe(view, entry):
        stores, proof = stored_constants(view, entry)
        bases = {s['value']-alias for s in stores if alias+0x1000000 <= s['value'] < alias+dram_size}
        calls = list(view.call_arguments(entry, proof['end']-entry))
        sizes = {a['r2'] for _, _, a in calls if a.get('r1') == 0 and 0x100000 <= a.get('r2', 0) < dram_size}
        if len(bases) != 1 or len(sizes) != 1:
            raise ValueError('Configuration buffer lacks one stored base and full-clear bound')
        address, size = next(iter(bases)), next(iter(sizes))
        if address+size > dram_size:
            raise ValueError('Configuration buffer escapes DRAM')
        return dict(address=address, size=size), proof
    return corpus.verified_any_unit('initialize_cfgdata_ram', probe)


def face_buffers(corpus, dram_size):
    def probe(view, entry):
        _, proof = function_code(view, entry)
        calls = list(view.call_arguments(entry, proof['end']-entry))
        matches = []
        for site, _, a in calls:
            if not all(r in a for r in ('r0', 'r1', 'r2')):
                continue
            base, size, second = a['r0'], a['r1'], a['r2']
            if not 0x1000000 <= base < base+size == second < dram_size:
                continue
            tails = {b['r1'] for later, _, b in calls if later > site and 0 < b.get('r1', 0) <= size}
            if len(tails) == 1 and second+next(iter(tails)) <= dram_size:
                matches.append(dict(address=base, size=size+next(iter(tails)),
                                    primary_address=second, primary_size=next(iter(tails))))
        if len(matches) != 1:
            raise ValueError('Face initializer lacks paired contiguous buffer bounds')
        return matches[0], proof
    return corpus.verified_any_unit('initialize_face_recognition_resources', probe)


def font_overlay_bank(view, entry, alias, dram_size, guard=None):
    """The font overlay rows share one destination; the largest row bounds the bank.

    Selecting a UI language loads that row's pages over the bank, so every row's
    extent is reserved, not only the one the current language uses. A row in
    GUARDED_FONT_ROWS never loads on its body (a platform part the target
    requires sees to it), so it does not bound that body's bank. The action is
    one bounded function: a `cmp r0, #last` row bound, one LSR page shift and one
    indexed load from a 12-byte (source, pages, destination) row table.
    """
    code, proof = function_code(view, entry, 0x100)
    bounds = {ins.operands[1].imm for ins in code if ins.mnemonic == 'cmp' and len(ins.operands) == 2
              and ins.reg_name(ins.operands[0].reg) == 'r0' and ins.operands[1].type == 2}
    shifts = {ins.operands[-1].shift.value for ins in code
              if ins.operands and ins.operands[-1].shift.type == ARM_SFT_LSR}
    tables = set()
    for ins, before, _ in view.dataflow(entry, proof['end']-entry):
        if ins.mnemonic == 'ldr' and ins.operands[-1].type == 3 and ins.operands[-1].mem.index:
            base = before.get(ins.reg_name(ins.operands[-1].mem.base))
            if base is not None:
                tables.add(base[0])
    if len(bounds) != 1 or len(shifts) != 1 or len(tables) != 1:
        raise ValueError('Font overlay action lacks one bounded row table and page shift')
    table, count, page = tables.pop(), bounds.pop()+1, 1 << shifts.pop()
    rows = [view.words(table+12*i, 3) for i in range(count)]
    destinations = {physical(destination, alias) for _, _, destination in rows}
    if len(destinations) != 1 or not all(pages for _, pages, _ in rows):
        raise ValueError('Font overlay rows lack one destination and nonzero page counts')
    guarded = set(guard['rows']) if guard else set()
    if guard and (not guarded < set(range(count)) or guard['replacement'] in guarded
                  or guard['replacement'] not in range(count)):
        raise ValueError('Guarded font rows do not match the font overlay table')
    address = destinations.pop()
    size = max(pages for i, (_, pages, _) in enumerate(rows) if i not in guarded)*page
    if address+size > dram_size:
        raise ValueError('Font overlay bank escapes DRAM')
    result = dict(address=address, size=size, table=table, page_bytes=page,
                  rows=[dict(source=source, pages=pages) for source, pages, _ in rows])
    if guard:
        result.update(guarded_rows=sorted(guarded), guard_library=guard['library'])
    return result, proof


# Font rows a required platform part keeps from ever loading, by body. The part's
# hook at flashloader_overlay_action+0x8 (the row bound check, the one reader
# of the row table) replaces the guarded row before it is used, so only the
# remaining rows bound the bank. X30 1.03 row 1 is FONT_BIG5 (11 blocks, to
# 0x840000), requested only for UI language 6, Traditional Chinese;
# the next largest rows end at 0x7c0000.
GUARDED_FONT_ROWS = {
    'x30-103': dict(rows=(1,), replacement=5, library='memory/exr2/language-font-row'),
}


def language_font_bank(corpus, dram_size):
    """The EXR II font overlay action, found through its curated name family."""
    alias = registry.number(corpus.entry['cpu']['uncached_alias'])
    guard = GUARDED_FONT_ROWS.get(corpus.entry['id'])
    return corpus.verified_any_unit('flashloader_overlay_action',
                                    lambda view, entry: font_overlay_bank(view, entry, alias, dram_size, guard))


def render_surface_reservations(corpus, dram_size, table):
    """Fixed scanout and EGL backing addresses used by render_manage_surface."""
    view = corpus.in_unit('main')
    alias = registry.number(corpus.entry['cpu']['uncached_alias'])
    data = view.read(table, 6 * 16)
    sizes = {}
    for width, height, left, right, backing in struct.iter_unpack('<HHIII', data):
        size = width * height * 4
        if not size:
            raise ValueError('Stock render surface has no dimensions')
        for address in (left, right, backing):
            start = physical(address, alias)
            if not 0 < start < start + size <= dram_size or start & 3:
                raise ValueError('Stock render surface escapes DRAM or is unaligned')
            sizes[start] = max(sizes.get(start, 0), size)
    return [dict(name=f'render_surface_{index}', address=start, size=size)
            for index, (start, size) in enumerate(sorted(sizes.items()))], dict(
                unit=view.unit, table=table, sha256=digest(data), stages=6, bytes_per_pixel=4)


def fixed_reservations(corpus, dram_size):
    """Keep failures explicit; no missing heap becomes an entirely free range."""
    reservations, failures, proofs = [], [], {}
    operations = {
        'main_heap': lambda: main_heap(corpus, dram_size),
        'graphics_heap': lambda: graphics_heap(corpus, dram_size),
        'font_library': lambda: cleared_buffer(corpus, 'ov48b_initialize_font_library', dram_size),
        'language_fonts': lambda: language_font_bank(corpus, dram_size),
        'usb_debug_ring': lambda: cleared_buffer(corpus, 'register_usb_debug_callbacks', dram_size),
        'dispatch_packet': lambda: cleared_buffer(corpus, 'dispatch_initialize_packet', dram_size),
        'configuration': lambda: configuration_buffer(corpus, dram_size),
        'face': lambda: face_buffers(corpus, dram_size),
    }
    for name, operation in operations.items():
        try:
            value, proof = operation()
        except (ValueError, KeyError, OSError) as error:
            failures.append(dict(locator=name, reason=str(error)))
        else:
            reservations.append(dict(name=name, **value))
            proofs[name] = proof
    surface_table = {'x70-110': 0x00b6447c, 'xe2-411': 0x00b856a0}.get(corpus.entry['id'])
    if surface_table is not None:
        surfaces, proofs['render_surfaces'] = render_surface_reservations(
            corpus, dram_size, surface_table)
        reservations.extend(surfaces)
    if corpus.entry['id'] == 'x70-110':
        # Overlay 4b addresses these buffers directly through the uncached
        # alias. They do not appear in the recording group descriptors.
        # The lower bound is the secondary name table. The upper bound is
        # the end of the last 10,000-entry, 60-byte directory record table.
        start, end = 0x1e1f0000, 0x1e74fd80 + 10000 * 60
        if end > dram_size:
            failures.append(dict(locator='wireless_catalog', reason='Wireless catalog escapes DRAM'))
        else:
            reservations.append(dict(name='wireless_catalog', address=start, size=end - start))
            proofs['wireless_catalog'] = dict(
                unit='overlay4b', primary_reset=0x01e686c4, primary_reset_store=0x01e687a8,
                primary_records=0x5e340000, secondary_names=0x5e1f0000,
                final_records=0x5e74fd80, final_record_count=10000, record_bytes=60)
    return reservations, proofs, failures


def static_buffer_writes(corpus, dram_size):
    """Constant destinations/sizes at checked shared byte/word primitives.

    This catches unnamed initializers too. Variable destinations and lengths
    are not guessed; they remain subject to the conservative window exclusions.
    """
    alias = registry.number(corpus.entry['cpu']['uncached_alias'])
    candidates = {}
    for name, scale in (('fill_bytes', 1), ('fill_u32', 4), ('app_copy_bytes', 1)):
        for candidate in corpus.families.find(name, firmware=corpus.entry['id'], unit='main'):
            key = candidate['key']
            view = corpus.in_unit(key['unit'])
            try:
                code, proof = function_code(view, key['address'], 0x400)
            except ValueError:
                continue
            stores = [i for i in code if i.mnemonic in ('str', 'strb') and len(i.operands) >= 2
                      and i.operands[1].type == 3 and i.reg_name(i.operands[1].mem.base) == 'r0']
            loops = [i for i in code if i.mnemonic.startswith('b') and i.mnemonic not in ('bl', 'blx', 'bx')
                     and i.operands and i.operands[0].type == 2 and i.operands[0].imm < i.address]
            widths_match = (not any(i.mnemonic == 'strb' for i in stores) if scale == 4 else
                            any(i.mnemonic == 'strb' for i in stores))
            count_used = any(i.mnemonic in ('cmp', 'subs', 'sub', 'adds', 'add') and
                             any(o.type == 1 and i.reg_name(o.reg) == 'r2' for o in i.operands)
                             for i in code)
            if stores and loops and widths_match and count_used and not any(i.mnemonic == 'blx' for i in code):
                candidates[key['address']] = dict(scale=scale, name=name, proof=proof,
                    name_donors=candidate.get('name_donors', []),
                    dependencies=sorted({i.operands[0].imm for i in code if i.mnemonic == 'bl'}))
    primitives = {}
    while True:
        ready = {address: value for address, value in candidates.items()
                 if address not in primitives and set(value['dependencies']) <= primitives.keys()}
        if not ready:
            break
        primitives.update({address: dict(value, dependencies=[primitives[d] for d in value['dependencies']])
                           for address, value in ready.items()})
    spans, rejected = {}, []
    if not primitives:
        return [], [dict(reason='No checked byte/word memory primitives')]
    if 'corpus' not in corpus.entry['paths']:
        return [], []  # no registered function export
    for unit in registry.unit_names(corpus.entry):
        path = registry.unit_path(corpus.entry, 'corpus', unit)/'calls.tsv'
        if not path.is_file():
            continue
        view = corpus.in_unit(unit)
        with path.open() as stream:
            for row in csv.DictReader(stream, delimiter='\t'):
                try:
                    target = int(row['target'], 16)
                except ValueError:
                    continue
                if target not in primitives:
                    continue
                if not row['caller'] or not row['callsite']:
                    rejected.append(dict(unit=unit, target=target,
                                         reason='Memory reference has no bounded caller/callsite'))
                    continue
                site, caller = int(row['callsite'], 16), int(row['caller'], 16)
                try:
                    primitive = primitives[target]
                    pending = [primitive]
                    while pending:
                        checked = pending.pop()
                        proof = checked['proof']
                        if digest(view.read(proof['entry'], proof['end']-proof['entry'])) != proof['sha256']:
                            raise ValueError('Call context maps different memory-primitive bytes')
                        pending.extend(checked['dependencies'])
                    # A local constant setup is enough; do not decode huge
                    # unrelated functions or assume values across ABI calls.
                    start = max(caller, site-96)
                    calls = list(view.call_arguments(start, site-start+4))
                    if not calls or calls[-1][:2] != (site, target):
                        continue
                    args = calls[-1][2]
                    if 'r0' not in args or 'r2' not in args:
                        continue
                    address = physical(args['r0'], alias)
                    size = args['r2'] * primitives[target]['scale']
                    if not 0 <= address < address+size <= dram_size or size < 0x1000:
                        continue
                    data = view.read(start, site-start+4)
                    spans[address, size, unit, site] = dict(address=address, size=size,
                        unit=unit, caller=caller, callsite=site, target=target,
                        primitive=primitive, setup=dict(address=start, size=len(data), sha256=digest(data)))
                except (ValueError, KeyError) as error:
                    rejected.append(dict(unit=unit, callsite=site, reason=str(error)))
    return list(spans.values()), rejected


def locate(corpus, *, dram_size=None, minimum=0x10000, alignment=0x1000):
    if corpus.entry.get('generation', {}).get('processor') != 'EXR Processor II':
        raise ValueError('Memory layout locator requires an EXR II image')
    alias = registry.number(corpus.entry['cpu']['uncached_alias'])
    if dram_size is not None and not 0 < dram_size <= alias:
        raise ValueError('DRAM window must be positive and fit below the uncached alias')
    recording = recording_reservations(corpus, alias if dram_size is None else dram_size)
    inferred_ceiling = 1 << (recording['envelope'][1]-1).bit_length()
    supplied_window = dram_size is not None
    dram_size = inferred_ceiling if dram_size is None else dram_size
    from tools.sd_boot import locate as load_layout
    loading = load_layout.locate(corpus.entry['id'])
    plan = loading['facts']['ram_plans']['value']['full']
    fixed, proofs, failures = fixed_reservations(corpus, dram_size)
    writes, write_failures = static_buffer_writes(corpus, dram_size)
    loaded = []
    for row in [*plan['regions'], *plan['bss']]:
        start = physical(row['address'], alias)
        size = row['size'] if 'size' in row else row['source']['decoded_size']
        loaded.append(dict(name=row['name'], address=start, size=size,
                           kind='bss' if 'source' not in row else 'loaded image'))
    units = loading['facts']['load_map']['value']['units']
    for unit in units:
        if unit['role'] in ('payload-without-RAM-destination', 'overlay-arena'):
            continue
        size = max(unit['declared_size'], unit['source']['decoded_size'],
                   unit['flash_size'] if unit['source']['compression'] == 'raw' else 0)
        if size:
            loaded.append(dict(name=f"section-{unit['id']} transport footprint",
                address=physical(unit['address'], alias), size=size,
                kind='declared/decompressed span plus raw transport padding'))
    exclusions = [(r['address'], r['address']+r['size']) for r in [*fixed, *loaded, *writes] if r['size']]
    envelope = recording['envelope']
    # Unclassified external system buffers live between the load image and
    # recording tables. Reject that whole window, plus the unclassified DRAM
    # tail, rather than mistaking missing inventory for free memory.
    conservative = []
    streams = sorted((physical(u['address'], alias),
                      max(physical(u['address'], alias)+max(u['declared_size'], u['source']['decoded_size']),
                          physical(u['bss'], alias)+u['bss_size'] if u['bss_size'] else 0))
                     for u in units if u['source']['compression'] != 'raw' and u.get('entry') is not None)
    for (_, end), (following, _) in zip(streams, streams[1:]):
        if end < following:
            conservative.append(dict(address=end, size=following-end,
                reason='Unclassified gap between resident writable storage and the next code stream'))
    resources = [physical(u['address'], alias) for u in units if u['role'].startswith('resident')]
    if not resources:
        raise ValueError('No bound for loader/kernel private memory')
    conservative.append(dict(address=0, size=min(resources),
        reason='Loader/kernel private pools below the first resource image'))
    if plan['size'] < envelope[0]:
        conservative.append(dict(address=plan['size'], size=envelope[0]-plan['size'],
            reason='System-buffer window not exhaustively classified'))
    if envelope[1] < dram_size:
        conservative.append(dict(address=envelope[1], size=dram_size-envelope[1],
            reason='DRAM tail not exhaustively classified'))
    gaps = complement([*exclusions, *recording['union']], dram_size,
                      minimum=minimum, alignment=alignment)
    guarded = [*exclusions, envelope, *[(r['address'], r['address']+r['size']) for r in conservative]]
    candidates = complement(guarded, dram_size, minimum=minimum, alignment=alignment)
    for mode in recording['modes']:
        mode['outside_reservations'] = complement([*exclusions, *mode['union']], dram_size,
            minimum=minimum, alignment=alignment)
    return dict(format_version=1, firmware_id=corpus.entry['id'],
        firmware_sha256=corpus.entry['source']['sha256'], dram_size=dram_size,
        dram_size_basis=('Explicit analysis window; not a measurement of installed RAM' if supplied_window else
                         'Power-of-two ceiling required by descriptor addresses; not measured installed RAM'),
        recording=recording, loaded_regions=loaded, fixed_reservations=fixed,
        static_buffer_writes=writes, static_write_failures=write_failures,
        descriptor_address_ceiling=inferred_ceiling,
        fixed_proofs=proofs, locator_failures=failures, conservative_exclusions=conservative,
        outside_known_reservations=gaps, candidate_free_ranges=candidates,
        minimum=minimum, alignment=alignment, emulator_confirmed=False,
        limits=['Static mode-table union, not current free heap capacity',
                'No camera or simulator execution; no mod-placement qualification',
                'Unclassified system and trailing windows remain unavailable',
                'Each mode number is an allocator selector, not a PASM dial position'])
