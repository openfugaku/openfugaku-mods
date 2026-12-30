"""Build an X-Processor 4 SD card that boots the installed firmware from flash.

The card carries FFINIT (unchanged SD reader, bound to the new ffboot.bin
length and CRC32) and a small ffboot.bin. FFINIT enters it at RAM 0. It
initializes the serial flash read-only, checks the installed firmware's
identity, copies the stock loader from flash and applies the differences that
a complete mod card carries: loader words, mod regions and, through resident
hooks, words of unit 5, unit 6 and the overlay banks. Every camera fact comes
from the firmware's flash-loader.json, resolved through the firmware registry.

    python -m tools.sd_boot.xp4_flash_loader FIRMWARE_ID --from-card CARD --output NEW_DIR
    python -m tools.sd_boot.xp4_flash_loader FIRMWARE_ID --stock --output NEW_DIR

`--from-card` reads a mod card built with the firmware's SD reader (fast
unless the record specifies ROM); `--stock` builds the no-mod variant. No camera I/O.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import struct
import sys
import zlib
from dataclasses import dataclass, field
from pathlib import Path
from typing import Callable, Mapping

import numpy as np

from tools import firmware_registry as registry, stock_facts

FORMAT_VERSION = 1
KIND = 'xp4-flash-loader'
MANIFEST_SCHEMA = 'xp4-flash-loader-card-v1'
CARD_SCHEMA = 'xp4-mod-card-v1'
PROCESSOR = 'X-Processor 4'

HEADER_OFFSET = 0x100
HEADER_SIZE = 0x100
PARAMS_OFFSET = 0x80
STAGE_IMAGE_MIN = 0x200
RELOC_LIMIT = 0x7f00
HEADER_MAGIC = 0x52444C46          # 'FLDR'
RESIDENT_MAGIC = 0x53524C46        # 'FLRS'
WIRE_VERSION = 1
FLAG_APPLY_MODS = 1
FLAG_LED = 2
FLAG_CALIBRATE_ON_IDENTITY = 4      # ffl_format.h: calibrate on identity entry 0 when the prefix is gone
RESIDENT_HEADER_SIZE = 0x80
ZERO_RUN_MINIMUM = 64
BLOCK = 32
FILE_PAD = 512
WINDOW_LOADER, WINDOW_DATA, WINDOW_CODE = 0, 1, 2

IDENTITY_SIZE, WORD_PATCH_SIZE, COPY_SIZE, ZERO_SIZE, WINDOW_SIZE = 16, 12, 12, 8, 12
RESIDENT_SET_FIELDS = (('handoff', 0x50), ('unit6', 0x58), ('overlay', 0x60))
RESIDENT_OVERLAY_PENDING = 0x78

PARAM_FIELDS = (
    'window', 'window_size', 'control_reg', 'control_clear', 'control_add', 'control_set',
    'control_clear2', 'pad_reg', 'pad_value', 'clock_reg', 'mode_reg', 'sample_reg',
    'scan_clock', 'scan_mode', 'final_clock', 'final_mode',
    'sample_base', 'sample_shift', 'sample_count')
PREFIX_OFFSET = 4 * len(PARAM_FIELDS)

REQUIRED_FILES = ('ffinit.bin', 'ffboot.bin', 'manifest.json')


def sha(data) -> str:
    return hashlib.sha256(data).hexdigest()


def num(value) -> int:
    return value if isinstance(value, int) else int(value, 0)


def hexnum(value) -> int:
    """A CRC32 or hash fragment written without a 0x prefix."""
    return value if isinstance(value, int) else int(value, 16)


def align(value: int, to: int) -> int:
    return (value + to - 1) // to * to


def pad(data: bytes, to: int) -> bytes:
    return data + bytes(align(len(data), to) - len(data))


# ---------------------------------------------------------------- wire mirror

def pack_flash_params(controller: Mapping) -> bytes:
    values = [num(controller[name]) for name in PARAM_FIELDS]
    prefix = [num(word) for word in controller['prefix']]
    if len(prefix) != 4:
        raise ValueError('Flash prefix must be four words')
    values += prefix + [num(controller['control_set_final'])]
    out = struct.pack(f'<{len(values)}I', *values) + bytes(32)
    if len(out) != 0x80:
        raise ValueError('Flash parameter block is not 0x80 bytes')
    return out


def pack_identity(entries) -> bytes:
    return b''.join(struct.pack('<4I', e['flash_offset'], e['length'], e['crc32'], e['id']) for e in entries)


def pack_word_patches(patches) -> bytes:
    return b''.join(struct.pack('<3I', *p) for p in patches)


def pack_copies(records) -> bytes:
    return b''.join(struct.pack('<3I', *r) for r in records)


def pack_zeros(records) -> bytes:
    return b''.join(struct.pack('<2I', *r) for r in records)


def pack_windows(windows) -> bytes:
    return b''.join(struct.pack('<3I', *w) for w in windows)


HEADER_WORDS = (
    'magic', 'version', 'flags', 'file_size', 'payload_base', 'reloc_size', 'run_address', 'stage_main',
    'stack_top', 'identity_off', 'identity_count', 'loader_dest', 'loader_flash_off', 'loader_size',
    'loader_crc32', 'loader_patch_off', 'loader_patch_count', 'window_off', 'window_count',
    'copy_off', 'copy_count', 'zero_off', 'zero_count', 'led_register', 'led_on', 'led_off',
    'led_half_period', 'resident_code', 'resident_data', 'reserved0', 'reserved1', 'reserved2')


def pack_header(fields: Mapping[str, int], params: bytes) -> bytes:
    words = [fields.get(name, 0) for name in HEADER_WORDS]
    head = struct.pack(f'<{len(words)}I', *words)
    if len(head) != PARAMS_OFFSET:
        raise ValueError('Header words do not fill 0x80 bytes')
    out = head + params
    if len(out) != HEADER_SIZE:
        raise ValueError('Header is not 0x100 bytes')
    return out


def parse_ffboot(data: bytes) -> dict:
    """Decode a finished ffboot.bin with the Python mirror of the wire formats."""
    head = struct.unpack_from(f'<{len(HEADER_WORDS)}I', data, HEADER_OFFSET)
    h = dict(zip(HEADER_WORDS, head))
    if h['magic'] != HEADER_MAGIC or h['version'] != WIRE_VERSION:
        raise ValueError('ffboot.bin has no flash-loader header')
    base = HEADER_OFFSET
    def table(offset_name, count_name, fmt, size):
        at = base + h[offset_name]
        return [struct.unpack_from(fmt, data, at + i * size) for i in range(h[count_name])]
    h['identity'] = table('identity_off', 'identity_count', '<4I', IDENTITY_SIZE)
    h['loader_patches'] = table('loader_patch_off', 'loader_patch_count', '<3I', WORD_PATCH_SIZE)
    h['windows'] = table('window_off', 'window_count', '<3I', WINDOW_SIZE)
    h['copies'] = table('copy_off', 'copy_count', '<3I', COPY_SIZE)
    h['zeros'] = table('zero_off', 'zero_count', '<2I', ZERO_SIZE)
    h['params'] = struct.unpack_from('<32I', data, base + PARAMS_OFFSET)
    return h


# ---------------------------------------------------------- instruction words

def encode_branch(kind: str, site: int, target: int) -> int:
    """ARM `b` or `bl` from `site` to `target`, always-condition."""
    delta = target - (site + 8)
    if delta % 4 or not -(1 << 25) <= delta < (1 << 25):
        raise ValueError(f'Branch from {site:#x} to {target:#x} is out of reach or misaligned')
    return (0xEB000000 if kind == 'bl' else 0xEA000000) | ((delta >> 2) & 0xFFFFFF)


def encode_movw_movt(kind: str, register: int, value: int) -> int:
    if not 0 <= register <= 12:
        raise ValueError(f'Register {register} cannot hold a hook address')
    half = value & 0xFFFF if kind == 'movw' else (value >> 16) & 0xFFFF
    base = 0xE3000000 if kind == 'movw' else 0xE3400000
    return base | ((half >> 12) << 16) | (register << 12) | (half & 0xFFF)


def encode_hook(hook: Mapping, site: int, target: int) -> int:
    kind = hook['kind']
    if kind in ('b', 'bl'):
        return encode_branch(kind, site, target)
    if kind in ('movw', 'movt'):
        return encode_movw_movt(kind, hook['register'], target)
    raise ValueError(f'Hook kind {kind!r} installs no word')


def decode_branch_target(word: int, site: int) -> int:
    offset = word & 0xFFFFFF
    if offset & 0x800000:
        offset -= 1 << 24
    return site + 8 + (offset << 2)


def decode_movw_movt(word: int) -> tuple[str, int, int]:
    kind = {0xE3000000: 'movw', 0xE3400000: 'movt'}.get(word & 0xFFF00000)
    if kind is None:
        raise ValueError(f'{word:#010x} is neither movw nor movt')
    return kind, (word >> 12) & 0xF, ((word >> 16) & 0xF) << 12 | (word & 0xFFF)


# ---------------------------------------------------------------- facts

@dataclass(frozen=True)
class Unit:
    id: int
    address: int
    declared_size: int
    bss: int
    bss_size: int
    flash_offset: int
    flash_size: int
    data: bytes | None          # decoded stock bytes; None for payloads without a RAM destination


@dataclass(frozen=True)
class Bank:
    id: int
    address: int
    size: int


@dataclass
class Stock:
    """Stock material the facts are checked against and the card is diffed with."""
    firmware_id: str
    firmware_sha256: str
    flash: Callable[[int, int], bytes]
    table_address: int
    units: dict[int, Unit]
    banks: list[Bank]
    target: dict | None         # the mod target; None when only the stock variant is built


def load_stock(firmware_id: str, *, mod_target: bool = True) -> Stock:
    """Stock material of `firmware_id`, with its mod target when `mod_target` is set."""
    from . import image, xp4_mods
    entry, document, inverted = image.load_facts(firmware_id)
    load_map = document['facts']['load_map']['value']
    bias = load_map['flash_dat_bias']
    def flash(offset: int, length: int) -> bytes:
        return image.extent(inverted, bias + offset, length)
    units = {}
    for item in load_map['units']:
        if item['address'] == 0:
            data = None
        else:
            data = image.source_bytes(inverted, item['source'])
        units[item['id']] = Unit(item['id'], item['address'], item['declared_size'], item['bss'],
                                 item['bss_size'], item['flash_offset'], item['flash_size'], data)
    banks = [Bank(b['id'], b['address'], b['size']) for b in load_map['overlay_banks']]
    return Stock(firmware_id, entry['source']['sha256'], flash, load_map['table_address'], units,
                 banks, xp4_mods.load_target(firmware_id) if mod_target else None)


def has_facts(firmware_id: str) -> bool:
    """Return whether `firmware_id` has an XP4 flash-loader record."""
    entry = registry.load(firmware_id)
    return (entry.get('generation', {}).get('processor') == PROCESSOR
            and stock_facts.firmware_file(entry, 'flash-loader.json').is_file())


def is_default_loader(firmware_id: str) -> bool:
    """Return whether a production card of `firmware_id` is the flash loader unless a build asks otherwise.

    A record may declare `default_loader` "full" (with `default_loader_basis`) while its flash-mode boot is unproven:
    the record then serves only builds that ask for `--loader flash`."""
    if not has_facts(firmware_id):
        return False
    entry = registry.load(firmware_id)
    facts = json.loads(stock_facts.firmware_file(entry, 'flash-loader.json').read_text())
    default = facts.get('default_loader', 'flash')
    if default not in ('flash', 'full'):
        raise ValueError(f'{firmware_id} flash-loader.json default_loader {default!r} is not flash or full')
    return default == 'flash'


def load_facts(firmware_id: str) -> dict:
    entry = registry.load(firmware_id)
    if entry.get('generation', {}).get('processor') != PROCESSOR:
        raise ValueError(f'{firmware_id} is not an {PROCESSOR} firmware')
    facts = json.loads(stock_facts.firmware_file(entry, 'flash-loader.json').read_text())
    check_identity(facts, firmware_id, entry['source']['sha256'])
    return facts


def check_mod_support(facts: Mapping) -> None:
    """Refuse mod cards for a record that declares no mod regions.

    Such a record (a firmware without a mod target yet) supports only the stock variant. A record with regions but no
    overlay patch set (no resident hook for its overlay loader yet) builds mod cards that leave every overlay bank stock;
    its overlay unit must then be forbidden.
    """
    if 'regions' not in facts:
        raise ValueError(f'{facts["firmware_id"]} flash-loader.json declares no mod regions; only --stock is supported')
    if 'overlay' not in facts['patch_sets'] and any(name.startswith('overlay') for name in facts['hooks']):
        raise ValueError(f'{facts["firmware_id"]} flash-loader.json declares overlay hooks without an overlay patch set')


def unloaded_units(facts: Mapping) -> dict[int, Mapping]:
    """The units a mod card keeps the stock loader from loading (`loader.unloaded_units`), by unit id.

    Mod regions may lie in such a unit's place, which the stage fills before the stock loader runs: the stock firmware
    must never use the unit (the mod target's `free_windows` hold that evidence). Each record is one loader word whose
    replacement branches past the unit's load. A stock card leaves the loader alone and loads the unit."""
    return {int(item['unit']): item for item in facts['loader'].get('unloaded_units', ())}


def check_identity(facts: Mapping, firmware_id: str, firmware_sha256: str) -> None:
    if facts.get('kind') != KIND:
        raise ValueError(f'flash-loader.json kind {facts.get("kind")!r} is not {KIND!r}')
    if (facts.get('format_version') != FORMAT_VERSION or facts.get('firmware_id') != firmware_id
            or facts.get('source_sha256') != firmware_sha256):
        raise ValueError('flash-loader.json does not identify this registered update')


def intervals_overlap(a: tuple[int, int], b: tuple[int, int]) -> bool:
    return a[0] < b[1] and b[0] < a[1]


def verify_facts(facts: Mapping, stock: Stock) -> dict:
    """Check the facts against the stock material. Returns the derived loader words."""
    flash = stock.flash
    ctl = facts['controller']
    if num(ctl['mode']) != 1:
        raise ValueError('Only serial-flash mode 1 is supported')
    prefix = struct.unpack('<4I', flash(0, 16))
    if tuple(num(w) for w in ctl['prefix']) != prefix:
        raise ValueError('Flash prefix differs from the installed firmware image')
    limits = facts['limits']
    identity = facts['identity']
    if len(identity) > num(limits['max_identity']):
        raise ValueError('Too many identity entries')
    seen = set()
    for item in identity:
        offset, length = num(item['flash_offset']), num(item['length'])
        if offset % 4 or length % 4 or length == 0 or length > 0x20000:
            raise ValueError(f'Identity {item["id"]}: offset or length is not a bounded word multiple')
        if item['id'] in seen:
            raise ValueError(f'Identity id {item["id"]} is repeated')
        seen.add(item['id'])
        if 'unit' in item:
            unit = stock.units[item['unit']]
            if not (unit.flash_offset <= offset and offset + length <= unit.flash_offset + unit.flash_size):
                raise ValueError(f'Identity {item["id"]} lies outside unit {item["unit"]} flash extent')
        got = zlib.crc32(flash(offset, length))
        if got != hexnum(item['crc32']):
            raise ValueError(f'Identity {item["id"]} ({item["name"]}): CRC32 {got:08x} differs from the installed image')
    loader = facts['loader']
    lo, size = num(loader['flash_offset']), num(loader['size'])
    stock_loader = flash(lo, size)
    if zlib.crc32(stock_loader) != hexnum(loader['crc32']):
        raise ValueError('Loader CRC32 differs from the installed image')
    dest = num(loader['dest'])
    def stock_word(address: int) -> int:
        if not dest <= address < dest + size or address % 4:
            raise ValueError(f'Loader word {address:#x} is outside the copied loader')
        return struct.unpack_from('<I', stock_loader, address - dest)[0]
    unloaded = unloaded_units(facts)
    for item in [loader['hook'], *loader['applied_patches'], *unloaded.values()]:
        if stock_word(num(item['address'])) != num(item['expected']):
            raise ValueError(f'Loader word {num(item["address"]):#x}: expected-old differs from stock')
    for name, hook in facts['hooks'].items():
        if 'expected' not in hook:
            continue
        unit = stock.units[hook['unit']]
        address = num(hook['address'])
        if unit.data is None or not unit.address <= address < unit.address + len(unit.data) or address % 4:
            raise ValueError(f'Hook {name}: {address:#x} is outside unit {hook["unit"]}')
        word, = struct.unpack_from('<I', unit.data, address - unit.address)
        if word != num(hook['expected']):
            raise ValueError(f'Hook {name} at {address:#x}: expected-old {num(hook["expected"]):#010x} differs from stock {word:#010x}')
    if len(facts['loader'].get('applied_patches', ())) + len(unloaded) + 1 > num(limits['max_loader_patches']):
        raise ValueError('Too many loader patches')
    return {'stock_loader': stock_loader}


# ---------------------------------------------------------------- card

@dataclass
class Card:
    directory: Path
    manifest: dict
    ffinit: bytes
    ffboot: bytes
    complete: bytes
    hashes: dict
    regions: dict[str, tuple[int, int]]      # name -> (address, used size)


def card_reader(facts: Mapping) -> str:
    reader = facts.get('sd_card_read', 'fast')
    if reader not in ('rom', 'fast'):
        raise ValueError(f'Unknown flash-loader SD reader: {reader!r}')
    return reader


def read_card(directory, firmware_id: str, base_ffinit: bytes, *, sd_card_read: str = 'fast') -> Card:
    from . import sd_boot_v1_packed, xp4_mods
    directory = Path(directory)
    for name in REQUIRED_FILES:
        if not (directory / name).is_file():
            raise ValueError(f'{directory}: card file {name} is missing')
    manifest = json.loads((directory / 'manifest.json').read_text())
    if manifest.get('schema') != CARD_SCHEMA or manifest.get('firmware_id') != firmware_id:
        raise ValueError(f'{directory}: not a {CARD_SCHEMA} card for {firmware_id}')
    if manifest.get('sd_card_read') != sd_card_read:
        raise ValueError(f'The source card must be built with --sd-card-read {sd_card_read}')
    ffinit = (directory / 'ffinit.bin').read_bytes()
    ffboot = (directory / 'ffboot.bin').read_bytes()
    packing = manifest.get('packing')
    if xp4_mods.bound_ffinit(firmware_id, base_ffinit, ffboot, packing, sd_card_read) != ffinit:
        raise ValueError('Card ffinit.bin is not reproducible from its ffboot.bin')
    if packing:
        complete = sd_boot_v1_packed.expand(ffboot, packing['complete_bytes'], uninitialized=0)
        if sha(complete) != packing['complete_sha256']:
            raise ValueError('Expanded complete image differs from the card manifest SHA-256')
    else:
        complete = ffboot
    regions = {r['name']: (num(r['address']), num(r['size'])) for r in manifest.get('regions') or []}
    hashes = dict(ffinit=sha(ffinit), ffboot=sha(ffboot), manifest=sha((directory / 'manifest.json').read_bytes()),
                  complete=sha(complete))
    return Card(directory, manifest, ffinit, ffboot, complete, hashes, regions)


# ---------------------------------------------------------------- diff and routing

@dataclass
class Plan:
    loader_patches: list[tuple[int, int, int]]
    sets: dict[str, list[tuple[int, int, int]]]       # handoff, unit6, overlay: card words only
    ignored: list[dict]
    covered: list[tuple[int, int]]
    stock_extents: list[tuple[int, int, str]]


def diff_words(stock: bytes, card: bytes, base: int) -> list[tuple[int, int, int]]:
    if len(stock) % 4 or len(card) != len(stock) or base % 4:
        raise ValueError(f'Extent at {base:#x} is not a word multiple of equal length')
    a = np.frombuffer(stock, '<u4')
    b = np.frombuffer(card, '<u4')
    index = np.flatnonzero(a != b)
    return [(base + 4 * int(i), int(a[i]), int(b[i])) for i in index]


def check_ascending(name: str, patches) -> None:
    previous = -1
    for address, _, _ in patches:
        if address % 4 or address <= previous:
            raise ValueError(f'{name}: patch address {address:#x} is misaligned, repeated or not ascending')
        previous = address


def site_addresses(facts: Mapping) -> dict[int, str]:
    sites = {num(facts['loader']['hook']['address']): 'loader hook'}
    for name, hook in facts['hooks'].items():
        if 'address' in hook:
            sites[num(hook['address'])] = name
    return sites


def plan_diff(facts: Mapping, stock: Stock, derived: Mapping, complete: bytes) -> Plan:
    loader = facts['loader']
    dest, size = num(loader['dest']), num(loader['size'])
    if len(complete) < dest + size:
        raise ValueError('Card RAM image is smaller than the loader')
    stock_extents: list[tuple[int, int, str]] = []
    covered: list[tuple[int, int]] = []
    ignored: list[dict] = []
    sites = site_addresses(facts)
    # Loader: cold-start edits and the applied patches are the only permitted differences.
    ignored_ranges = [(num(i['address']), num(i['address']) + i['size']) for i in loader['cold_start_edits_ignored']]
    applied = {num(p['address']): p for p in loader['applied_patches']}
    found = set()
    stock_loader = derived['stock_loader']
    loader_patches = []
    for address, old, new in diff_words(stock_loader, complete[dest:dest + size], dest):
        if address in sites:
            raise ValueError(f'Card changes loader word {address:#x}, the {sites[address]} site')
        if address in applied:
            patch = applied[address]
            if new != num(patch['replacement']):
                raise ValueError(f'Loader word {address:#x}: card word {new:#010x} differs from the declared replacement')
            found.add(address)
            continue
        changed = [address + k for k in range(4) if (old >> 8 * k & 0xFF) != (new >> 8 * k & 0xFF)]
        if not all(any(lo <= a < hi for lo, hi in ignored_ranges) for a in changed):
            raise ValueError(f'Card changes loader bytes at {address:#x} outside the declared cold-start edits')
        for a in changed:
            ignored.append(dict(address=a, stock=(old >> 8 * (a - address)) & 0xFF, card=(new >> 8 * (a - address)) & 0xFF,
                                area='loader'))
    for address, patch in applied.items():
        if address not in found:
            raise ValueError(f'Card does not carry the declared loader word {address:#x}')
        old, = struct.unpack_from('<I', stock_loader, address - dest)
        loader_patches.append((address, old, num(patch['replacement'])))
    stock_extents.append((dest, dest + size, 'loader'))
    covered.append((dest, dest + size))
    # Words of the loader image the flash-mode loader does not load must still equal flash.
    for item in loader.get('not_loaded_in_flash_mode', ()):
        lo, hi = num(item['address']), num(item['end'])
        want = stock.flash(num(item['must_equal_flash_offset']), hi - lo)
        if complete[lo:hi] != want:
            raise ValueError(f'Card bytes {lo:#x}..{hi:#x} differ from the flash content the loader would not load')
        covered.append((lo, hi))
    # Section table.
    table = facts['table']
    taddress, tsize = num(table['address']), num(table['size'])
    table_ranges = [(num(i['address']), num(i['address']) + i['size']) for i in table.get('ignored', ())]
    stock_table = stock.flash(num(table['flash_offset']), tsize)
    for address, old, new in diff_words(stock_table, complete[taddress:taddress + tsize], taddress):
        changed = [address + k for k in range(4) if (old >> 8 * k & 0xFF) != (new >> 8 * k & 0xFF)]
        if not all(any(lo <= a < hi for lo, hi in table_ranges) for a in changed):
            raise ValueError(f'Card changes table bytes at {address:#x} outside the declared ignored bytes')
        for a in changed:
            ignored.append(dict(address=a, stock=(old >> 8 * (a - address)) & 0xFF, card=(new >> 8 * (a - address)) & 0xFF,
                                area='table'))
    stock_extents.append((taddress, taddress + tsize, 'table'))
    covered.append((taddress, taddress + tsize))
    # Units.
    sets = {'handoff': [], 'unit6': [], 'overlay': []}
    routes = {}
    for name, unit_ids in facts['patch_sets'].items():
        if name == 'forbidden_units':
            continue
        for unit_id in unit_ids['units']:
            routes[unit_id] = name
    forbidden = set(facts['patch_sets']['forbidden_units'])
    unloaded = unloaded_units(facts)
    banked = bank_unit(facts, stock)
    for unit in stock.units.values():
        if unit.data is None:
            continue
        end = unit.address + len(unit.data)
        if end > len(complete):
            raise ValueError(f'Card RAM image ends before unit {unit.id}')
        if banked is not None and unit.id == banked.id:
            continue
        if unit.id in unloaded:         # never loaded on a mod card: no stock bytes to compare or patch
            covered.append((unit.address, end))
            continue
        stock_extents.append((unit.address, end, f'unit{unit.id}'))
        covered.append((unit.address, end))
        card_bytes = complete[unit.address:end]
        if unit.id in forbidden or unit.id not in routes:
            if card_bytes != unit.data:
                first = int(np.flatnonzero(np.frombuffer(card_bytes, np.uint8) != np.frombuffer(unit.data, np.uint8))[0])
                raise ValueError(f'Card changes unit {unit.id} at {unit.address + first:#x}, which accepts no patches')
            continue
        words = diff_words(unit.data, card_bytes, unit.address)
        sets[routes[unit.id]].extend(words)
    arena = num(facts['hooks']['overlay_arena']['base']) if 'overlay_arena' in facts['hooks'] else None
    for bank in stock.banks:
        offset = bank.address - banked.address
        if (arena is not None and bank.address < arena) or offset < 0 or offset + bank.size > len(banked.data):
            raise ValueError(f'Overlay bank {bank.id} lies outside the overlay arena')
        end = bank.address + bank.size
        stock_extents.append((bank.address, end, f'overlay{bank.id}'))
        covered.append((bank.address, end))
        words = diff_words(banked.data[offset:offset + bank.size], complete[bank.address:end], bank.address)
        if banked.id in forbidden or banked.id not in routes:
            if words:
                raise ValueError(f'Card changes overlay bank {bank.id} at {words[0][0]:#x}, which accepts no patches')
            continue
        sets[routes[banked.id]].extend(words)
    for name, patches in sets.items():
        patches.sort()
        check_ascending(name, patches)
        for address, _, _ in patches:
            if address in sites:
                raise ValueError(f'Card changes {address:#x}, the {sites[address]} site')
    return Plan(loader_patches, sets, ignored, covered, stock_extents)


def overlay_unit(facts: Mapping) -> int | None:
    """The unit the overlay patch set routes, or None for a record without one."""
    overlay = facts['patch_sets'].get('overlay')
    return overlay['units'][0] if overlay else None


OVERLAY_HOOK_TARGETS = ('ffl_hook_overlay', 'ffl_hook_overlay_after')


def overlay_stock_function(hooks: Mapping) -> int:
    """The stock routine the resident overlay hook calls: one value, whichever overlay hook declares it."""
    values = {num(hook['stock_function']) for hook in hooks.values()
              if hook.get('target') in OVERLAY_HOOK_TARGETS and 'stock_function' in hook}
    if len(values) != 1:
        raise ValueError(f'Overlay hooks declare {len(values)} stock routines; exactly one is required')
    return values.pop()


def bank_unit(facts: Mapping, stock: Stock):
    """The unit whose decoded image the overlay banks hold (None without banks)."""
    unit_id = overlay_unit(facts)
    if unit_id is not None:
        return stock.units[unit_id]
    if not stock.banks:
        return None
    first = min(bank.address for bank in stock.banks)
    for unit in stock.units.values():
        if unit.data is not None and unit.address <= first < unit.address + len(unit.data):
            return unit
    raise ValueError(f'No unit holds the overlay bank at {first:#x}')


def check_out_of_domain(complete: bytes, covered, regions_extents) -> None:
    """Every nonzero card byte must lie in a stock extent or a mod region."""
    nonzero = np.frombuffer(complete, np.uint8) != 0
    for lo, hi in [*covered, *regions_extents]:
        nonzero[lo:hi] = False
    if nonzero.any():
        first = int(np.flatnonzero(nonzero)[0])
        raise ValueError(f'Card has {int(nonzero.sum())} nonzero bytes outside the stock extents and mod regions, first at {first:#x}')


# ---------------------------------------------------------------- regions

def region_records(address: int, data: bytes) -> tuple[list[tuple[int, int]], list[tuple[int, int]]]:
    """Copy runs (dest, length) and zero runs (dest, length) covering `data` exactly once.

    Blocks are 32 bytes. Zero runs of at least 64 bytes become zero records;
    every other block belongs to a copy run."""
    if address % BLOCK or len(data) % BLOCK:
        raise ValueError('Region extent must be 32-byte aligned')
    blocks = np.frombuffer(data, np.uint8).reshape(-1, BLOCK).any(axis=1).tolist() if data else []
    copies: list[list[int]] = []
    zeros: list[tuple[int, int]] = []
    count = len(blocks)
    i = 0
    while i < count:
        j = i
        while j < count and blocks[j] == blocks[i]:
            j += 1
        start, length = address + i * BLOCK, (j - i) * BLOCK
        if not blocks[i] and length >= ZERO_RUN_MINIMUM:
            zeros.append((start, length))
        elif copies and copies[-1][0] + copies[-1][1] == start:
            copies[-1][1] += length
        else:
            copies.append([start, length])
        i = j
    return [tuple(c) for c in copies], zeros


@dataclass
class RegionExtent:
    name: str
    role: str                   # 'data', 'code' (holds the resident block) or 'text' (a second code window)
    kind: int
    window: tuple[int, int]
    low: int
    high: int
    used_end: int


def region_extents(facts: Mapping, stock: Stock, card: Card) -> dict[str, RegionExtent]:
    """The card's data region, its code region and, when the code region names one that the card
    fills, its text region (`text_region`), each inside its target window."""
    windows = {r['name']: r for r in stock.target['card_regions']}
    exclusive = [n for n in card.regions if n in windows and windows[n].get('executable')
                 and not windows[n].get('text_owners')]
    out = {}

    def extent(name, role, kind):
        if name not in windows or name not in card.regions:
            raise ValueError(f'Region {name} is missing from the mod target or the card manifest')
        window = (num(windows[name]['address']), num(windows[name]['address']) + num(windows[name]['size']))
        address, used = card.regions[name]
        low, high = address, align(address + used, BLOCK)
        if used == 0 or low % BLOCK or not window[0] <= low or high > window[1]:
            raise ValueError(f'Region {name} {low:#x}..{high:#x} is outside its window {window[0]:#x}..{window[1]:#x}')
        if high > len(card.complete):
            raise ValueError(f'Region {name} lies beyond the card RAM image')
        out[name] = RegionExtent(name, role, kind, window, low, high, address + used)

    code_name = facts['regions']['code']
    if code_name not in card.regions and len(exclusive) == 1:
        code_name = exclusive[0]
    data_name = facts['regions']['data']
    if data_name not in card.regions:
        # The data region the card's code region names; a bulk region is not one.
        data_name = windows.get(code_name, {}).get('data_region') or data_name
    extent(data_name, 'data', WINDOW_DATA)
    extent(code_name, 'code', WINDOW_CODE)
    code = out[next(name for name, e in out.items() if e.role == 'code')]
    text = windows[code.name].get('text_region')
    if text is not None and text in card.regions:
        extent(text, 'text', WINDOW_CODE)
    unplaced = [n for n in card.regions if n in windows and windows[n].get('executable') and n not in out]
    if unplaced:
        raise ValueError(f'Card executable regions {", ".join(unplaced)} have no flash-loader window')
    return out


# ---------------------------------------------------------------- placement

def reserved_extents(stock: Stock, facts: Mapping, card: Card | None, w_range: tuple[int, int]) -> list[tuple[int, int, str]]:
    """Every RAM range the stock boot loads or uses, and the FFINIT workspace. A mod card's own regions may lie in the
    place of a unit it does not load (`unloaded_units`)."""
    loader = facts['loader']
    out = [(num(loader['dest']), num(loader['dest']) + num(loader['size']), 'loader')]
    for item in loader.get('not_loaded_in_flash_mode', ()):
        out.append((num(item['address']), num(item['end']), 'loader image tail'))
    out.append((stock.table_address, stock.table_address + num(facts['table']['size']), 'table'))
    unloaded = unloaded_units(facts) if card is not None else ()
    for unit in stock.units.values():
        if unit.address == 0 or unit.id in unloaded:
            continue
        out.append((unit.address, unit.address + max(unit.declared_size, len(unit.data or b'')), f'unit{unit.id}'))
        if unit.bss_size:
            out.append((unit.bss, unit.bss + unit.bss_size, f'unit{unit.id} bss'))
    for bank in stock.banks:
        out.append((bank.address, bank.address + bank.size, f'overlay{bank.id}'))
    if card is not None:
        for item in card.manifest.get('layout') or ():
            if item.get('ram') is None:
                continue
            low, high = num(item['ram']), num(item['end'])
            if any(num(w['address']) <= low and high <= num(w['address']) + num(w['size']) for w in stock.target['card_regions']):
                continue            # the card's own mod regions
            if any(unit.address <= low and high <= unit.address + unit.declared_size
                   for unit in stock.units.values() if unit.id in unloaded):
                continue            # the full card's copy of a unit this card does not load
            out.append((num(item['ram']), num(item['end']), f'card layout {item["name"]}'))
    out.append((*w_range, 'FFINIT workspace'))
    return out


def workspace_range(facts: Mapping, ffinit: bytes) -> tuple[int, int]:
    layout = json.loads((registry.ROOT / 'fujimod/crates/recovery/assets/sd-boot-v1-xp4-loader.generated.json').read_text())
    config = 0x4000 + layout['ffinit']['symbols']['ffinit_config']
    workspace, = struct.unpack_from('<I', ffinit, config + 0xC)
    if workspace == 0:
        from . import xp4_sd_autostart
        autostart = xp4_sd_autostart.load_facts(facts['firmware_id'])
        workspace = num(autostart['sram']['workspace'])
    return workspace, workspace + num(facts['stage'].get('workspace_size', 0x5000))


def check_disjoint(label: str, interval: tuple[int, int], others, allow_names=()) -> None:
    for lo, hi, name in others:
        if name in allow_names:
            continue
        if intervals_overlap(interval, (lo, hi)):
            raise ValueError(f'{label} {interval[0]:#x}..{interval[1]:#x} overlaps {name} {lo:#x}..{hi:#x}')


# ---------------------------------------------------------------- building

@dataclass
class Built:
    """An ARM build product: bytes at their link address, symbols, ELF for debug."""
    image: bytes
    symbols: dict[str, int]
    elf: bytes = b''
    info: dict = field(default_factory=dict)


@dataclass
class Builders:
    stage: Callable[[int], Built]       # run address
    resident: Callable[[int, int], Built]


def hook_install_words(facts: Mapping, symbols: Mapping[str, int]) -> list[tuple[int, int, int]]:
    out = []
    for name, hook in facts['hooks'].items():
        if hook.get('kind') in (None, 'none') or 'expected' not in hook:
            continue
        address = num(hook['address'])
        target = symbols[hook['target']]
        out.append((address, num(hook['expected']), encode_hook(hook, address, target)))
    out.sort()
    return out


def resident_data_blob(facts: Mapping, stock: Stock, sets: Mapping[str, list]) -> bytes:
    limits = facts['limits']
    hooks = facts['hooks']
    offsets, at = {}, RESIDENT_HEADER_SIZE
    for name, _ in RESIDENT_SET_FIELDS:
        offsets[name] = (at, len(sets[name]))
        at += WORD_PATCH_SIZE * len(sets[name])
    unit_id = overlay_unit(facts)
    head = bytearray(RESIDENT_HEADER_SIZE)
    struct.pack_into('<2I', head, 0x00, RESIDENT_MAGIC, WIRE_VERSION)
    struct.pack_into('<I', head, 0x3C, num(limits['spin_limit']))
    struct.pack_into('<I', head, 0x40, num(hooks['unit6_load']['stock_function']))
    if unit_id is not None:         # without an overlay hook the overlay fields stay zero and nothing calls it
        struct.pack_into('<I', head, 0x44, overlay_stock_function(hooks))
        struct.pack_into('<I', head, 0x48, num(hooks['overlay_arena']['base']))
        struct.pack_into('<I', head, 0x4C, len(stock.units[unit_id].data))
    for name, field_offset in RESIDENT_SET_FIELDS:
        struct.pack_into('<2I', head, field_offset, *offsets[name])
    struct.pack_into('<I', head, RESIDENT_OVERLAY_PENDING, len(sets['overlay']))
    body = b''.join(pack_word_patches(sets[name]) for name, _ in RESIDENT_SET_FIELDS)
    return bytes(head) + body


def card_words(ffboot: bytes) -> dict[str, list[tuple[int, int, int]]]:
    """The stock words a finished ffboot.bin changes: (address, stock word, SD card word) of every resident patch set,
    hook installs included. The stock variant has no resident block and gives {}."""
    parsed = parse_ffboot(ffboot)
    # The whole file is loaded at address 0, so a copy's source is a file offset.
    start = next((dest for dest, src, length in parsed['copies'] if length >= 8 and
                  struct.unpack_from('<2I', ffboot, src) == (RESIDENT_MAGIC, WIRE_VERSION)), None)
    if start is None:
        return {}

    def read(offset: int, size: int) -> bytes:
        out = bytearray(size)     # a long run of zeros is a zero record, not a copy
        for dest, src, length in parsed['copies']:
            low, high = max(dest, start + offset), min(dest + length, start + offset + size)
            if low < high:
                out[low - start - offset:high - start - offset] = ffboot[src + low - dest:src + high - dest]
        return bytes(out)

    head = read(0, RESIDENT_HEADER_SIZE)
    sets = {}
    for name, field_offset in RESIDENT_SET_FIELDS:
        at, count = struct.unpack_from('<2I', head, field_offset)
        sets[name] = list(struct.iter_unpack('<3I', read(at, WORD_PATCH_SIZE * count)))
    return sets


@dataclass
class Result:
    ffinit: bytes
    ffboot: bytes
    manifest: dict
    debug: dict[str, bytes]


def build_card(facts: Mapping, stock: Stock, builders: Builders, base_ffinit: bytes, *, card: Card | None,
               led: bool = True, builder_sha256: str = '', facts_sha256: str = '',
               calibrate_on_identity: bool = False) -> Result:
    """Assemble ffinit.bin and ffboot.bin. `card=None` builds the stock-from-flash variant."""
    from . import xp4_mods
    derived = verify_facts(facts, stock)
    limits = facts['limits']
    stage_cfg = facts['stage']
    run_address, stage_size = num(stage_cfg['address']), num(stage_cfg['size'])
    stage = builders.stage(run_address)
    if len(stage.image) < STAGE_IMAGE_MIN or len(stage.image) % 4:
        raise ValueError('Stage image must be a word multiple of at least 0x200 bytes')
    if stage.image[HEADER_OFFSET:HEADER_OFFSET + HEADER_SIZE] != bytes(HEADER_SIZE):
        raise ValueError('Stage image header area is not blank')
    w_range = workspace_range(facts, base_ffinit)

    plan = None
    extents: dict[str, RegionExtent] = {}
    resident = None
    sets: dict[str, list] = {'handoff': [], 'unit6': [], 'overlay': []}
    loader_patches: list[tuple[int, int, int]] = []
    copies: list[tuple[int, bytes]] = []        # (dest, bytes)
    zeros: list[tuple[int, int]] = []
    placement: dict = {}
    if card is not None:
        check_mod_support(facts)
        if stock.target is None:
            raise ValueError('Stock material was loaded without its mod target')
        extents = region_extents(facts, stock, card)
        reserved = reserved_extents(stock, facts, card, w_range)
        for extent in extents.values():
            check_disjoint(f'Region {extent.name}', (extent.low, extent.high), reserved)
        plan = plan_diff(facts, stock, derived, card.complete)
        check_out_of_domain(card.complete, plan.covered, [(e.low, e.high) for e in extents.values()])
        code = next(e for e in extents.values() if e.role == 'code'); data = next(e for e in extents.values() if e.role == 'data')
        align_to = num(facts['regions']['resident']['align'])
        r_code, r_data = align(code.used_end, align_to), align(data.used_end, align_to)
        resident = builders.resident(r_code, r_data)
        targets = {hook['target'] for hook in facts['hooks'].values() if 'target' in hook}
        for symbol in sorted({'ffl_hook_handoff', 'ffl_hook_unit6', *targets}):
            if symbol not in resident.symbols:
                raise ValueError(f'Resident build has no symbol {symbol}')
        installs = hook_install_words(facts, resident.symbols)
        handoff_branch = encode_branch('b', num(facts['loader']['hook']['address']), resident.symbols['ffl_hook_handoff'])
        sets = {name: list(words) for name, words in plan.sets.items()}
        sets['handoff'] = sorted(installs + sets['handoff'])
        check_ascending('handoff', sets['handoff'])
        loader_patches = [(num(facts['loader']['hook']['address']), num(facts['loader']['hook']['expected']), handoff_branch),
                          *plan.loader_patches,
                          *((num(item['address']), num(item['expected']), num(item['replacement']))
                            for item in unloaded_units(facts).values())]
        blob = resident_data_blob(facts, stock, sets)
        code_end, data_end = r_code + len(resident.image), r_data + len(blob)
        if code_end > code.window[1] or data_end > data.window[1]:
            raise ValueError('Resident block does not fit the tail of its region window')
        for lo, hi, label in ((r_code, code_end, 'Resident code'), (r_data, data_end, 'Resident data')):
            check_disjoint(label, (lo, hi), reserved)
        placement = dict(resident_code=r_code, resident_data=r_data, code_size=len(resident.image), data_size=len(blob))
        for extent in extents.values():
            region_bytes = card.complete[extent.low:extent.high]
            c, z = region_records(extent.low, region_bytes)
            copies += [(d, card.complete[d:d + n]) for d, n in c]
            zeros += z
        copies.append((r_code, bytes(resident.image)))
        copies.append((r_data, blob))
    else:
        loader_patches = [(num(p['address']), num(p['expected']), num(p['replacement']))
                          for p in facts['loader']['applied_patches']]
    for name, patches in sets.items():
        if len(patches) > num(limits['max_patches_per_set']):
            raise ValueError(f'Patch set {name} has too many words')

    loader = facts['loader']
    windows = [(num(loader['dest']), num(loader['dest']) + num(loader['size']), WINDOW_LOADER)]
    for extent in extents.values():
        windows.append((*extent.window, extent.kind))
    identity = [dict(flash_offset=num(i['flash_offset']), length=num(i['length']), crc32=hexnum(i['crc32']), id=i['id'])
                for i in facts['identity']]
    if (len(loader_patches) > num(limits['max_loader_patches']) or len(copies) > num(limits['max_copy_records'])
            or len(zeros) > num(limits['max_zero_records'])):
        raise ValueError('Record counts exceed the declared limits')

    # Layout: [stage image][tables] relocated, then blobs.
    tables = [('identity', pack_identity(identity), len(identity)),
              ('loader_patch', pack_word_patches(loader_patches), len(loader_patches)),
              ('window', pack_windows(windows), len(windows)),
              ('copy', b'\0' * (COPY_SIZE * len(copies)), len(copies)),
              ('zero', pack_zeros(zeros), len(zeros))]
    cursor = align(len(stage.image), 4)
    table_off = {}
    for name, blob_bytes, _ in tables:
        table_off[name] = cursor
        cursor += len(blob_bytes)
    relocated_end = align(cursor, BLOCK)
    reloc_size = relocated_end - HEADER_OFFSET
    if reloc_size > RELOC_LIMIT:
        raise ValueError(f'Relocated stage image {reloc_size:#x} exceeds {RELOC_LIMIT:#x}')
    blob_at = relocated_end
    copy_records = []
    blob_layout = []
    for dest, data in copies:
        if dest % BLOCK:
            raise ValueError(f'Copy destination {dest:#x} is not 32-byte aligned')
        padded = pad(data, BLOCK)
        copy_records.append((dest, blob_at, len(padded)))
        blob_layout.append((dest, blob_at, len(data)))
        blob_at += len(padded)
    file_size = align(blob_at, FILE_PAD)
    if file_size > num(limits['max_ffboot_bytes']):
        raise ValueError(f'ffboot.bin {file_size} bytes exceeds the {num(limits["max_ffboot_bytes"])} byte limit')

    # Address checks: stage window, payload, workspace, regions.
    stage_window = (run_address, run_address + stage_size)
    if intervals_overlap(stage_window, w_range):
        raise ValueError('Stage window overlaps the FFINIT workspace')
    reserved_all = reserved_extents(stock, facts, None, w_range)
    stage_unit_id = int(stage_cfg['unit'])
    stage_unit = stock.units.get(stage_unit_id)
    if stage_unit is None:
        raise ValueError(f'Stage unit {stage_unit_id} is not in the stock load map')
    check_disjoint('Stage window', stage_window, reserved_all, allow_names=(f'unit{stage_unit_id}',))
    if not (stage_unit.address <= stage_window[0]
            and stage_window[1] <= stage_unit.address + stage_unit.declared_size):
        raise ValueError('Stage window is not inside its declared stock unit')
    for extent in extents.values():
        if intervals_overlap(stage_window, (extent.low, extent.high)):
            raise ValueError(f'Stage window overlaps region {extent.name}')
    if intervals_overlap((0, file_size), stage_window):
        raise ValueError('ffboot.bin overlaps the stage window')
    if intervals_overlap((0, file_size), w_range):
        raise ValueError('ffboot.bin overlaps the FFINIT workspace')

    flags = ((FLAG_APPLY_MODS if card is not None else 0) | (FLAG_LED if led else 0)
             | (FLAG_CALIBRATE_ON_IDENTITY if calibrate_on_identity else 0))
    if led:
        led_cfg = facts.get('led')
        if led_cfg is None:
            raise ValueError(f'{facts["firmware_id"]} flash-loader.json has no LED facts; use --no-led')
        led_values = tuple(num(led_cfg[key]) for key in ('register', 'on', 'off', 'half_period_cycles'))
    else:
        led_values = (0, 0, 0, 0)
    header = dict(
        magic=HEADER_MAGIC, version=WIRE_VERSION, flags=flags, file_size=file_size, payload_base=0,
        reloc_size=reloc_size, run_address=run_address, stage_main=stage.symbols['ffl_stage_main'],
        stack_top=num(stage_cfg['stack_top']),
        identity_off=table_off['identity'] - HEADER_OFFSET, identity_count=len(identity),
        loader_dest=num(loader['dest']), loader_flash_off=num(loader['flash_offset']), loader_size=num(loader['size']),
        loader_crc32=hexnum(loader['crc32']),
        loader_patch_off=table_off['loader_patch'] - HEADER_OFFSET, loader_patch_count=len(loader_patches),
        window_off=table_off['window'] - HEADER_OFFSET, window_count=len(windows),
        copy_off=table_off['copy'] - HEADER_OFFSET, copy_count=len(copy_records),
        zero_off=table_off['zero'] - HEADER_OFFSET, zero_count=len(zeros),
        led_register=led_values[0], led_on=led_values[1], led_off=led_values[2], led_half_period=led_values[3],
        resident_code=placement.get('resident_code', 0), resident_data=placement.get('resident_data', 0))
    image = bytearray(file_size)
    image[:len(stage.image)] = stage.image
    image[HEADER_OFFSET:HEADER_OFFSET + HEADER_SIZE] = pack_header(header, pack_flash_params(facts['controller']))
    tables[3] = ('copy', pack_copies(copy_records), len(copy_records))
    for name, blob_bytes, _ in tables:
        image[table_off[name]:table_off[name] + len(blob_bytes)] = blob_bytes
    for (dest, at, length), (_, data) in zip(blob_layout, copies):
        image[at:at + length] = data
    ffboot = bytes(image)
    from . import xp4_sd_autostart

    ffinit = xp4_sd_autostart.bind_ffboot(base_ffinit, ffboot)

    result = Result(ffinit, ffboot, {}, {})
    self_check(facts, stock, derived, card, extents, ffboot, resident, sets, loader_patches)
    result.manifest = manifest_for(facts, stock, card, ffinit, ffboot, led, builder_sha256, facts_sha256, stage, resident,
                                   plan, sets, loader_patches, header, table_off, blob_layout, copies, zeros, placement,
                                   w_range, installs=hook_install_words(facts, resident.symbols) if resident else [])
    result.debug = {'stage.elf': stage.elf, **({'resident.elf': resident.elf} if resident else {})}
    return result


# ---------------------------------------------------------------- self-check

@dataclass
class Expanded:
    """RAM after the flash-loader stage ran: `before` is the pattern plus the loaded ffboot."""
    ram: np.ndarray
    before: np.ndarray
    allowed: list[tuple[int, int]]
    parsed: dict


def expand_to_ram(ffboot: bytes, flash: Callable[[int, int], bytes], fill: int = 0) -> Expanded:
    """Model the on-camera stage over DRAM holding `fill`: relocate, copy, zero, load the stock loader, patch it.

    `flash(offset, length)` returns stock serial-flash bytes. The result is the RAM the stock loader
    starts from; no resident hook code runs here.
    """
    parsed = parse_ffboot(ffboot)
    top = max([len(ffboot), parsed['run_address'] + parsed['reloc_size'], parsed['loader_dest'] + parsed['loader_size'],
               *(d + n for d, _, n in parsed['copies']), *(d + n for d, n in parsed['zeros'])])
    top = align(top + 0x1000, 0x1000)
    ram = np.full(top, fill, np.uint8)
    ram[:len(ffboot)] = np.frombuffer(ffboot, np.uint8)
    before = ram.copy()
    run = parsed['run_address']
    ram[run:run + parsed['reloc_size']] = before[HEADER_OFFSET:HEADER_OFFSET + parsed['reloc_size']]
    # Tables are read from the relocated copy, as the stage does.
    moved = parse_ffboot_at(bytes(ram[run - HEADER_OFFSET:run + parsed['reloc_size']]), parsed['reloc_size'])
    if moved != {k: parsed[k] for k in moved}:
        raise ValueError('Relocated stage tables differ from the file')
    allowed = [(run, run + parsed['reloc_size'])]
    for dest, src, length in parsed['copies']:
        if src % BLOCK or length % BLOCK or dest % BLOCK:
            raise ValueError('Copy record is not 32-byte aligned')
        ram[dest:dest + length] = ram[src:src + length].copy()
        allowed.append((dest, dest + length))
    for dest, length in parsed['zeros']:
        if dest % BLOCK or length % BLOCK:
            raise ValueError('Zero record is not 32-byte aligned')
        ram[dest:dest + length] = 0
        allowed.append((dest, dest + length))
    ld, lsize = parsed['loader_dest'], parsed['loader_size']
    loader = flash(parsed['loader_flash_off'], lsize)
    if zlib.crc32(loader) != parsed['loader_crc32']:
        raise ValueError('Self-check: loader CRC32 mismatch')
    ram[ld:ld + lsize] = np.frombuffer(loader, np.uint8)
    allowed.append((ld, ld + lsize))
    for address, old, new in parsed['loader_patches']:
        if not ld <= address < ld + lsize:
            raise ValueError(f'Self-check: loader patch {address:#x} is outside the loader')
        got, = struct.unpack_from('<I', ram, address)
        if got != old:
            raise ValueError(f'Self-check: loader word {address:#x} is {got:#x}, expected {old:#x}')
        struct.pack_into('<I', ram, address, new)
    return Expanded(ram, before, allowed, parsed)


def self_check(facts, stock, derived, card, extents, ffboot, resident, sets, loader_patches) -> None:
    """Model the stage over a nonzero DRAM pattern and compare with the intended final RAM."""
    expanded = expand_to_ram(ffboot, stock.flash, 0xA5)
    ram, before, allowed, parsed = expanded.ram, expanded.before, expanded.allowed, expanded.parsed
    # Everything outside the windows keeps its value; the payload bytes below the loader copy are consumed first.
    changed = np.flatnonzero(ram != before)
    mask = np.ones(len(changed), bool)
    for lo, hi in allowed:
        mask &= ~((changed >= lo) & (changed < hi))
    if mask.any():
        raise ValueError(f'Self-check: the stage changes RAM outside its windows, first at {int(changed[mask][0]):#x}')
    if card is not None:
        for extent in extents.values():
            if bytes(ram[extent.low:extent.high]) != card.complete[extent.low:extent.high]:
                raise ValueError(f'Self-check: region {extent.name} does not match the card')
        code_at = parsed['resident_code']
        if bytes(ram[code_at:code_at + len(resident.image)]) != resident.image:
            raise ValueError('Self-check: resident code was not installed intact')
        for address, old, new in loader_patches:
            if address == num(facts['loader']['hook']['address']):
                target = decode_branch_target(new, address)
                if target != resident.symbols['ffl_hook_handoff']:
                    raise ValueError('Self-check: handoff branch does not reach the resident hook')
    for name, patches in sets.items():
        check_ascending(name, patches)
    for address, expected, replacement in sets.get('handoff', ()):
        for hook in facts['hooks'].values():
            if hook.get('address') is not None and num(hook['address']) == address and hook.get('kind') in ('b', 'bl'):
                if decode_branch_target(replacement, address) != resident.symbols[hook['target']]:
                    raise ValueError(f'Self-check: hook at {address:#x} does not reach {hook["target"]}')
            elif hook.get('address') is not None and num(hook['address']) == address and hook.get('kind') in ('movw', 'movt'):
                kind, register, half = decode_movw_movt(replacement)
                value = resident.symbols[hook['target']]
                if (kind, register) != (hook['kind'], hook['register']) or half != (value & 0xFFFF if kind == 'movw' else value >> 16):
                    raise ValueError(f'Self-check: hook at {address:#x} does not load {hook["target"]}')


def parse_ffboot_at(relocated: bytes, reloc_size: int) -> dict:
    """The tables as the stage reads them: offsets from the relocated header start."""
    h = dict(zip(HEADER_WORDS, struct.unpack_from(f'<{len(HEADER_WORDS)}I', relocated, HEADER_OFFSET)))
    def table(offset_name, count_name, fmt, size):
        at = HEADER_OFFSET + h[offset_name]
        if at + h[count_name] * size > HEADER_OFFSET + reloc_size:
            raise ValueError(f'{offset_name} lies outside the relocated image')
        return [struct.unpack_from(fmt, relocated, at + i * size) for i in range(h[count_name])]
    return dict(identity=table('identity_off', 'identity_count', '<4I', IDENTITY_SIZE),
                loader_patches=table('loader_patch_off', 'loader_patch_count', '<3I', WORD_PATCH_SIZE),
                windows=table('window_off', 'window_count', '<3I', WINDOW_SIZE),
                copies=table('copy_off', 'copy_count', '<3I', COPY_SIZE),
                zeros=table('zero_off', 'zero_count', '<2I', ZERO_SIZE))


# ---------------------------------------------------------------- manifest

def set_record(patches) -> dict:
    packed = pack_word_patches(patches)
    return dict(count=len(patches), first=patches[0][0] if patches else None, last=patches[-1][0] if patches else None,
                sha256=sha(packed))


def words(patches) -> list[dict]:
    return [dict(address=a, expected=e, replacement=r) for a, e, r in patches]


def manifest_for(facts, stock, card, ffinit, ffboot, led, builder_sha256, facts_sha256, stage, resident, plan, sets,
                 loader_patches, header, table_off, blob_layout, copies, zeros, placement, w_range, installs):
    source = None
    if card is not None:
        source = dict(directory=card.directory.name, **card.hashes)
    card_sets = plan.sets if plan else {name: [] for name in sets}
    return dict(
        schema=MANIFEST_SCHEMA, firmware_id=facts['firmware_id'], firmware_sha256=stock.firmware_sha256,
        sd_card_read=card_reader(facts),
        variant='mods' if card is not None else 'stock-from-flash', camera_actions=0, accepted=False, led=led,
        inputs=dict(source_card=source, flash_loader_json_sha256=facts_sha256, builder_sha256=builder_sha256,
                    stage=stage.info, resident=resident.info if resident else None),
        files=dict(**{name: dict(bytes=len(data), sha256=sha(data), crc32=f'{zlib.crc32(data):08x}')
                      for name, data in (('ffinit.bin', ffinit), ('ffboot.bin', ffboot))}),
        layout=dict(run_address=header['run_address'], reloc_size=header['reloc_size'], stage_main=header['stage_main'],
                    tables={name: dict(offset=off) for name, off in table_off.items()},
                    blobs=[dict(dest=d, file_offset=o, bytes=n) for d, o, n in blob_layout],
                    workspace=[w_range[0], w_range[1]]),
        regions=dict(copy_bytes=sum(len(d) for _, d in copies), copy_records=len(copies),
                     zero_bytes=sum(n for _, n in zeros), zero_records=len(zeros)),
        resident=(dict(code=placement['resident_code'], data=placement['resident_data'], code_size=placement['code_size'],
                       data_size=placement['data_size'], symbols=dict(sorted(resident.symbols.items())))
                  if resident else None),
        patches=dict(
            loader=dict(count=len(loader_patches), words=words(loader_patches)),
            hook_installs=dict(count=len(installs), words=words(installs)),
            sets={name: dict(card_words=len(card_sets[name]), **set_record(sets[name])) for name in sets}),
        identity=[dict(id=i['id'], name=i['name'], flash_offset=num(i['flash_offset']), length=num(i['length']),
                       crc32=i['crc32']) for i in facts['identity']],
        ignored=plan.ignored if plan else [])


# ---------------------------------------------------------------- command line

def default_builders_for(build_root: Path | None = None) -> Builders:
    from . import xp4_flash_loader_build as build
    root = Path(build_root) if build_root else registry.ROOT / 'out/xp4-flash-loader'
    sources = {path.name: sha(path.read_bytes()) for path in sorted(build.SOURCE.glob('*')) if path.is_file()}
    info = dict(toolchain=build.TOOLCHAIN, flags=list(build.FLAGS), sources=sources)
    def stage(run_address: int) -> Built:
        product = build.build_stage(root, run_address)
        # File prefix: entry code at 0, blank header at 0x100, relocated image at 0x200.
        image = product.entry + bytes(HEADER_SIZE) + product.image
        return Built(image, dict(product.symbols), product.elf.read_bytes(), info)
    def resident(code: int, data: int) -> Built:
        product = build.build_resident(code, data, root)
        return Built(product.code, dict(product.symbols), product.elf.read_bytes(), info)
    return Builders(stage, resident)


def default_builders(args) -> Builders:
    return default_builders_for(args.build_root)


def write_result(result: Result, output: Path, *, exist_ok: bool = False) -> None:
    output.mkdir(parents=True, exist_ok=exist_ok)
    (output / 'ffinit.bin').write_bytes(result.ffinit)
    (output / 'ffboot.bin').write_bytes(result.ffboot)
    (output / 'manifest.json').write_text(json.dumps(result.manifest, indent=2) + '\n')
    if any(result.debug.values()):
        (output / 'debug').mkdir(exist_ok=exist_ok)
        for name, data in result.debug.items():
            (output / 'debug' / name).write_bytes(data)


def base_ffinit_for(firmware_id: str, *, sd_card_read: str = 'fast') -> bytes:
    from fujimod import recovery
    recipe = recovery.recipe(firmware_id)
    entry = registry.load(firmware_id)
    source = registry.source_path(entry).read_bytes()
    if recipe.get('missing'):
        api = recipe['file_api']
        ffinit, _ = recovery.compile_ffinit(
            firmware_id, source, b'', api['load_address'], api, 0x00400000, sd_card_read=sd_card_read)
        return ffinit
    return recovery.build(firmware_id, source, sd_card_read=sd_card_read)['ffinit.bin']


def build_from_ram_image(firmware_id: str, complete: bytes, mod_manifest: Mapping, output: Path, *,
                         base_ffinit: bytes, build_root: Path | None = None,
                         led: bool = True, exist_ok: bool = False,
                         skip_identity: tuple[str, ...] = (), source_dir: Path | None = None) -> Result:
    """Build a flash-loader card from an already-composed full RAM image and mod manifest."""
    if not exist_ok and output.exists():
        raise ValueError(f'{output} exists; use a fresh output directory')
    facts = load_facts(firmware_id)
    if skip_identity:
        names = {item['name'] for item in facts['identity']}
        if not set(skip_identity) <= names or len(skip_identity) >= len(names):
            raise ValueError(f'Cannot skip identity entries {sorted(skip_identity)} of {sorted(names)}')
        facts = dict(facts, identity=[item for item in facts['identity'] if item['name'] not in skip_identity])
    check_mod_support(facts)
    stock = load_stock(firmware_id, mod_target=True)
    if stock.firmware_sha256 != facts['source_sha256']:
        raise ValueError('Stock material and facts identify different updates')
    regions = {r['name']: (num(r['address']), num(r['size'])) for r in mod_manifest.get('regions') or []}
    card = Card(
        directory=source_dir or Path('.'),
        manifest=dict(mod_manifest),
        ffinit=base_ffinit,
        ffboot=complete,
        complete=complete,
        hashes=dict(ffinit=sha(base_ffinit), ffboot=sha(complete),
                    manifest=sha(json.dumps(mod_manifest, sort_keys=True).encode()),
                    complete=sha(complete)),
        regions=regions,
    )
    entry = registry.load(firmware_id)
    result = build_card(facts, stock, default_builders_for(build_root), base_ffinit, card=card, led=led,
                        builder_sha256=sha(Path(__file__).read_bytes()),
                        facts_sha256=sha(stock_facts.firmware_file(entry, 'flash-loader.json').read_bytes()),
                        calibrate_on_identity=bool(skip_identity))
    if skip_identity:
        result.manifest['identity_skipped'] = sorted(skip_identity)
    write_result(result, output, exist_ok=exist_ok)
    return result


def build_from_card(firmware_id: str, from_card: Path | None, output: Path, *,
                    build_root: Path | None = None, base_ffinit: Path | None = None,
                    led: bool = True, exist_ok: bool = False, skip_identity: tuple[str, ...] = ()) -> Result:
    """`skip_identity` names identity entries the card does not check. The rescue SD card skips
    `header`, the first 2 KiB of block 0, which is what it repairs; the firmware it boots is
    still identified by the other entries. Such a card also calibrates the flash read on its first
    identity entry when the training prefix in block 0's first 16 bytes is gone."""
    if not exist_ok and output.exists():
        raise ValueError(f'{output} exists; use a fresh output directory')
    facts = load_facts(firmware_id)
    if skip_identity:
        names = {item['name'] for item in facts['identity']}
        if not set(skip_identity) <= names or len(skip_identity) >= len(names):
            raise ValueError(f'Cannot skip identity entries {sorted(skip_identity)} of {sorted(names)}')
        facts = dict(facts, identity=[item for item in facts['identity'] if item['name'] not in skip_identity])
    if from_card:
        check_mod_support(facts)
    stock = load_stock(firmware_id, mod_target=from_card is not None)
    if stock.firmware_sha256 != facts['source_sha256']:
        raise ValueError('Stock material and facts identify different updates')
    reader = card_reader(facts)
    base = base_ffinit.read_bytes() if base_ffinit else base_ffinit_for(firmware_id, sd_card_read=reader)
    card = read_card(from_card, firmware_id, base, sd_card_read=reader) if from_card else None
    entry = registry.load(firmware_id)
    result = build_card(facts, stock, default_builders_for(build_root), base, card=card, led=led,
                        builder_sha256=sha(Path(__file__).read_bytes()),
                        facts_sha256=sha(stock_facts.firmware_file(entry, 'flash-loader.json').read_bytes()),
                        calibrate_on_identity=bool(skip_identity))
    if skip_identity:
        result.manifest['identity_skipped'] = sorted(skip_identity)
    write_result(result, output, exist_ok=exist_ok)
    return result


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('firmware_id')
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument('--from-card', type=Path, help='Complete mod card directory (ffinit.bin, ffboot.bin, manifest.json)')
    mode.add_argument('--stock', action='store_true', help='No-mod variant: boot installed firmware unchanged')
    parser.add_argument('--output', type=Path, required=True, help='New directory for the flash-loader card')
    parser.add_argument('--build-root', type=Path)
    parser.add_argument('--base-ffinit', type=Path, help='Matching FFINIT to bind instead of the one the recovery bindings build')
    parser.add_argument('--no-led', action='store_true')
    args = parser.parse_args(argv)
    result = build_from_card(
        args.firmware_id,
        args.from_card,
        args.output,
        build_root=args.build_root,
        base_ffinit=args.base_ffinit,
        led=not args.no_led,
    )
    print(json.dumps({k: result.manifest[k] for k in ('variant', 'files', 'regions')}, indent=2))
    return 0


if __name__ == '__main__':
    try:
        sys.exit(main())
    except ValueError as error:
        sys.exit(f'xp4_flash_loader: {error}')
