"""Settings store and settings bank write watch for X-Processor 4 mod runs.

`SettingsWatch` watches stores into the settings ranges of a run through the native memory
observer (`memory_watch_begin`, `memory_watch_state`, `memory_watch_end`) and judges the CPU
stores with two checks:

- `mod-stores`: a CPU store whose PC is inside the mod's code ranges fails. Attribution uses the
  store's PC only. CPU records carry the PC and SP but no link register; the SP is kept as evidence
  and not used for attribution. A stock writer called by mod code, or a store deferred to another
  thread, is not attributed here.
- `stock-values`: every byte value stored into a watched range must appear in a reference
  recorded by the same tool from a stock run. A byte value the stock run never wrote fails, which
  also covers indirect writes the PC check cannot attribute.

The observer records no value for a CPU store wider than 8 bytes; such a store's PC is still
checked. It records device-model bus stores (`model-bus-write`) without a value or PC. The bytes
of both are counted per range and, unless a check fails, make the result `unchecked`; a stock run
with an unrecorded CPU store value cannot become a reference. Host stores (the harness itself)
are counted per range, not judged.

Without a reference, `stock-values` is `unchecked`. An observer violation, such as the record
limit, makes the result `unchecked`. Neither ever passes by default.

Watched walkthrough ranges are derived from the mod target's `audit.persistent` block
(`settings_bank0` and `settings_store`), cross-checked against `firmware/<id>/facts.json`
(`cfgdata_location` pointer) and the catalog's `dram_address_space.limit_bytes` via
`tools.catalog_records.firmware_directory`.

    python -m tools.sd_boot.xp4_settings_watch record-stock --firmware xt3-511 --out REF.json
    python -m tools.sd_boot.xp4_settings_watch verify --firmware xt3-511 --card CARD --build BUILD
    python -m tools.sd_boot.xp4_settings_watch reference --firmware xt3-511 --records STOCK.json --out REFERENCE.json
    python -m tools.sd_boot.xp4_settings_watch check --firmware xt3-511 --records MOD.json \\
        --reference REFERENCE.json --card MANIFEST.json
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import struct
import sys
import tempfile

from tools import catalog_records, firmware_registry, stock_facts
from tools.sd_boot import xp4_mods

ROOT = Path(__file__).resolve().parents[2]
REFERENCE_SCHEMA = 'xp4-settings-watch-reference-v2'
REFERENCE_FILENAME = 'settings-watch-reference.json'
REFERENCE_DATA_SUFFIX = '.generated.swr'
REFERENCE_BINARY_FORMAT = 'xswr-v1'
REFERENCE_BINARY_MAGIC = b'XSWR'
REFERENCE_BINARY_VERSION = 1
RECORD_LIMIT = 2_000_000
DEFAULT_DRAIN_INSTRUCTIONS = 50_000_000
WALKTHROUGH_RANGE_NAMES = ('settings_bank0', 'settings_store')
COUNTED_SOURCES = ('host-write', 'model-bus-write')


def number(value):
    return int(value, 0) if isinstance(value, str) else value


def load_target(firmware_id, root=ROOT):
    return json.loads((Path(root) / 'decomp/mods/targets' / f'{firmware_id}.json').read_text())


def firmware_dir(firmware_id, root=ROOT):
    """Locate a firmware's directory under `root` through `tools.firmware_registry`."""
    return Path(_entry(firmware_id, root)['_dir'])


def _entry(firmware_id, root):
    registry_root = None if Path(root).resolve() == ROOT.resolve() else Path(root)
    return firmware_registry.load(firmware_id, root=registry_root)


def load_facts(firmware_id, root=ROOT):
    """Load the `facts` mapping of the firmware's facts.json."""
    path = stock_facts.firmware_file(_entry(firmware_id, root), 'facts.json')
    if not path.is_file():
        raise ValueError(f'No facts.json for {firmware_id}: {path}')
    return json.loads(path.read_text()).get('facts') or {}


def cfgdata_pointer_address(firmware_id, *, facts=None, root=ROOT):
    """Address of the `cfgdata_location` pointer in RAM, or None if not declared as a pointer."""
    facts = load_facts(firmware_id, root=root) if facts is None else facts
    location = (facts.get('cfgdata_location') or {}).get('value')
    if isinstance(location, dict) and location.get('kind') == 'pointer':
        return number(location['address'])
    return None


def dram_address_limit(firmware_id):
    """Upper DRAM address limit from `tools.catalog_records.firmware_directory`, or None if unlisted."""
    try:
        directory = catalog_records.firmware_directory(firmware_id)
    except KeyError:
        return None
    firmware_path = directory / 'firmware.json'
    if not firmware_path.is_file():
        return None
    document = json.loads(firmware_path.read_text())
    limit = (document.get('dram_address_space') or {}).get('limit_bytes')
    return number(limit) if limit is not None else None


def default_reference_path(firmware_id, root=ROOT):
    """The checked-in stock reference beside the firmware's record, or else the one recorded in this
    checkout: the stored values are the stock firmware's, so a checkout without them records its own."""
    committed = firmware_dir(firmware_id, root=root) / REFERENCE_FILENAME
    return committed if committed.is_file() else Path(root) / '.tools/stock-settings' / firmware_id / REFERENCE_FILENAME


def prepare_reference(firmware_id, root=ROOT):
    """Record the stock reference a firmware's walkthroughs are checked against, unless there is one
    or its target declares no watched ranges."""
    target_path = Path(root) / 'decomp/mods/targets' / f'{firmware_id}.json'
    if not target_path.is_file():
        return None
    names = {row['name'] for row in persistent_ranges(load_target(firmware_id, root=root))}
    if not names.issuperset(WALKTHROUGH_RANGE_NAMES):
        return None
    path = default_reference_path(firmware_id, root=root)
    if not path.is_file():
        record_stock(firmware_id, path)
    return path


