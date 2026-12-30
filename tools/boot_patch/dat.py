"""Decode an EXR II update DAT into the units the stock loader installs.

This is a host reader, not an emulator or a camera program. It validates the
type-4 update container, inverts it, finds the rooted nine-word section table,
and decodes each raw or method-4 section. Unit names describe their structural
role; the bytes are the exact bytes the stock loader places in RAM.

    python3 -m tools.boot_patch.dat --firmware x70-110
    python3 -m tools.boot_patch.dat path/to/FPUPDATE.DAT --json
    python3 -m tools.boot_patch.dat --all-exr2

The reader accepts a DAT path or bytes. It never uses a firmware registry
record to decide where a unit is; facts only select which DAT to read.
"""
import argparse
from dataclasses import dataclass
import hashlib
import json
from pathlib import Path
import struct
import sys

ROOT = Path(__file__).resolve().parents[2]

from tools import firmware_lz, firmware_registry as registry, firmware_update
from tools.sd_boot import locate as section_table


class DatError(ValueError):
    """An update is not a decodable EXR II type-4 image."""


@dataclass(frozen=True)
class Unit:
    """One initialized RAM image or overlay bank from a DAT."""

    name: str
    address: int
    size: int
    dat_offset: int
    compression: str
    executable: bool
    data: bytes
    section_id: int | None = None
    declared_size: int = 0
    flash_offset: int = 0
    flash_size: int = 0
    bss: int = 0
    bss_size: int = 0
    entry: int | None = None

    @property
    def sha256(self):
        return hashlib.sha256(self.data).hexdigest()

    def contains(self, address, size=1):
        return self.address <= address and address + size <= self.address + self.size

    def as_json(self):
        return dict(name=self.name, address=self.address, size=self.size,
                    dat_offset=self.dat_offset, compression=self.compression,
                    executable=self.executable, sha256=self.sha256,
                    section_id=self.section_id, declared_size=self.declared_size,
                    flash_offset=self.flash_offset, flash_size=self.flash_size,
                    bss=self.bss, bss_size=self.bss_size, entry=self.entry)


@dataclass(frozen=True)
class Image:
    """Decoded units and the table facts that produced them."""

    source_sha256: str
    units: tuple[Unit, ...]
    section_table: dict

    def unit(self, name):
        for unit in self.units:
            if unit.name == name:
                return unit
        raise KeyError(name)

    def covering(self, address, size=1):
        """The one unit containing an initialized RAM range, or None."""
        found = [unit for unit in self.units if unit.contains(address, size)]
        if len(found) > 1:
            raise DatError(f'RAM range {address:#x}+{size:#x} is in overlapping units')
        return found[0] if found else None

    def as_json(self):
        return dict(source_sha256=self.source_sha256,
                    section_table=self.section_table,
                    units=[unit.as_json() for unit in self.units])


def _container(source):
    """Validate a type-4 container and return its inverted bytes.

    tools.firmware_update.validate_container additionally requires both
    preservation descriptors to be used. Some EXR II updates leave the second
    descriptor erased (start 0xffffffff, count 0); this decoder accepts that
    spelling while checking every main and preservation checksum.
    """
    if len(source) < 0x25c or firmware_update.word(source, 0) != 4:
        raise DatError('update is not a type-4 container')
    offset, size = struct.unpack_from('<2I', source, 0x23c)
    if offset != 0 or size < 32 or 0x25c + size > len(source):
        raise DatError('invalid main update extent')
    inverted = registry.invert(source)
    if firmware_update.word(source, 0x20c) != (~sum(inverted[0x25c:0x25c + size]) & 0xffffffff):
        raise DatError('update main checksum differs')
    end = 0x25c + size
    for at in (0x244, 0x250):
        start, count, checksum = struct.unpack_from('<3I', source, at)
        if start == 0xffffffff and count == 0:
            continue
        if start + 0x25c != end:
            raise DatError('update preservation extent differs')
        payload = source[end:end + count]
        if len(payload) != count or (~sum(payload) & 0xffffffff) != checksum:
            raise DatError('update preservation checksum differs')
        end += count
    if end != len(source):
        raise DatError('trailing update bytes')
    return inverted


def _words(data, offset, count):
    return struct.unpack_from('<' + 'I' * count, data, offset)


def _address_ok(address, size, what):
    if address & 3 or size < 0 or address + size > 0x40000000:
        raise DatError(f'{what}: invalid RAM extent {address:#x}+{size:#x}')


