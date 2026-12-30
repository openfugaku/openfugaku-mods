"""Checked 64-bit section tables and separate initialized/allocation extents.

This format describes file contents and loader declarations, not physical RAM
geometry or architectural boot state. All body facts are registry inputs.
"""
import hashlib
import struct


def number(value):
    return value if isinstance(value, int) else int(value, 0)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def checked_extent(data, spec):
    offset, size = number(spec['dat_offset']), number(spec['size'])
    if offset < 0 or size <= 0 or offset + size > len(data):
        raise ValueError('descriptor source outside DAT')
    result = data[offset:offset + size]
    if digest(result) != spec['sha256']:
        raise ValueError('descriptor source hash differs')
    return result


def validate_allocations(allocations, address_bits):
    ordered = sorted(allocations, key=lambda item: item['address'])
    for item in ordered:
        start, size = item['address'], item['size']
        if start <= 0 or size <= 0 or start + size > 1 << address_bits:
            raise ValueError('allocation address outside declared address width')
    for first, second in zip(ordered, ordered[1:]):
        if first['address'] + first['size'] > second['address']:
            raise ValueError('segment allocations overlap')


def records(entry, inverted):
    """Parse a hash-pinned table; unresolved loads produce no allocations."""
    spec = entry['unpack']['segment_table']
    if spec['format'] != 'section-table-64':
        raise ValueError('unsupported descriptor table format')
    table = checked_extent(inverted, spec)
    if len(table) % 64:
        raise ValueError('truncated descriptor table')
    rows = []
    seen = set()
    for position in range(0, len(table), 64):
        values = struct.unpack_from('<8Q', table, position)
        ident = values[0]
        if ident == 0xffffffff:
            break
        if ident in seen:
            raise ValueError('duplicate segment descriptor')
        seen.add(ident)
        rows.append((position, values))
    else:
        raise ValueError('descriptor table terminator missing')
    expected = {record['id']: record for record in spec['records']}
    if len(expected) != len(spec['records']) or seen != expected.keys():
        raise ValueError('descriptor segment identifiers differ from registry')
    result = []
    all_allocations = []
    for position, values in rows:
        ident, load, declared, bss, bss_size, offset, flags, compressed = values
        registered = expected[ident]
        size = number(registered['size'])
        storage_size = flags & 0xffffffff
        source = number(spec['flash_dat_bias']) + offset
        source_size = storage_size if compressed else (declared or storage_size)
        if compressed not in (0, 1) or not source_size or source < 0 or source + source_size > len(inverted):
            raise ValueError(f'segment {ident}: source outside DAT or unsupported encoding')
        if size <= 0 or (declared and size > declared) or (not compressed and size != source_size):
            raise ValueError(f'segment {ident}: initialized size exceeds declared extent')
        descriptor = dict(DAT_offset=number(spec['dat_offset']) + position,
                          table_sha256=spec['sha256'], raw_fields=list(values))
        if 'runtime_descriptor' in registered:
            runtime_spec = registered['runtime_descriptor']
            dynamic = checked_extent(inverted, runtime_spec)
            if len(dynamic) != 64:
                raise ValueError('runtime descriptor must contain eight 64-bit words')
            runtime = struct.unpack('<8Q', dynamic)
            load, runtime_size = runtime[1:3]
            if not load:
                raise ValueError('runtime descriptor must resolve a nonzero load')
            if runtime_size != size:
                raise ValueError('runtime descriptor size differs from initialized bytes')
            declared, bss, bss_size = runtime_size, 0, 0
            descriptor['runtime'] = dict(DAT_offset=number(runtime_spec['dat_offset']),
                                         address=number(runtime_spec['address']),
                                         sha256=runtime_spec['sha256'], raw_fields=list(runtime))
        allocations = []
        if load:
            allocations.append(dict(kind='initialized', address=load, size=size))
            if declared > size:
                allocations.append(dict(kind='slack', address=load + size, size=declared - size))
            if bss_size:
                allocations.append(dict(kind='bss', address=bss, size=bss_size))
        record = dict(registered, segment_id=ident, name=f'segment-{ident}',
                      address=load or None, size=size, dat_offset=source,
                      storage_size=source_size, compressed=bool(compressed),
                      descriptor=descriptor, allocations=allocations)
        all_allocations.extend(dict(item, segment_id=ident) for item in allocations)
        result.append(record)
    validate_allocations(all_allocations, number(spec['address_bits']))
    return result


def initialized_records(entry, inverted, decoder):
    """Decode with the shared native decoder and verify every registered payload."""
    result = records(entry, inverted)
    streams = {number(s['dat_offset']): s for s in entry['unpack']['streams']}
    used = set()
    for record in result:
        offset = record['dat_offset']
        raw = inverted[offset:offset + record['storage_size']]
        stream = None
        if record['compressed']:
            stream = streams.get(offset)
            if stream is None:
                raise ValueError('compressed descriptor has no registered stream')
            used.add(offset)
            data, compression = decoder.decompress(bytes(raw))
            if (len(data) != number(stream['decoded_size']) or digest(data) != stream['sha256']
                    or number(compression['packed_size']) != number(stream['packed_size'])):
                raise ValueError(f"{stream['name']}: decoded stream identity differs")
            record['stream'] = dict(name=stream['name'], DAT_offset=offset,
                                     sha256=stream['sha256'], decoded_size=len(data))
        else:
            data, compression = bytes(raw), 'raw XOR-DAT bytes'
        if len(data) != record['size'] or digest(data) != record['sha256']:
            raise ValueError(f"segment {record['segment_id']}: initialized size or hash differs")
        executable = record.get('executable', False) or (stream or {}).get('executable', False)
        if executable:
            header = decoder.inner_header(data)
            if header is None:
                raise ValueError(f"segment {record['segment_id']}: executable image has no valid inner header")
            bits, base, declared = header
            expected_declared = record['descriptor']['raw_fields'][2]
            if (bits != number(record['header_word_bits']) or base != record['address']
                    or declared != expected_declared):
                raise ValueError('executable inner header differs from descriptor')
            if stream and (bits != number(stream['header_word_bits']) or base != number(stream['base'])
                           or declared != number(stream['initialized_size'])):
                raise ValueError('executable inner header differs from stream registry')
            entry_point = struct.unpack_from('<Q' if bits == 64 else '<I', data, 3 * (bits // 8))[0]
            if entry_point != number(record['entry_point']) or entry_point % 4 or not base <= entry_point < base + len(data):
                raise ValueError('executable entry differs or is outside initialized bytes')
        record.update(data=data, compression=compression, executable=executable)
    if used != streams.keys():
        raise ValueError('registered streams differ from compressed descriptors')
    return result