def persistent_ranges(target):
    """Named [start, end) ranges of the target's `audit.persistent` block."""
    rows = []
    for name, row in ((target.get('audit') or {}).get('persistent') or {}).items():
        start = number(row['address'])
        rows.append(dict(name=name, start=start, end=start + number(row['size'])))
    return sorted(rows, key=lambda row: row['start'])


def walkthrough_ranges(
    firmware_id,
    *,
    target=None,
    board=None,
    facts=None,
    root=ROOT,
    names=WALKTHROUGH_RANGE_NAMES,
):
    """Derive watched settings ranges for `firmware_id` and validate against catalog DRAM limits and live cfgdata pointer."""
    target = load_target(firmware_id, root=root) if target is None else target
    by_name = {row['name']: row for row in persistent_ranges(target)}
    missing = [name for name in names if name not in by_name]
    if missing:
        raise ValueError(f"{firmware_id} target audit.persistent lacks required range(s): {', '.join(missing)}")
    selected = check_ranges([dict(by_name[name]) for name in names])
    limit = dram_address_limit(firmware_id)
    if limit is not None:
        for row in selected:
            if row['start'] < 0 or row['end'] > limit:
                raise ValueError(
                    f"{firmware_id} watched range {row['name']} ({row['start']:#x}..{row['end']:#x}) "
                    f"exceeds catalog dram_address_space limit {limit:#x}"
                )
    if board is not None and 'settings_store' in by_name:
        ptr = cfgdata_pointer_address(firmware_id, facts=facts, root=root)
        if ptr is not None:
            live_base, = struct.unpack('<I', bytes(board.read_memory(ptr, 4)))
            expected = by_name['settings_store']['start']
            if live_base and live_base != expected:
                raise ValueError(
                    f'{firmware_id} live cfgdata_location pointer at {ptr:#x} holds {live_base:#x}, '
                    f'expected {expected:#x}'
                )
    return selected


def mod_code_ranges(card_build):
    """Resolve mod executable/rodata code ranges from a `CardBuild` (card manifest or ELF fallback)."""
    card_manifest_path = Path(card_build.card) / 'manifest.json'
    if card_manifest_path.is_file():
        card_manifest = json.loads(card_manifest_path.read_text())
        if card_manifest.get('region_code'):
            return card_code_ranges(card_manifest)
    elf_path = Path(card_build.build) / 'mods.elf'
    regions = card_build.manifest.get('regions') or ()
    ranges = []
    if elf_path.is_file() and regions:
        elf_bytes = elf_path.read_bytes()
        for region in regions:
            low = number(region['address'])
            high = low + number(region['size'])
            ranges.extend(tuple(span) for span in xp4_mods.region_code_ranges(elf_bytes, low, high))
    if ranges:
        return sorted(set(ranges))
    if not card_build.manifest.get('mods') and not regions:
        return []
    raise ValueError(f'No mod code ranges found in {card_build.card} or {card_build.build}')


def parse_range(text):
    """`NAME=ADDRESS:SIZE` or `ADDRESS:SIZE` as a named [start, end) range."""
    name, _, span = text.rpartition('=')
    address, separator, size = span.partition(':')
    if not separator:
        raise ValueError(f'Range {text!r} is not ADDRESS:SIZE')
    start, size = number(address), number(size)
    if size <= 0:
        raise ValueError(f'Range {text!r} has no size')
    return dict(name=name or f'range-{start:#x}', start=start, end=start + size)


def check_ranges(ranges):
    ordered = sorted(ranges, key=lambda row: row['start'])
    names = [row['name'] for row in ordered]
    if len(set(names)) != len(names):
        raise ValueError('Watched range names repeat')
    for left, right in zip(ordered, ordered[1:]):
        if right['start'] < left['end']:
            raise ValueError(f"Watched ranges {left['name']} and {right['name']} overlap")
    return ordered


def card_code_ranges(manifest):
    """The mod code ranges a card manifest records (`region_code`)."""
    if 'region_code' not in manifest:
        raise ValueError(f"Card manifest {manifest.get('schema')!r} records no region_code; give --code")
    return [(number(start), number(end)) for start, end in manifest['region_code']]


def record_address(record):
    return record.get('physical', record.get('address'))


def record_bytes(record):
    """(address, byte value) for each stored byte; the value is None when the observer recorded none."""
    address = record_address(record)
    if record.get('value') is None:
        return [(address + index, None) for index in range(record['size'])]
    data = record['value'].to_bytes(record['size'], record.get('byte_order', 'little'))
    return [(address + index, value) for index, value in enumerate(data)]


def add_count(counts, name, count):
    counts[name] = counts.get(name, 0) + count