def _decode_method4(data, offset, flash_size, what):
    try:
        decoded, header = firmware_lz.decompress(memoryview(data)[offset:])
    except (ValueError, IndexError, OverflowError, struct.error) as error:
        raise DatError(f'{what}: invalid method-4 stream: {error}') from error
    if header['packed_size'] > flash_size:
        raise DatError(f'{what}: compressed stream exceeds its allocation')
    return decoded, header


def _inner_header(decoded):
    if len(decoded) < 32 or _words(decoded, 28, 1)[0] != 0xaaaaffff:
        return None
    return _words(decoded, 0, 8)


def decode(source):
    """Decode a DAT path or bytes into an Image."""
    if isinstance(source, (bytes, bytearray, memoryview)):
        data = bytes(source)
        digest = hashlib.sha256(data).hexdigest()
    else:
        path = Path(source)
        data = path.read_bytes()
        digest = hashlib.sha256(data).hexdigest()
    inverted = _container(data)
    try:
        table = section_table.tables(inverted)
        # The loader and raw kernel headers live before the section table. A
        # FujiMod update also copies preloaded sections into flash after the
        # table, including an inner header that would look like another raw
        # kernel to a whole-file search.
        loader_at, bias = section_table.loader(inverted, table,
                                               window=(0, table['dat_offset']))
    except (ValueError, IndexError, struct.error) as error:
        raise DatError(str(error)) from error
    ram_table = section_table.table_ram_address(table, None)
    rows = table['rows']

    # The first stage is loaded from the vector-bearing prefix up to the first
    # raw kernel source. It is not represented by a section-table row.
    header = _words(inverted, bias, 8)
    type1 = header[:3] == (0x00ffaa55, 0x01234567, 0x89abcdef)
    if not type1 and header[:4] not in ((0xffffffff, 0, 0xaaaaaaaa, 0x55555555),
                                       (0xffffffff, 0, 0x55555555, 0xaaaaaaaa)):
        raise DatError('unrecognized first-stage header grammar')
    raw_kernels = [row[5] for row in rows if not row[8] and row[1] and row[2] >= 32
                   and 0 <= bias + row[5] and bias + row[5] + 32 <= len(inverted)
                   and _words(inverted, bias + row[5] + 28, 1)[0] == 0xaaaaffff]
    if not raw_kernels:
        raise DatError('no raw kernel bounds the first stage')
    loader_size = min(raw_kernels) - (loader_at - bias)
    if loader_size <= 0 or loader_at + loader_size > table['dat_offset']:
        raise DatError('first stage is not bounded before the section table')
    units = [Unit('boot', 0, loader_size, loader_at, 'raw', True,
                  inverted[loader_at:loader_at + loader_size],
                  declared_size=loader_size, flash_offset=loader_at - bias,
                  flash_size=loader_size)]
    _address_ok(0, loader_size, 'boot')

    table_size = 0x400
    table_data = inverted[table['dat_offset']:table['dat_offset'] + table_size]
    if len(table_data) != table_size:
        raise DatError('section table is truncated')
    units.append(Unit('section_table', ram_table, table_size, table['dat_offset'], 'raw', False,
                      table_data, declared_size=table_size, flash_offset=table['dat_offset'] - bias,
                      flash_size=table_size))
    _address_ok(ram_table, table_size, 'section_table')

    skipped = []
    for row in rows:
        ident, address, declared, bss, bss_size, flash, allocated, header_size, compressed = row
        if ident in (0xff, 0xffffffff) or (not address and not declared and not flash and not allocated):
            continue
        if allocated < 0 or flash < 0 or bias + flash + allocated > len(inverted):
            raise DatError(f'section {ident}: allocation escapes the update')
        offset = bias + flash
        if compressed not in (0, 1):
            raise DatError(f'section {ident}: unknown compression {compressed}')
        if compressed:
            decoded, _ = _decode_method4(inverted, offset, allocated, f'section {ident}')
            inner = _inner_header(decoded)
            if header_size and inner is not None:
                if inner[1] != address or inner[2] != declared:
                    raise DatError(f'section {ident}: inner header disagrees with its row')
                entry = inner[3]
            else:
                entry = None
            name = f'section{ident}'
            unit = Unit(name, address, len(decoded), offset, 'method4', True, decoded,
                        section_id=ident, declared_size=declared, flash_offset=flash,
                        flash_size=allocated, bss=bss, bss_size=bss_size, entry=entry)
        elif allocated == table['arena_size'] or (not address and declared):
            # Section 6 is the overlay arena. Its section row repeats the
            # resident-stream metadata; the group table owns the real banks.
            if allocated < table['arena_size']:
                raise DatError(f'section {ident}: overlay arena is truncated')
            arena = inverted[offset:offset + table['arena_size']]
            for bank in table['banks']:
                if bank['bss_size']:
                    raise DatError(f'overlay {bank["id"]}: BSS placement is not implemented')
                start = bank['address'] - table['arena']
                if start < 0 or start + bank['size'] > table['arena_size']:
                    raise DatError(f'overlay {bank["id"]}: bank escapes the arena')
                name = f'overlay{bank["semaphore"] & 0xff:02x}'
                _address_ok(bank['address'], bank['size'], name)
                units.append(Unit(name, bank['address'], bank['size'], offset + start, 'raw', True,
                                  arena[start:start + bank['size']], section_id=ident,
                                  declared_size=bank['size'], flash_offset=flash + start,
                                  flash_size=bank['size']))
            continue
        else:
            if declared > allocated:
                raise DatError(f'section {ident}: initialized extent exceeds its allocation')
            decoded = inverted[offset:offset + declared]
            inner = _inner_header(decoded)
            if inner is not None:
                if inner[1] != address or inner[2] != declared:
                    raise DatError(f'section {ident}: inner header disagrees with its row')
                name, entry, executable = f'kernel{ident}', inner[3], True
            elif (declared >= 4 and address <= _words(decoded, 0, 1)[0] < address + declared
                  and _words(decoded, 0, 1)[0] % 4 == 0):
                name, entry, executable = f'module{ident}', _words(decoded, 0, 1)[0], True
            else:
                name, entry, executable = f'resources{ident}', None, False
            unit = Unit(name, address, declared, offset, 'raw', executable, decoded,
                        section_id=ident, declared_size=declared, flash_offset=flash,
                        flash_size=allocated, bss=bss, bss_size=bss_size, entry=entry)
        if unit.size == 0:
            skipped.append(dict(section_id=ident, reason='no initialized bytes'))
            continue
        if not unit.address and unit.size:
            skipped.append(dict(section_id=ident, reason='no RAM destination'))
            continue
        _address_ok(unit.address, unit.size, unit.name)
        units.append(unit)

    units.sort(key=lambda unit: (unit.address, unit.name))
    for left, right in zip(units, units[1:]):
        if left.address + left.size > right.address:
            raise DatError(f'{left.name} and {right.name} overlap in RAM')
    return Image(digest, tuple(units), dict(
        dat_offset=table['dat_offset'], address=ram_table, size=table_size,
        bias=bias, loader_dat=loader_at, loader_size=loader_size,
        arena=table['arena'], arena_size=table['arena_size'],
        rows=len(rows), banks=len(table['banks']), skipped=skipped))


