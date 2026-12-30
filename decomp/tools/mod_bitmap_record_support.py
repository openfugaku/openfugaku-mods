"""Shared byte and linked-ELF checks for bitmap hook record verifiers."""
import hashlib
import json


def same_json(left, right, field, error_type):
    try:
        left_bytes = json.dumps(left, sort_keys=True, separators=(',', ':'),
                                allow_nan=False).encode()
        right_bytes = json.dumps(right, sort_keys=True, separators=(',', ':'),
                                 allow_nan=False).encode()
    except (TypeError, ValueError) as error:
        raise error_type(f'{field} is not JSON-compatible') from error
    if left_bytes != right_bytes:
        raise error_type(f'{field} differs from fresh discovery and policy')


def read_exact(read, address, size, field, error_type):
    try:
        data = read(address, size)
    except Exception as error:
        raise error_type(f'{field} is outside readable stock bytes') from error
    if not isinstance(data, bytes) or len(data) != size:
        raise error_type(f'{field} returned incomplete stock bytes')
    return data


def address(value, field, error_type):
    if isinstance(value, bool):
        raise error_type(f'{field} is not an address')
    if type(value) is int:
        result = value
    elif isinstance(value, str):
        try:
            result = int(value, 0)
        except ValueError as error:
            raise error_type(f'{field} is not an address') from error
    else:
        raise error_type(f'{field} is not an address')
    if not 0 <= result <= 0xffffffff:
        raise error_type(f'{field} is outside A32 address space')
    return result


def normalized_body(function, field, maximum_size, error_type, *, require_entry=False):
    if not isinstance(function, dict):
        raise error_type(f'{field} body proof is missing')
    ranges = function.get('ranges')
    if not isinstance(ranges, (list, tuple)) or not ranges:
        raise error_type(f'{field} body ranges are missing')
    normalized = []
    previous_end = -1
    for index, span in enumerate(ranges):
        if not isinstance(span, (list, tuple)) or len(span) != 2:
            raise error_type(f'{field} body range {index} is malformed')
        start, end = (address(span[0], f'{field} range start', error_type),
                      address(span[1], f'{field} range end', error_type))
        if start % 4 or end % 4 or end <= start or start < previous_end:
            raise error_type(f'{field} body ranges are not aligned and ordered')
        normalized.append((start, end))
        previous_end = end
    size = sum(end - start for start, end in normalized)
    if size > maximum_size or function.get('size') != size:
        raise error_type(f'{field} body size differs from its checked ranges')
    entry = function.get('address')
    if require_entry and entry is None:
        raise error_type(f'{field} body entry is missing')
    if entry is not None:
        entry = address(entry, f'{field} entry', error_type)
        if not any(start <= entry < end for start, end in normalized):
            raise error_type(f'{field} entry is outside its body ranges')
    digest = function.get('sha256')
    if (not isinstance(digest, str) or len(digest) != 64
            or any(char not in '0123456789abcdef' for char in digest)):
        raise error_type(f'{field} complete function hash is malformed')
    return dict(address=entry, ranges=tuple(normalized), size=size, sha256=digest,
                unit=function.get('unit'))


def stock_ranges(read, function, field, maximum_size, error_type):
    normalized = normalized_body(function, field, maximum_size, error_type)
    raw = bytearray()
    for index, (start, end) in enumerate(normalized['ranges']):
        data = read_exact(read, start, end - start,
                          f'{field} function range {index}', error_type)
        raw.extend(data)
    digest = hashlib.sha256(raw).hexdigest()
    if digest != normalized['sha256']:
        raise error_type(f'{field} complete stock function hash differs from fresh discovery')
    return normalized


def unit_reader(readers, unit, field, error_type):
    if not isinstance(readers, dict) or not isinstance(unit, str) or not unit:
        raise error_type(f'{field} requires a unit-specific stock-byte reader')
    read = readers.get(unit)
    if not callable(read):
        raise error_type(f'{field} has no stock-byte reader for unit {unit}')
    return read


def symbol(elf, name, *, executable, error_type):
    symbols = elf.get('symbols') if isinstance(elf, dict) else None
    sections = elf.get('sections') if isinstance(elf, dict) else None
    if not isinstance(symbols, dict) or not isinstance(sections, dict):
        raise error_type('linked ELF sections and symbols are required')
    item = symbols.get(name)
    if not isinstance(item, dict):
        raise error_type(f'linked ELF is missing required symbol {name}')
    if (item.get('type') != 'STT_FUNC' or item.get('bind') != 'STB_GLOBAL'
            or type(item.get('value')) is not int or item['value'] % 4
            or type(item.get('size')) is not int or item['size'] <= 0):
        raise error_type(f'{name} is not a defined, aligned global function symbol')
    section = sections.get(item.get('section'))
    if (not isinstance(section, dict) or section.get('nobits')
            or (executable and section.get('executable') is not True)):
        raise error_type(f'{name} is not backed by linked executable bytes')
    data = section.get('data')
    base = section.get('address')
    if (not isinstance(data, bytes) or type(base) is not int
            or item['value'] < base
            or item['value'] + item['size'] > base + len(data)):
        raise error_type(f'{name} extends outside its linked section bytes')
    return item


def elf_reader(elf, error_type):
    sections = elf.get('sections') if isinstance(elf, dict) else None
    if not isinstance(sections, dict):
        raise error_type('linked ELF sections are required')

    def read(address_value, size):
        matches = []
        for section in sections.values():
            if not isinstance(section, dict):
                continue
            data = section.get('data')
            base = section.get('address')
            if (section.get('nobits') or section.get('executable') is not True
                    or not isinstance(data, bytes) or type(base) is not int):
                continue
            if base <= address_value and address_value + size <= base + len(data):
                start = address_value - base
                matches.append(data[start:start + size])
        if len(matches) != 1:
            raise error_type(
                f'linked instruction read at {address_value:#x} is missing or ambiguous')
        return matches[0]

    return read