class SettingsWatch:
    def __init__(self, ranges, code_ranges, reference=None, limit=RECORD_LIMIT):
        self.ranges = check_ranges(ranges)
        self.code = sorted((number(start), number(end)) for start, end in code_ranges)
        self.reference = reference
        self.limit = limit
        self.values = {row['name']: {} for row in self.ranges}
        self.mod_stores, self.unexpected, self.violations = [], {}, []
        self.counted = {source: {} for source in COUNTED_SOURCES}
        self.unrecorded = {}
        self.cpu_stores = self.windows = self.raw_records = 0
        self.active = False

    def begin(self, native):
        native.memory_watch_begin([(row['start'], row['end']) for row in self.ranges], limit=self.limit)
        self.active = True

    def drain(self, native, *, rearm=True):
        """Judge the observer's records so far, then restart it below its record limit."""
        if not self.active:
            return
        self.accept_state(native.memory_watch_state())
        native.memory_watch_end()
        self.active = False
        if rearm:
            self.begin(native)

    def accept_state(self, state):
        if isinstance(state, list):
            state = dict(records=state)
        if state.get('violation'):
            self.violations.append(state['violation'])
        records = state.get('records', [])
        self.raw_records += len(records)
        for record in records:
            self.accept(record)
        self.windows += 1

    def range_of(self, address):
        return next((row for row in self.ranges if row['start'] <= address < row['end']), None)

    def range_bytes(self, start, size):
        """Bytes of [start, start + size) inside each watched range."""
        end = start + size
        return {row['name']: min(end, row['end']) - max(start, row['start'])
                for row in self.ranges if row['start'] < end and start < row['end']}

    def accept(self, record):
        source = record.get('source', '')
        if source in self.counted:
            for name, count in self.range_bytes(record_address(record), record['size']).items():
                add_count(self.counted[source], name, count)
            return
        if source != 'cpu-write':
            return
        self.cpu_stores += 1
        pc = record.get('pc')
        stored = [(address, value, self.range_of(address)) for address, value in record_bytes(record)]
        stored = [(address, value, row) for address, value, row in stored if row is not None]
        if not stored:
            return
        if pc is not None and any(start <= pc < end for start, end in self.code):
            self.mod_stores.append(dict(pc=pc, sp=record.get('sp'), core=record.get('core'),
                                        address=stored[0][0], size=record['size'], value=record.get('value'),
                                        before=record.get('before'), range=stored[0][2]['name']))
        for address, value, row in stored:
            if value is None:
                add_count(self.unrecorded, row['name'], 1)
                continue
            offset = address - row['start']
            self.values[row['name']].setdefault(offset, set()).add(value)
            if self.reference is not None:
                allowed = self.reference.get(row['name'], {}).get(offset, ())
                if value not in allowed:
                    key = (row['name'], offset, value)
                    entry = self.unexpected.setdefault(key, dict(range=row['name'], offset=offset,
                                                                 address=address, value=value,
                                                                 pc=pc, count=0))
                    entry['count'] += 1

    def reference_values(self):
        """This run's sorted allowed byte values per watched range and offset."""
        if self.violations:
            raise ValueError('Incomplete observation cannot be a stock reference: '
                             + '; '.join(map(str, self.violations)))
        if self.unrecorded:
            raise ValueError(f'Stock run has CPU stores whose values the observer did not record: {self.unrecorded}')
        return {row['name']: {offset: sorted(values) for offset, values in sorted(self.values[row['name']].items())}
                for row in self.ranges}

    def result(self):
        if self.mod_stores or self.unexpected:
            value = 'fail'
            reason = ('mod code stored into watched settings ranges' if self.mod_stores else
                      'settings values the stock reference never stores')
        elif self.violations:
            value, reason = 'unchecked', 'incomplete store observation'
        elif self.unrecorded:
            value, reason = 'unchecked', 'CPU stores whose values the observer did not record'
        elif self.counted['model-bus-write']:
            value, reason = 'unchecked', 'device-model stores into watched settings ranges, without values'
        elif self.reference is None:
            value, reason = 'unchecked', 'no stock reference for the stored values'
        else:
            value, reason = 'pass', 'no mod-code store and every stored value occurs in the stock reference'
        return dict(id='settings-store-watch', result=value, reason=reason,
                    evidence=dict(cpu_stores=self.cpu_stores, raw_records=self.raw_records,
                                  windows=self.windows, violations=self.violations,
                                  host_store_bytes=self.counted['host-write'],
                                  model_bus_store_bytes=self.counted['model-bus-write'],
                                  unrecorded_value_bytes=self.unrecorded,
                                  ranges=[dict(row) for row in self.ranges],
                                  code_ranges=[list(span) for span in self.code],
                                  mod_stores=self.mod_stores, unexpected=list(self.unexpected.values()),
                                  scope='CPU stores judged by PC and value; host and model-bus stores counted'))


def format_failure(report, *, limit=5):
    """Concise human-readable summary of a failing `SettingsWatch.result()` report."""
    evidence = report.get('evidence') or {}
    parts = [f"Settings store watch failed: {report.get('reason', 'unknown reason')}"]
    mod_stores = evidence.get('mod_stores') or ()
    if mod_stores:
        sample = ', '.join(
            f"{row['range']}@{row['address']:#x} size={row['size']} pc={row['pc']:#x}"
            for row in mod_stores[:limit]
        )
        parts.append(f'mod_stores={len(mod_stores)} ({sample})')
    unexpected = evidence.get('unexpected') or ()
    if unexpected:
        sample = ', '.join(
            f"{row['range']}+{row['offset']:#x} ({row['address']:#x})={row['value']:#x} "
            f"pc={hex(row['pc']) if row.get('pc') is not None else 'none'}"
            for row in unexpected[:limit]
        )
        parts.append(f'unexpected={len(unexpected)} ({sample})')
    return '; '.join(parts)


def reference_data_path(json_path):
    """Default companion `.generated.swr` binary path beside a reference JSON file."""
    path = Path(json_path)
    return path.with_name(f'{path.stem}{REFERENCE_DATA_SUFFIX}')