def decode_registered(firmware_id):
    """Decode the registered DAT for a firmware id."""
    entry = registry.load(firmware_id)
    return decode(registry.source_path(entry))


def entry_processor(entry):
    return entry.get('generation', {}).get('processor')


def exr2_entries():
    """Registered EXR Processor II type-4 stock updates, in id order.

    The same marketing generation also includes length-section containers
    (for example X-A3), which this decoder does not accept. Local viewer
    candidates under .tools/ are not stock updates either.
    """
    return [(entry['id'], entry) for entry in sorted(registry.entries().values(),
            key=lambda item: item['id'])
            if entry_processor(entry) == 'EXR Processor II'
            and entry.get('unpack', {}).get('method') in ('inner-header-scan', 'x70-flash-map')
            and entry['_dir'].is_relative_to(registry.FIRMWARE)]


def report(image):
    return image.as_json()


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('dat', nargs='?', type=Path)
    parser.add_argument('--firmware')
    parser.add_argument('--all-exr2', action='store_true')
    parser.add_argument('--json', action='store_true')
    args = parser.parse_args(argv)
    if args.all_exr2:
        result = {}
        for firmware_id, entry in exr2_entries():
            try:
                result[firmware_id] = report(decode_registered(firmware_id))
            except (DatError, OSError, ValueError) as error:
                result[firmware_id] = dict(error=str(error))
        print(json.dumps(result, indent=2))
        return 0
    if args.firmware:
        image = decode_registered(args.firmware)
    elif args.dat:
        image = decode(args.dat)
    else:
        parser.error('give a DAT path, --firmware ID or --all-exr2')
    if args.json:
        print(json.dumps(report(image), indent=2))
    else:
        print(f"{image.source_sha256}  {len(image.units)} units")
        for unit in image.units:
            print(f'{unit.name:16} {unit.address:#010x} +{unit.size:#08x} '
                  f'{unit.compression:7} {unit.sha256}')
    return 0


if __name__ == '__main__':
    sys.exit(main())