def _encode_range_entries(range_size, raw_offsets):
    normalized = {}
    for offset_key, raw_values in raw_offsets.items():
        offset = number(offset_key)
        if not 0 <= offset < range_size:
            raise ValueError(f'Reference offset {offset:#x} outside range size {range_size:#x}')
        ordered = sorted({int(value) for value in raw_values})
        if not ordered:
            continue
        if ordered[0] < 0 or ordered[-1] > 255:
            raise ValueError(f'Reference byte values at {offset:#x} out of range 0..255')
        normalized[offset] = ordered

    offsets = sorted(normalized)
    chunks = []
    index = 0
    while index < len(offsets):
        offset = offsets[index]
        vals = normalized[offset]
        if len(vals) == 1:
            run = bytearray(vals)
            next_index = index + 1
            while (next_index < len(offsets)
                   and offsets[next_index] == offset + len(run)
                   and len(normalized[offsets[next_index]]) == 1):
                run.append(normalized[offsets[next_index]][0])
                next_index += 1
            if len(run) >= 2:
                chunks.append(struct.pack('<BII', 0, offset, len(run)) + bytes(run))
                index = next_index
                continue
        chunks.append(struct.pack('<BIB', 1, offset, len(vals) - 1) + bytes(vals))
        index += 1
    return chunks


def encode_reference_binary(ranges, values):
    """Encode `{range_name: {offset: iterable_of_bytes}}` into canonical `xswr-v1` binary bytes."""
    ordered_ranges = check_ranges(ranges)
    known = {row['name'] for row in ordered_ranges}
    extra = sorted(set(values) - known)
    if extra:
        raise ValueError(f"Reference contains unknown range(s): {', '.join(extra)}")

    out = bytearray(struct.pack('<4sHH', REFERENCE_BINARY_MAGIC, REFERENCE_BINARY_VERSION, len(ordered_ranges)))
    for row in ordered_ranges:
        name_bytes = row['name'].encode('utf-8')
        entries = _encode_range_entries(row['end'] - row['start'], values.get(row['name']) or {})
        out += struct.pack('<HI', len(name_bytes), len(entries))
        out += name_bytes
        for chunk in entries:
            out += chunk
    return bytes(out)


def decode_reference_binary(payload, ranges):
    """Decode `xswr-v1` binary bytes into `{range_name: {offset: set_of_bytes}}`."""
    ordered_ranges = check_ranges(ranges)
    header_fmt = '<4sHH'
    header_size = struct.calcsize(header_fmt)
    if len(payload) < header_size:
        raise ValueError('Settings watch binary reference is truncated')
    magic, version, range_count = struct.unpack_from(header_fmt, payload, 0)
    if magic != REFERENCE_BINARY_MAGIC:
        raise ValueError(f'Invalid settings watch binary magic: {magic!r}')
    if version != REFERENCE_BINARY_VERSION:
        raise ValueError(f'Unsupported settings watch binary version: {version}')
    if range_count != len(ordered_ranges):
        raise ValueError(f'Binary reference declares {range_count} ranges, expected {len(ordered_ranges)}')

    pos = header_size
    result = {}
    for row in ordered_ranges:
        if pos + 6 > len(payload):
            raise ValueError('Truncated range header in settings watch binary')
        name_len, entry_count = struct.unpack_from('<HI', payload, pos)
        pos += 6
        if pos + name_len > len(payload):
            raise ValueError('Truncated range name in settings watch binary')
        name = payload[pos:pos + name_len].decode('utf-8')
        pos += name_len
        if name != row['name']:
            raise ValueError(f"Binary reference range mismatch: got {name!r}, expected {row['name']!r}")

        range_size = row['end'] - row['start']
        table = {}
        prev_end = 0
        for _ in range(entry_count):
            if pos >= len(payload):
                raise ValueError(f'Truncated entry in range {name}')
            tag = payload[pos]
            pos += 1
            if tag == 0:
                if pos + 8 > len(payload):
                    raise ValueError(f'Truncated run header in range {name}')
                start_offset, length = struct.unpack_from('<II', payload, pos)
                pos += 8
                if length < 1 or pos + length > len(payload):
                    raise ValueError(f'Invalid run length {length} in range {name}')
                if start_offset < prev_end or start_offset + length > range_size:
                    raise ValueError(f'Out-of-order or out-of-bounds run in range {name}')
                for idx, byte_val in enumerate(payload[pos:pos + length]):
                    table[start_offset + idx] = {byte_val}
                pos += length
                prev_end = start_offset + length
            elif tag == 1:
                if pos + 5 > len(payload):
                    raise ValueError(f'Truncated value-set header in range {name}')
                offset, count_minus_1 = struct.unpack_from('<IB', payload, pos)
                pos += 5
                count = count_minus_1 + 1
                if pos + count > len(payload):
                    raise ValueError(f'Truncated value-set bytes in range {name}')
                if offset < prev_end or offset >= range_size:
                    raise ValueError(f'Out-of-order or out-of-bounds offset in range {name}')
                chunk = payload[pos:pos + count]
                if any(left >= right for left, right in zip(chunk, chunk[1:])):
                    raise ValueError(f'Non-ascending byte values at {name}+{offset:#x}')
                table[offset] = set(chunk)
                pos += count
                prev_end = offset + 1
            else:
                raise ValueError(f'Unknown binary entry tag {tag} in range {name}')
        result[name] = table

    if pos != len(payload):
        raise ValueError(f'Unexpected {len(payload) - pos} trailing bytes in settings watch binary')
    return result


def write_reference(json_path, ranges, values, *, data_path=None, sections=None):
    """Write small pretty-printed reference JSON plus companion `.generated.swr` binary file."""
    json_path = Path(json_path)
    ordered_ranges = check_ranges(ranges)
    binary_path = reference_data_path(json_path) if data_path is None else Path(data_path)
    rel_data = binary_path.resolve().relative_to(json_path.parent.resolve()).as_posix()

    payload = encode_reference_binary(ordered_ranges, values)
    digest = hashlib.sha256(payload).hexdigest()
    binary_path.parent.mkdir(parents=True, exist_ok=True)
    binary_path.write_bytes(payload)

    range_rows = []
    for row in ordered_ranges:
        raw_offsets = values.get(row['name']) or {}
        nonempty = [vals for vals in raw_offsets.values() if vals]
        range_rows.append(dict(
            name=row['name'],
            address=hex(row['start']),
            size=hex(row['end'] - row['start']),
            offsets=len(nonempty),
            values=sum(len(set(vals)) for vals in nonempty),
        ))
    document = dict(
        schema=REFERENCE_SCHEMA,
        ranges=range_rows,
        data=dict(
            path=rel_data,
            format=REFERENCE_BINARY_FORMAT,
            bytes=len(payload),
            sha256=digest,
        ),
    )
    if sections is not None:
        document['sections'] = list(dict.fromkeys(sections))
    json_path.parent.mkdir(parents=True, exist_ok=True)
    json_path.write_text(json.dumps(document, indent=2) + '\n')
    return document, binary_path


def reference_sections(path):
    """Names of the stock UI sections a reference was recorded from."""
    return list(json.loads(Path(path).read_text()).get('sections', []))


def merge_reference_values(ranges, value_maps):
    """Union multiple `{range_name: {offset: values}}` maps for identical `ranges`."""
    ordered_ranges = check_ranges(ranges)
    value_maps = list(value_maps)
    if not value_maps:
        raise ValueError('Need at least one reference map to merge')
    known = {row['name'] for row in ordered_ranges}
    merged = {row['name']: {} for row in ordered_ranges}
    for mapping in value_maps:
        extra = set(mapping) - known
        if extra:
            raise ValueError(f"Cannot merge unknown range(s): {', '.join(sorted(extra))}")
        for name, rows in mapping.items():
            target = merged[name]
            for offset_key, vals in rows.items():
                target.setdefault(number(offset_key), set()).update(vals)
    return {
        name: {offset: sorted(vals) for offset, vals in sorted(rows.items()) if vals}
        for name, rows in merged.items()
    }


def load_reference(path, ranges):
    json_path = Path(path)
    document = json.loads(json_path.read_text())
    if document.get('schema') != REFERENCE_SCHEMA:
        raise ValueError(f'{json_path} is not a {REFERENCE_SCHEMA} document')
    recorded = {row['name']: (number(row['address']), number(row['size'])) for row in document['ranges']}
    watched = {row['name']: (row['start'], row['end'] - row['start']) for row in ranges}
    if recorded != watched:
        raise ValueError(f'{json_path} was recorded for other ranges')

    data_info = document.get('data')
    if not isinstance(data_info, dict):
        raise ValueError(f'{json_path} is missing data descriptor')
    if data_info.get('format') != REFERENCE_BINARY_FORMAT:
        raise ValueError(f"{json_path} has unsupported binary format {data_info.get('format')!r}")
    rel_text = data_info.get('path')
    if not isinstance(rel_text, str) or not rel_text or Path(rel_text).is_absolute():
        raise ValueError(f'{json_path} has invalid binary reference path {rel_text!r}')
    parent_dir = json_path.parent.resolve()
    binary_path = (parent_dir / rel_text).resolve()
    try:
        binary_path.relative_to(parent_dir)
    except ValueError as error:
        raise ValueError(f'{json_path} binary path {rel_text!r} escapes reference directory') from error
    if not binary_path.is_file():
        raise FileNotFoundError(f'Missing settings watch binary reference {binary_path} referenced by {json_path}')

    payload = binary_path.read_bytes()
    expected_bytes = data_info.get('bytes')
    if expected_bytes is not None and len(payload) != expected_bytes:
        raise ValueError(f'{binary_path} byte size {len(payload)} does not match expected {expected_bytes}')
    actual_sha256 = hashlib.sha256(payload).hexdigest()
    expected_sha256 = data_info.get('sha256')
    if not expected_sha256 or actual_sha256 != expected_sha256:
        raise ValueError(
            f'{binary_path} SHA-256 mismatch: got {actual_sha256}, expected {expected_sha256}'
        )

    decoded = decode_reference_binary(payload, ranges)
    for row in document['ranges']:
        name = row['name']
        if 'offsets' in row and row['offsets'] != len(decoded[name]):
            raise ValueError(f'{binary_path} {name} offset count mismatch')
        if 'values' in row and row['values'] != sum(len(vals) for vals in decoded[name].values()):
            raise ValueError(f'{binary_path} {name} value count mismatch')
    return decoded


def watched_ranges(args):
    base = (walkthrough_ranges(args.firmware)
            if getattr(args, 'walkthrough_ranges', False)
            else persistent_ranges(load_target(args.firmware)))
    return [*base, *map(parse_range, args.range)]


def read_states(paths):
    for path in paths:
        yield json.loads(Path(path).read_text())


# Stock's own SET UP > BUTTON/DIAL SETTING > FUNCTION (Fn) SETTING screen, by firmware: the SET UP tab's place in
# the tab column, the rows that open BUTTON/DIAL SETTING and then FUNCTION (Fn) SETTING, and the cursor row key
# the list opens on (its first button).
STOCK_FN_SETTING = {'xt3-511': dict(tab=5, path=(3, 2), first_key=1)}


def stock_fn_setting(camera, declared, bank):
    """On stock's own FUNCTION (Fn) SETTING screen, choose the next function on every button row.

    With stock's menu open the cursor is in its tab column (`stock_bkt_select`).

    For each row the cursor stops on: MENU/OK opens the row's function list, DOWN and MENU/OK choose the function
    after the held one. The stores land in the settings watch as values stock's own screen writes for that
    button. Returns, per row, the cursor row key, `ui_info_fn_index` with the row's list open and the bytes of
    `bank` (a watched range) that differ after the choice, as (offset, before, after)."""
    fn_index = camera.stock_address('ui_info_fn_index')

    def key(control):
        # The press settles until the screen is quiet; every effect is checked by the caller.
        camera.press(control, until=False)

    def cursor(row, description):
        for _ in range(16):
            if camera.cursor_row() == row:
                return
            key('down')
        raise RuntimeError(f'Stock cursor never reached {description}: {camera.state()}')

    if not camera.menu_open():
        key('menu_ok')
        if not camera.menu_open():
            raise RuntimeError(f'MENU/OK did not open the stock menu: {camera.state()}')
        key('left')
    cursor(declared['tab'], 'the SET UP tab')
    key('right')
    for row in declared['path']:
        cursor(row, f'row {row} on the way to FUNCTION (Fn) SETTING')
        key('menu_ok')
    if camera.cursor_row() != declared['first_key']:
        raise RuntimeError(f'FUNCTION (Fn) SETTING did not open on its first button: {camera.state()}')
    rows = []
    for _ in range(32):
        row = camera.cursor_row()
        before = camera.read(bank['start'], bank['end'] - bank['start'])
        key('menu_ok')
        index = camera.read(fn_index, 1)[0]
        key('down')
        key('menu_ok')
        after = camera.read(bank['start'], bank['end'] - bank['start'])
        stored = [(offset, before[offset], after[offset]) for offset in range(len(before))
                  if before[offset] != after[offset]]
        if camera.cursor_row() != row or not stored:
            raise RuntimeError(f'Stock row {row} did not store a function: {camera.state()}')
        rows.append(dict(key=row, fn_index=index, stored=stored))
        print(f'Stock Fn row key {row}: ui_info_fn_index {index}, stored '
              + ', '.join(f'+{offset:#x} {old}->{new}' for offset, old, new in stored), flush=True)
        key('down')
        if camera.cursor_row() == declared['first_key']:
            return rows
    raise RuntimeError(f'FUNCTION (Fn) SETTING never wrapped to its first button: {camera.state()}')


# Stock's own SET UP > BUTTON/DIAL SETTING > EDIT/SAVE QUICK MENU screen, by firmware: the SET UP tab's place in the
# tab column, the rows that open BUTTON/DIAL SETTING and then EDIT/SAVE QUICK MENU, and per tile, from the first one
# rightward, the list steps taken on it. Every tile ends holding the function it began with.
STOCK_QUICK_EDIT = {'xt3-511': dict(tab=5, path=(3, 1), tiles=(('down', 'down', 'up', 'up'), ('down', 'up')))}


def stock_quick_edit(camera, declared, bank):
    """On stock's own EDIT/SAVE QUICK MENU screen, give the declared tiles their neighbor functions in stock's
    list and their own ones back.

    On a tile MENU/OK opens stock's function list on the function the tile holds; one declared step (DOWN or UP)
    and MENU/OK choose a neighbor. The stores land in the settings watch as values stock's own screen writes for
    that tile. Returns, per choice, the tile (the grid's cursor), the list row chosen (the list's cursor) and the
    bytes of `bank` (a watched range) that differ after the choice, as (offset, before, after).

    With stock's menu open the cursor is in another list of the same group (FUNCTION (Fn) SETTING, where
    `stock_fn_setting` ends) and BACK returns to the group; the menu is not closed on the way. A record that closed
    and opened it between the two screens also recorded stock saving its settings store (14,927 offsets of
    `settings_store`, stock run 2026-12-22), a store of no screen this recorder exercises."""
    def key(control):
        # The press settles until the screen is quiet; every effect is checked by the caller.
        camera.press(control, until=False)

    def seek(row, description):
        for _ in range(32):
            at = camera.cursor_row()
            if at == row:
                return
            key('down' if at < row else 'up')
        raise RuntimeError(f'Stock cursor never reached {description}: {camera.state()}')

    def choose(step):
        tile = camera.cursor_row()
        before = camera.read(bank['start'], bank['end'] - bank['start'])
        key('menu_ok')
        held = camera.cursor_row()
        key(step)
        row = camera.cursor_row()
        key('menu_ok')
        after = camera.read(bank['start'], bank['end'] - bank['start'])
        stored = [(offset, before[offset], after[offset]) for offset in range(len(before))
                  if before[offset] != after[offset]]
        if row == held or camera.cursor_row() != tile or not stored:
            raise RuntimeError(f'Stock tile {tile} did not store the function of row {row}: {camera.state()}')
        print(f'Stock Q tile {tile}: list row {held} -> {row}, stored '
              + ', '.join(f'+{offset:#x} {old}->{new}' for offset, old, new in stored), flush=True)
        return dict(tile=tile, row=row, stored=stored)

    if camera.menu_open():
        key('back')
        path = declared['path'][-1:]
    else:
        key('menu_ok')
        if not camera.menu_open():
            raise RuntimeError(f'MENU/OK did not open the stock menu: {camera.state()}')
        key('left')
        seek(declared['tab'], 'the SET UP tab')
        key('right')
        path = declared['path']
    for row in path:
        seek(row, f'row {row} on the way to EDIT/SAVE QUICK MENU')
        key('menu_ok')
    if camera.cursor_row() != 0:
        raise RuntimeError(f'EDIT/SAVE QUICK MENU did not open on its first tile: {camera.state()}')
    choices = []
    for tile, steps in enumerate(declared['tiles']):
        if tile:
            key('right')
        if camera.cursor_row() != tile:
            raise RuntimeError(f'RIGHT did not reach tile {tile}: {camera.state()}')
        choices += [choose(step) for step in steps]
    return choices


# Stock's own SHOOTING SETTING > DRIVE SETTING > BKT SETTING > BKT SELECT list, by firmware: the tab's place in the
# tab column, the row keys that open the list, and the key of FILM SIMULATION BKT in it. A mod's bracket choice is
# stored as that row (decomp/mods/custom-settings-bkt).
STOCK_BKT_SELECT = {'xt3-511': dict(tab=2, path=(0, 0, 0), choice=2)}


def stock_bkt_select(camera, declared, bank):
    """In stock's own BKT SELECT list, choose the declared bracket. Returns the bytes of `bank` that differ after
    the choice, as (offset, before, after).

    Runs before the SET UP screens and leaves the menu open with the cursor in the tab column: a move from the SET
    UP tab to another one leaves stock's set-up mode, and stock then saves its settings store."""
    def key(control):
        # The press settles until the screen is quiet; every effect is checked by the caller.
        camera.press(control, until=False)

    def seek(row, description):
        for _ in range(16):
            at = camera.cursor_row()
            if at == row:
                return
            key('down' if at < row else 'up')
        raise RuntimeError(f'Stock cursor never reached {description}: {camera.state()}')

    key('menu_ok')
    if not camera.menu_open():
        raise RuntimeError(f'MENU/OK did not open the stock menu: {camera.state()}')
    key('left')
    seek(declared['tab'], 'the SHOOTING SETTING tab')
    key('right')
    for row in declared['path']:
        seek(row, f'row {row} on the way to BKT SELECT')
        key('menu_ok')
    before = camera.read(bank['start'], bank['end'] - bank['start'])
    seek(declared['choice'], 'FILM SIMULATION BKT')
    key('menu_ok')
    after = camera.read(bank['start'], bank['end'] - bank['start'])
    stored = [(offset, before[offset], after[offset]) for offset in range(len(before))
              if before[offset] != after[offset]]
    if not camera.menu_open() or not stored:
        raise RuntimeError(f'Stock BKT SELECT did not store a bracket: {camera.state()}')
    print('Stock BKT SELECT stored ' + ', '.join(f'+{offset:#x} {old}->{new}' for offset, old, new in stored),
          flush=True)
    for _ in declared['path']:
        key('left')
    if not camera.menu_open() or camera.cursor_row() != declared['tab']:
        raise RuntimeError(f'LEFT did not return to the tab column: {camera.state()}')
    return stored


def _record_session(firmware_id, session, run_dir):
    """Record one session of `record_stock` on its own stock boot: (watched ranges, values, summary)."""
    from emulator.viewer.camera_catalog import CameraCatalog
    from tools.walkthroughs.stock.inventory import StockInventory

    print(f'Booting stock {firmware_id} for {session}...', flush=True)
    catalog = CameraCatalog.load(firmware_id)
    camera = catalog.implementation('camera')(StockInventory(firmware_id), Path(run_dir) / 'camera', catalog=catalog,
                                              settings_watch_mode='record')
    summary = dict(session=session)
    try:
        camera.start_recording(None)
        if session in STOCK_SESSIONS:
            summary.update(STOCK_SESSIONS[session](camera, firmware_id) or {})
        else:
            catalog.implementation('stock_settings')(camera, (session,))
        camera.stop_recording()
        watch = camera._last_settings_watch_obj
        summary.update(cpu_stores=watch.cpu_stores, raw_records=watch.raw_records, windows=watch.windows)
        return watch.ranges, watch.reference_values(), summary
    finally:
        camera.board.native.close()


def _stock_menus(camera, _firmware_id):
    """The film picker, then into and out of the MENU and the Q menu."""
    for label, steps in (
        ('film picker -> VELVIA', (('left', False), ('down', False), ('menu_ok', False))),
        ('stock MENU navigation', (('menu_ok', None), ('down', None), ('back', None))),
        ('stock Q menu navigation', (('quick', None), ('right', False), ('back', None))),
    ):
        print(f'Stock step: {label}', flush=True)
        for control, until in steps:
            camera.press(control, until=until)


def _stock_lists(camera, firmware_id):
    """The bracket, Fn and Q menu lists the firmware declares, in one open menu."""
    chosen = {}
    for name, label, declared, choose in (
        ('bkt_select', 'BKT SELECT, FILM SIMULATION BKT', STOCK_BKT_SELECT, stock_bkt_select),
        ('fn_setting', 'FUNCTION (Fn) SETTING, the next function on every button row', STOCK_FN_SETTING,
         stock_fn_setting),
        ('quick_edit', 'EDIT/SAVE QUICK MENU, neighbor functions on the first tiles', STOCK_QUICK_EDIT,
         stock_quick_edit),
    ):
        if firmware_id in declared:
            print(f'Stock step: {label}', flush=True)
            bank = next(row for row in camera._settings_watch.ranges if row['name'] == 'settings_bank0')
            chosen[name] = choose(camera, declared[firmware_id], bank)
    return chosen


# The sessions of `record_stock` beside the body's own sections.
STOCK_SESSIONS = dict(menus=_stock_menus, lists=_stock_lists)


def record_stock(firmware_id, out, *, work_dir=None, jobs=None):
    """Drive stock firmware's own settings screens under `SettingsWatch` and save what it stores as reference JSON.

    Every session starts from its own boot, `jobs` at a time: stock's menus open where they were left, and the
    sections count their steps from where a fresh boot opens them. The reference is the union of the sessions."""
    from concurrent.futures import ProcessPoolExecutor
    from importlib import import_module
    import multiprocessing

    from emulator.viewer.camera_catalog import CameraCatalog

    sections = import_module(CameraCatalog.load(firmware_id).implementation('stock_settings').__module__).SECTIONS
    sessions = (*STOCK_SESSIONS, *sections)
    jobs = jobs or min(len(sessions), max(1, (os.cpu_count() or 1) // 2))
    out = Path(out)
    with tempfile.TemporaryDirectory(prefix='xp4-settings-stock-', dir=work_dir) as run_dir, \
            ProcessPoolExecutor(jobs, mp_context=multiprocessing.get_context('spawn')) as pool:
        futures = [pool.submit(_record_session, firmware_id, session, Path(run_dir) / session)
                   for session in sessions]
        try:
            recorded = [future.result() for future in futures]
        except BaseException:
            pool.shutdown(wait=False, cancel_futures=True)
            raise
    ranges = recorded[0][0]
    document, binary_path = write_reference(
        out, ranges, merge_reference_values(ranges, [values for _, values, _ in recorded]), sections=sessions)
    summary = dict(out=str(out), data=str(binary_path), sha256=document['data']['sha256'],
                   bytes=document['data']['bytes'],
                   offsets={row['name']: row['offsets'] for row in document['ranges']},
                   sessions=[session for _, _, session in recorded])
    print(json.dumps(summary, indent=2), flush=True)
    return summary


def verify_walkthroughs(firmware_id, card, build, *, reference=None, only=None, out=None,
                        jobs=1, walkthroughs=()):
    """Run modded walkthroughs through `tools.walkthroughs.parallel` with `SettingsWatch` active."""
    from argparse import Namespace
    from emulator.viewer.camera_catalog import CameraCatalog
    from tools.walkthroughs import parallel

    catalog = CameraCatalog.load(firmware_id)
    files = [Path(p) for p in walkthroughs]
    if not files:
        seen = []
        for value in (catalog.data.get('guides') or {}).values():
            # A component selects one path or several; {"none": REASON} selects no guide.
            for path in [value] if isinstance(value, str) else value if isinstance(value, (list, tuple)) else ():
                candidate = ROOT / path
                if candidate.exists() and candidate not in seen:
                    seen.append(candidate)
        files = seen
    if not files:
        raise ValueError(f'No walkthrough files found for {firmware_id}')

    def _run(out_dir):
        args = Namespace(
            target=firmware_id,
            card=Path(card),
            build=Path(build),
            out=Path(out_dir),
            jobs=jobs,
            share_boot=False,
            only=list(only) if only else None,
            walkthroughs=files,
            settings_reference=Path(reference) if reference else None,
        )
        return 0 if parallel.run(args) else 1

    if out is not None:
        return _run(Path(out))
    with tempfile.TemporaryDirectory(prefix='xp4-settings-verify-') as tmp_dir:
        return _run(Path(tmp_dir) / 'out')


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    commands = parser.add_subparsers(dest='command', required=True)
    for name in ('reference', 'check'):
        command = commands.add_parser(name)
        command.add_argument('--firmware', required=True)
        command.add_argument('--records', nargs='+', required=True, help='saved memory_watch_state JSON files')
        command.add_argument('--range', action='append', default=[], help='extra NAME=ADDRESS:SIZE range')
        command.add_argument('--walkthrough-ranges', action='store_true',
                             help='watch only walkthrough ranges (settings_bank0, settings_store)')
    commands.choices['reference'].add_argument('--out', required=True)
    check = commands.choices['check']
    check.add_argument('--reference')
    check.add_argument('--card', help='card manifest.json with region_code')
    check.add_argument('--code', action='append', default=[], help='mod code range ADDRESS:SIZE')

    rec = commands.add_parser('record-stock', help='record live stock reference via strict XT3Camera')
    rec.add_argument('--firmware', required=True)
    rec.add_argument('--out', required=True, type=Path)
    rec.add_argument('--work-dir', type=Path)
    rec.add_argument('--jobs', type=int, help='stock boots at a time (default: half the processors)')

    prepare = commands.add_parser('prepare', help='record the stock reference if the walkthroughs need one')
    prepare.add_argument('--firmware', required=True)

    ver = commands.add_parser('verify', help='run modded walkthroughs under SettingsWatch')
    ver.add_argument('--firmware', required=True)
    ver.add_argument('--card', required=True, type=Path)
    ver.add_argument('--build', required=True, type=Path)
    ver.add_argument('--reference', type=Path)
    ver.add_argument('--only', nargs='+')
    ver.add_argument('--out', type=Path)
    ver.add_argument('--jobs', type=int, default=1)
    ver.add_argument('walkthroughs', nargs='*', type=Path)

    args = parser.parse_args(argv)
    if args.command == 'record-stock':
        record_stock(args.firmware, args.out, work_dir=args.work_dir, jobs=args.jobs)
        return 0
    if args.command == 'prepare':
        prepare_reference(args.firmware)
        return 0
    if args.command == 'verify':
        return verify_walkthroughs(
            args.firmware, args.card, args.build,
            reference=args.reference, only=args.only, out=args.out,
            jobs=args.jobs, walkthroughs=args.walkthroughs,
        )
    ranges = watched_ranges(args)
    if args.command == 'reference':
        watch = SettingsWatch(ranges, ())
        for state in read_states(args.records):
            watch.accept_state(state)
        write_reference(args.out, watch.ranges, watch.reference_values())
        return 0
    code = [(row['start'], row['end']) for row in map(parse_range, args.code)]
    if args.card:
        code += card_code_ranges(json.loads(Path(args.card).read_text()))
    if not code:
        parser.error('check needs the mod code ranges: --card or --code')
    reference = load_reference(args.reference, check_ranges(ranges)) if args.reference else None
    watch = SettingsWatch(ranges, code, reference)
    for state in read_states(args.records):
        watch.accept_state(state)
    report = watch.result()
    print(json.dumps(report, indent=1))
    return 1 if report['result'] == 'fail' else 0


if __name__ == '__main__':
    sys.exit(main())
