#!/usr/bin/env python3
"""Firmware registry adapter for FujiMod's whole-corpus function-family index.

    corpus.py build [--firmware ID]     # add or replace firmware; keeps every other one
    corpus.py report                    # pairing and name-transfer comparisons
    corpus.py report --donor x100vi-131 # sibling coverage by donor/source
    corpus.py find NAME [--firmware ID]
    corpus.py crossarch                 # graded cross-ISA proposals and held-out metrics

Populated indexes and all generated output stay in ignored .tools/corpus/.
Names are sourced from curated symbols/ledgers, not earlier generated pair seeds.
"""
import argparse
from collections import Counter, defaultdict
import csv
import hashlib
import json
import math
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
try:
    import fcntl
except ModuleNotFoundError:
    from tools import queue_lock as fcntl
from tools import firmware_registry as registry

INDEX = ROOT / '.tools/corpus/families.sqlite'
csv.field_size_limit(16 * 1024 * 1024)


def rows(path):
    if path.is_file():
        with path.open() as f:
            yield from csv.DictReader(f, delimiter='\t')


def meaningful(name):
    return bool(re.fullmatch(r'[A-Za-z_]\w*', name)) and not name.startswith(('FUN_', 'LAB_', 'thunk_FUN_', 'DAT_', 'switchD_'))


def research_function_lists(entry):
    """Headerless start/end/name lists beside the registry's research notes."""
    directories = { (ROOT / note).parent for note in entry.get('notes', [])
                    if (ROOT / note).parent.is_relative_to(ROOT / 'research') }
    return sorted({p for directory in directories for p in directory.glob('*-functions.tsv')})


def research_function_labels(entry):
    """Validated entry addresses and names from the body's research lists."""
    for path in research_function_lists(entry):
        for number, line in enumerate(path.read_text().splitlines(), 1):
            words = line.split('#', 1)[0].split()
            if not words:
                continue
            if len(words) != 3:
                raise ValueError(f'{path}:{number}: expected start/end/name')
            lo, hi = (int(v, 16) for v in words[:2])
            if hi <= lo or not meaningful(words[2]):
                raise ValueError(f'{path}:{number}: invalid function name/range')
            yield lo, words[2], path


def source_annotations(entry, unit):
    labels = defaultdict(set)
    def add(address, name, path, origin):
        if meaningful(name):
            relative = path.relative_to(ROOT) if path.is_relative_to(ROOT) else path
            labels[address].add((name, f'{origin}:{relative.as_posix()}'))
    if entry['id'] == 'x70-110':
        paths = sorted((ROOT/'decomp/app/symbols').glob('*.txt'))
        paths += sorted((ROOT/'decomp/kernel').glob('*.symbols.txt'))
    else:
        base = registry.path(entry, 'ledger')
        symbol_root = base/'symbols'
        overlays = set(registry.overlay_unit_names(entry))
        paths = (sorted((symbol_root/'app').glob('*.txt')) if unit == 'main' or unit in overlays
                 else [symbol_root/f'{unit}.txt'])
        for row in rows(base/'symbols.tsv'):
            if row['kind'] in ('function', 'label') and row.get('unit', 'main') == unit:
                origin = 'crossarch' if row.get('source', '').startswith('tools/corpus_crossarch.py') else 'ledger'
                add(int(row['address'], 16), row['name'], base/'symbols.tsv', origin)
    for path in paths:
        if not path.is_file():
            continue
        for line in path.read_text().splitlines():
            words = line.split('#', 1)[0].split()
            if len(words) >= 2:
                add(int(words[0], 16), words[1], path, 'symbols')
    if unit == 'main':
        for address, name, path in research_function_labels(entry):
            add(address, name, path, 'research')
    return {address: [dict(kind='name-source', text=name, source=source)
                      for name, source in sorted(values)] for address, values in labels.items()}


def registered_units(firmwares=None):
    for fid, entry in sorted(registry.entries().items()):
        if not entry.get('paths', {}).get('corpus'):
            continue
        if firmwares is not None and fid not in firmwares:
            continue
        for unit in registry.unit_names(entry):
            path = registry.unit_path(entry, 'corpus', unit)/'functions.tsv'
            report = path.parent/'export.json'
            complete = not report.is_file() or json.loads(report.read_text()).get('status') == 'complete'
            if path.is_file() and complete:
                yield entry, unit, path


def curated_extents(entry, unit, images, existing=()):
    """Missing catalog boundaries backed by a complete mapped-byte hash."""
    existing = set(existing)
    ledger = registry.path(entry, 'ledger')/'symbols.tsv'
    for row in rows(ledger):
        if row['kind'] != 'function' or row.get('unit', 'main') != unit or not meaningful(row['name']):
            continue
        address = int(row['address'], 16)
        if address in existing or not row.get('end') or not row.get('sha256'):
            continue
        end = int(row['end'], 16)
        raw = next((data[address-base:end-base] for base,data in images
                    if base <= address < end <= base+len(data)), None)
        if raw is None:
            continue
        if hashlib.sha256(raw).hexdigest() != row['sha256']:
            raise ValueError(f"{ledger}: {row['name']}: curated boundary bytes/hash mismatch")
        yield dict(address=address,end=end,name=row['name'],sha256=row['sha256'],ledger=ledger)
        existing.add(address)


def load_unit(entry, unit, table):
    images = registry.regions(entry, unit)
    independent = entry['unpack'].get('independent_streams')
    if (unit != 'main' and not independent
            and unit not in {s['name'] for s in entry['unpack'].get('raw_units', [])}):
        images += registry.regions(entry)
    images = sorted(images)
    if any(a+len(data)>b for (a,data),(b,_) in zip(images, images[1:])):
        raise registry.RegistryError(f"{entry['id']}:{unit}: overlapping mapped regions")
    labels = source_annotations(entry, unit)
    strings = {int(r['address'], 16): r['text'] for r in rows(table.parent/'strings.tsv') if 4 <= len(r['text']) <= 512}
    refs = defaultdict(list)
    for r in rows(table.parent/'xrefs.tsv'):
        if 'CALL' in r['type'] or 'JUMP' in r['type'] or not r['from_function']:
            continue
        try:
            source = int(r['from_function'], 16)
            target = int(r['to'], 16)
        except ValueError:
            continue
        refs[source].append(dict(site=int(r['from'], 16), target=target,
                                 kind=r['type'], text=strings.get(target)))
    functions = []
    skipped = 0
    for r in rows(table):
        ranges = [(int(lo,16),int(hi,16)+1) for lo,hi in (s.split('-') for s in r['body_ranges'].split(',') if '-' in s)]
        if not ranges or not all(any(base <= lo and hi <= base+len(data) for base,data in images) for lo,hi in ranges):
            skipped += 1
            continue
        address = int(r['entry'], 16)
        functions.append(dict(address=address, ranges=ranges, names=sorted({a['text'] for a in labels.get(address, [])}),
                              annotations=labels.get(address, []), references=refs.get(address, [])))
    if skipped:
        print(f"{entry['id']}:{unit}: excluded {skipped} boundaries outside registry bytes", file=sys.stderr)
    # Curated extents can identify entries Ghidra omitted. A new boundary needs
    # its complete byte hash; a label alone never creates executable geometry.
    existing = {f['address'] for f in functions}
    for row in curated_extents(entry, unit, images, existing):
        address, end, ledger = row['address'], row['end'], row['ledger']
        annotations = labels.get(address, []) + [dict(
            kind='boundary-source', text=row['sha256'],
            source=str(ledger.relative_to(ROOT) if ledger.is_relative_to(ROOT) else ledger))]
        functions.append(dict(address=address, ranges=[(address,end)],
                              names=sorted({a['text'] for a in labels.get(address, [])}),
                              annotations=annotations, references=refs.get(address, [])))
    # Former clones.py pairing policy, explicit input to the generic engine.
    windows = [(0x40000,0x10000000),(0x40040000,0x50000000)] if entry['cpu']['arch']=='arm32' else []
    if entry['cpu']['arch'] != 'arm32':
        windows = [(a,a+len(data)) for a,data in images]
    return dict(firmware=entry['id'], unit=unit, architecture=entry['cpu']['arch'],
                address_ranges=windows,
                address_aliases=[(base+offset,base+offset+len(data),base)
                                 for offset in registry.aliases(entry) if offset
                                 for base,data in images], functions=functions), images


PROVENANCE_SCHEMA = 1
_INPUT_HASH_CACHE = {}


def _path_text(path):
    path = Path(path)
    return str(path.relative_to(ROOT)) if path.is_relative_to(ROOT) else str(path)


def _file_record(path):
    """Hash a text/config input and retain its identity for diagnostics."""
    path = Path(path)
    if not path.is_file():
        return dict(path=_path_text(path), missing=True)
    stat = path.stat()
    identity = (stat.st_dev, stat.st_ino, stat.st_size, stat.st_mtime_ns, stat.st_ctime_ns)
    cached = _INPUT_HASH_CACHE.get(path)
    if cached is not None and cached[0] == identity:
        digest = cached[1]
    else:
        digest = registry.file_sha256(path)
        _INPUT_HASH_CACHE[path] = identity, digest
    return dict(path=_path_text(path), size=stat.st_size,
                sha256=digest)


def _mapped_record(entry, unit):
    """Record the verified map description and the region identities it names.

    The map's declared region hashes are checked when a unit is loaded. During
    freshness checks, file stat identity lets us notice changed bytes without
    hashing every mapped image a second time.
    """
    manifest_path = registry.unit_path(entry, 'mapped', unit) / 'manifest.json'
    manifest = registry.mapped_manifest(entry, unit=unit)
    sections = []
    for section in manifest['sections']:
        path = ROOT / section['file']
        stat = path.stat() if path.is_file() else None
        sections.append(dict(
            file=section['file'], address=section['address'],
            size=section.get('size'), sha256=section['sha256'],
            executable=section.get('executable', True),
            stat=([stat.st_size, stat.st_mtime_ns, stat.st_ctime_ns] if stat else None)))
    return dict(manifest=_file_record(manifest_path), sections=sections)


def _annotation_input_paths(entry, unit):
    paths = []
    if entry['id'] == 'x70-110':
        paths.extend(sorted((ROOT/'decomp/app/symbols').glob('*.txt')))
        paths.extend(sorted((ROOT/'decomp/kernel').glob('*.symbols.txt')))
    else:
        base = registry.path(entry, 'ledger')
        paths.append(base/'symbols.tsv')
        symbol_root = base/'symbols'
        overlays = set(registry.overlay_unit_names(entry))
        paths.extend(sorted((symbol_root/'app').glob('*.txt')) if unit == 'main' or unit in overlays
                      else [symbol_root/f'{unit}.txt'])
    if unit == 'main':
        paths.extend(research_function_lists(entry))
    # load_unit also checks the ledger for curated function extents, including X70.
    paths.append(registry.path(entry, 'ledger')/'symbols.tsv')
    return sorted(set(paths), key=lambda path: _path_text(path))


def unit_input_fingerprint(entry, unit, table):
    """Fingerprint every source that can affect one normalized corpus unit."""
    mapped_units = [unit]
    raw_units = {s['name'] for s in entry.get('unpack', {}).get('raw_units', [])}
    independent = entry.get('unpack', {}).get('independent_streams')
    if unit != 'main' and not independent and unit not in raw_units:
        mapped_units.append('main')
    mapped = {name: _mapped_record(entry, name) for name in sorted(set(mapped_units))}
    corpus_files = [table, table.parent/'export.json', table.parent/'xrefs.tsv',
                    table.parent/'strings.tsv', table.parent/'indexes.complete']
    entry_path = Path(entry['_dir'])/'firmware.json' if entry.get('_dir') else None
    from tools import corpus_fffw
    import fujimod._native as native_extension
    fujimod_root = ROOT/'fujimod'
    native_sources = [fujimod_root/'Cargo.toml', fujimod_root/'Cargo.lock',
                      fujimod_root/'crates/corpus/Cargo.toml',
                      fujimod_root/'bindings/python/python/fujimod/corpus.py',
                      fujimod_root/'bindings/python/python/fujimod/_corpus_types.py',
                      fujimod_root/'bindings/python/module/Cargo.toml',
                      fujimod_root/'bindings/python/module/build.rs',
                      fujimod_root/'bindings/python/catalog/Cargo.toml',
                      fujimod_root/'bindings/python/catalog/src/lib.rs',
                      fujimod_root/'bindings/python/catalog/src/corpus.rs',
                      Path(native_extension.__file__)]
    native_sources.extend(sorted((fujimod_root/'crates/corpus/src').rglob('*.rs')))
    native_sources.extend(sorted((fujimod_root/'bindings/python/module/src').rglob('*.rs')))
    fffw_headers = sorted(corpus_fffw.PORTS.glob('*/*/*.h'))
    fffw_revision = subprocess.check_output(
        ['git', '-C', str(corpus_fffw.PORTS.parents[1]), 'rev-parse', 'HEAD'],
        text=True).strip()
    code_files = [Path(__file__), Path(__file__).with_name('firmware_registry.py'),
                  Path(__file__).with_name('corpus_fffw.py'), ROOT/'uv.lock']
    annotation_paths = _annotation_input_paths(entry, unit)
    inputs = {
        'firmware': entry['id'], 'unit': unit,
        'entry': _file_record(entry_path) if entry_path else None,
        'mapped': mapped,
        'corpus': [_file_record(path) for path in corpus_files],
        'annotations': [_file_record(path) for path in annotation_paths],
        'indexer': [_file_record(path) for path in code_files + native_sources],
        'fffw': dict(revision=fffw_revision,
                     headers=[_file_record(path) for path in fffw_headers]),
    }
    encoded = json.dumps(inputs, sort_keys=True, separators=(',', ':')).encode()
    return hashlib.sha256(encoded).hexdigest()


def _load_stable_unit(entry, unit, table, *, before=None):
    before = before or unit_input_fingerprint(entry, unit, table)
    metadata, images = load_unit(entry, unit, table)
    after = unit_input_fingerprint(entry, unit, table)
    if before != after:
        raise RuntimeError(f"{entry['id']}:{unit}: corpus inputs changed while being normalized")
    return metadata, images, after


def provenance_path(output):
    output = Path(output)
    return output.with_suffix(output.suffix + '.provenance.json')


def _index_identity(output):
    # This generation token detects replacement or in-place mutation without
    # re-reading the large SQLite index on every ensure_index call.
    stat = Path(output).stat()
    return dict(device=stat.st_dev, inode=stat.st_ino, size=stat.st_size,
                mtime_ns=stat.st_mtime_ns, ctime_ns=stat.st_ctime_ns)


def _read_provenance(output):
    """Return trusted unit provenance only when it names this exact index file."""
    path = provenance_path(output)
    try:
        record = json.loads(path.read_text())
        if (not isinstance(record, dict)
                or record.get('schema') != PROVENANCE_SCHEMA
                or record.get('index_identity') != _index_identity(output)
                or not isinstance(record.get('units'), dict)):
            return None
        return record['units']
    except (OSError, ValueError, TypeError):
        return None


def _write_provenance(output, units):
    output = Path(output)
    record = dict(schema=PROVENANCE_SCHEMA, index_identity=_index_identity(output),
                  units=units)
    path = provenance_path(output)
    with tempfile.NamedTemporaryFile(mode='w', encoding='utf-8', dir=output.parent,
                                     prefix=path.name+'.', delete=False) as f:
        temporary = Path(f.name)
        json.dump(record, f, sort_keys=True, separators=(',', ':'))
        f.write('\n')
        f.flush()
    try:
        temporary.replace(path)
    finally:
        temporary.unlink(missing_ok=True)


def save_atomically(index, output):
    """Readers see a complete generation, even during a rebuild."""
    with tempfile.NamedTemporaryFile(dir=output.parent, prefix=output.name+'.', delete=False) as f:
        temporary = Path(f.name)
    try:
        index.save(temporary)
        if sys.platform == 'win32':
            import gc
            import time
            gc.collect()
            for attempt in range(30):
                try:
                    temporary.replace(output)
                    break
                except PermissionError:
                    gc.collect()
                    time.sleep(min(1.0, 0.1 * (attempt + 1)))
            else:
                temporary.replace(output)
        else:
            temporary.replace(output)
    finally:
        temporary.unlink(missing_ok=True)


def _release_index(index):
    del index
    if sys.platform == 'win32':
        import gc
        gc.collect()


def _acquire_writer_lock(lock, output):
    """One writer per index at a time; a second writer waits for the first."""
    try:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except BlockingIOError:
        print(f'waiting for another build of {output}', file=sys.stderr, flush=True)
        if os.name == 'nt':
            while True:
                time.sleep(0.1)
                try:
                    fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
                    break
                except BlockingIOError:
                    pass
        else:
            fcntl.flock(lock, fcntl.LOCK_EX)


def indexed_units(index, provenance):
    """Units of each firmware in a published index, from provenance when trusted."""
    if index is None:
        return {}
    result = {}
    for firmware in index.stats()['firmwares']:
        recorded = (provenance or {}).get(firmware)
        if isinstance(recorded, dict) and recorded:
            result[firmware] = set(recorded)
        else:
            result[firmware] = {view['key']['unit'] for view in index.find(firmware=firmware)}
    return result


def held_back(indexed, present):
    """Firmware whose indexed units are not all complete exports right now.

    An export in progress, an interrupted one or a removed directory leaves a
    firmware with fewer complete units than its published generation. Indexing
    it again would drop those units, so its published units stay until every
    one of them is a complete export again.
    """
    held = {firmware for firmware, units in indexed.items()
            if firmware in present and not set(units) <= set(present[firmware])}
    for firmware in sorted(held):
        missing = ', '.join(sorted(set(indexed[firmware]) - set(present[firmware])))
        print(f'keeping published {firmware}: no complete export of {missing}',
              file=sys.stderr, flush=True)
    return held


def build(firmwares=None, output=INDEX):
    """Add or replace the requested firmware in the published index.

    Only the requested firmware (every registered one by default) is indexed
    again. Other published firmware keep their units, and so does a firmware
    whose indexed units are not all complete exports now. A requested firmware
    without a complete export of every indexed unit is an error that leaves the
    published index unchanged, and nothing is published when no unit is ready.
    """
    if not output:
        return build_index(firmwares, None)
    output = Path(output)
    output.parent.mkdir(parents=True, exist_ok=True)
    with open(output.with_suffix('.build.lock'), 'a') as lock:
        _acquire_writer_lock(lock, output)
        return publish_units(firmwares, output)


def publish_units(firmwares, output):
    """Publish one generation that replaces only the firmware rebuilt here."""
    from fujimod.corpus import Index
    requested = None if firmwares is None else set(firmwares)
    units = list(registered_units(requested))
    present = defaultdict(set)
    for entry, unit, _table in units:
        present[entry['id']].add(unit)
    generation = _index_identity(output) if output.is_file() else None
    published = Index.open(output) if generation else None
    saved = _read_provenance(output) if generation else None
    indexed = indexed_units(published, saved)
    held = held_back(indexed, present)
    if requested is not None:
        unavailable = sorted((requested - set(present)) | (held & requested))
        if unavailable:
            raise RuntimeError('no complete corpus export of every indexed unit of '
                               + ', '.join(unavailable) + '; the published index is unchanged')
    rebuild = set(present) - held
    if not rebuild:
        if published is None:
            raise RuntimeError('no complete corpus exports are registered; '
                               'refusing to publish an empty index')
        print('no firmware to index again; the published index is unchanged',
              file=sys.stderr, flush=True)
        return published

    def unchanged_generation():
        current = _index_identity(output) if output.is_file() else None
        if current != generation:
            raise RuntimeError(f'{output} was replaced during this build; build again')

    keep = set(indexed) - rebuild
    if not keep:
        if published is not None:
            _release_index(published)
        return build_index(rebuild, output, validate_before_publish=unchanged_generation)
    combined = published.subset(keep)
    _release_index(published)
    provenance = {firmware: dict(saved[firmware]) for firmware in keep
                  if saved and isinstance(saved.get(firmware), dict)}
    selected = [(entry, unit, table) for entry, unit, table in units if entry['id'] in rebuild]
    fresh = Index()
    for entry, unit, table in selected:
        print(f"normalizing {entry['id']}:{unit}", file=sys.stderr, flush=True)
        metadata, images, fingerprint = _load_stable_unit(entry, unit, table)
        fresh.add_unit(metadata, images)
        provenance.setdefault(entry['id'], {})[unit] = fingerprint
    combined.merge(fresh)
    expected = tuple(sorted((entry['id'], unit, _path_text(table)) for entry, unit, table in selected))
    expected_fingerprints = {firmware: dict(units) for firmware, units in provenance.items()
                             if firmware in rebuild}

    def verify():
        latest = list(registered_units(rebuild))
        if tuple(sorted((entry['id'], unit, _path_text(table))
                        for entry, unit, table in latest)) != expected:
            raise RuntimeError('registered corpus inventory changed before index publication')
        current = defaultdict(dict)
        for entry, unit, table in latest:
            current[entry['id']][unit] = unit_input_fingerprint(entry, unit, table)
        if dict(current) != expected_fingerprints:
            raise RuntimeError('corpus inputs changed before index publication')
        unchanged_generation()

    return finish_index(combined, output, provenance, save_features=False, families_built=True,
                        validate_before_publish=verify)


def build_index(firmwares, output, *, validate_before_publish=None):
    from fujimod.corpus import Index
    index = Index()
    provenance = defaultdict(dict)
    units = list(registered_units(firmwares))
    for entry, unit, table in units:
        print(f"normalizing {entry['id']}:{unit}", file=sys.stderr, flush=True)
        if output:
            metadata, images, fingerprint = _load_stable_unit(entry, unit, table)
            provenance[entry['id']][unit] = fingerprint
        else:
            metadata, images = load_unit(entry, unit, table)
        index.add_unit(metadata, images)
    publication_validator = validate_before_publish
    if output:
        def verify_build_inputs():
            latest_units = list(registered_units(firmwares))
            expected_inventory = tuple(sorted(
                (entry['id'], unit, _path_text(table)) for entry, unit, table in units))
            latest_inventory = tuple(sorted(
                (entry['id'], unit, _path_text(table)) for entry, unit, table in latest_units))
            if latest_inventory != expected_inventory:
                raise RuntimeError('registered corpus inventory changed before index publication')
            current = defaultdict(dict)
            for entry, unit, table in latest_units:
                current[entry['id']][unit] = unit_input_fingerprint(entry, unit, table)
            if dict(current) != dict(provenance):
                raise RuntimeError('corpus inputs changed before index publication')
            if validate_before_publish:
                validate_before_publish()

        publication_validator = verify_build_inputs
    return finish_index(index, output, provenance,
                        validate_before_publish=publication_validator)


def finish_index(index, output, provenance, *, save_features=True, families_built=False,
                 validate_before_publish=None):
    """Publish a combined family generation from normalized feature inputs."""
    if output and save_features:
        # Feature cache lets matching evolve without decoding the images again.
        save_atomically(index, output.with_suffix('.features.sqlite'))
    if not families_built:
        print('building combined families', file=sys.stderr, flush=True)
        index.build()
    from tools import corpus_fffw
    header_names=corpus_fffw.add_donors(index)
    print('fffw donors: '+json.dumps({k:dict(functions=sum('function' in r for r in v),tables=sum('table' in r for r in v)) for k,v in header_names.items()},sort_keys=True),file=sys.stderr,flush=True)
    if output:
        if validate_before_publish:
            validate_before_publish()
        save_atomically(index, output)
        _write_provenance(output, provenance)
        if not save_features:
            output.with_suffix('.features.sqlite').unlink(missing_ok=True)
    return index


def ensure_index(output=INDEX, *, firmwares=None):
    """Refresh changed requested firmware units while retaining other firmware.

    Provenance is trusted only when its file identity matches the exact
    published generation. Unknown provenance marks every requested firmware
    stale; unaffected firmware remain available and refresh when requested.
    """
    from fujimod.corpus import Index
    output = Path(output)
    output.parent.mkdir(parents=True, exist_ok=True)
    selected = None if firmwares is None else set(firmwares)

    def inventory():
        if selected is None:
            latest = list(registered_units())
            entries = registry.entries()
            requested_now = ({fid for fid, entry in entries.items()
                              if entry.get('paths', {}).get('corpus')}
                             | {entry['id'] for entry, _unit, _table in latest})
        else:
            latest = list(registered_units(selected))
            requested_now = selected
        return requested_now, latest

    requested, registered = inventory()

    def selected_units():
        return [(entry, unit, table) for entry, unit, table in registered
                if entry['id'] in requested]

    def inventory_key(units):
        return tuple(sorted((entry['id'], unit, _path_text(table))
                            for entry, unit, table in units))

    def snapshot(units):
        current = defaultdict(dict)
        for entry, unit, table in units:
            current[entry['id']][unit] = unit_input_fingerprint(entry, unit, table)
        return current

    def validator(expected_requested, expected_units, expected_fingerprints):
        def verify():
            latest_requested, latest_registered = inventory()
            latest_units = [(entry, unit, table) for entry, unit, table in latest_registered
                            if entry['id'] in latest_requested]
            if (latest_requested != expected_requested
                    or inventory_key(latest_units) != inventory_key(expected_units)):
                raise RuntimeError('registered corpus inventory changed before index publication')
            if dict(snapshot(latest_units)) != dict(expected_fingerprints):
                raise RuntimeError('corpus inputs changed before index publication')
        return verify

    def assess(published, units):
        current = snapshot(units)
        saved = _read_provenance(output)
        if saved is None:
            stale = set(requested) - held_back(indexed_units(published, None), current)
            return stale, current, {}, False
        indexed = set(published.stats()['firmwares'])
        stale = set()
        for firmware in requested:
            previous = saved.get(firmware, {})
            now = current.get(firmware, {})
            if not isinstance(previous, dict) or previous != now:
                stale.add(firmware)
            elif firmware in indexed and firmware not in saved:
                stale.add(firmware)
        if stale:
            stale -= held_back({firmware: units for firmware, units
                                in indexed_units(published, saved).items()
                                if firmware in stale}, current)
        return stale, current, saved, True

    def refresh(published, stale, current, saved, trusted, units):
        if not stale:
            return published
        indexed = set(published.stats()['firmwares'])
        known = set(saved) if trusted else set()
        keep = (indexed | known) - stale
        combined = published.subset(keep) if keep else Index()
        del published
        if sys.platform == 'win32':
            import gc
            gc.collect()
        refreshed = Index()
        refreshed_units = 0
        new_provenance = {firmware: dict(units) for firmware, units in saved.items()
                          if trusted and firmware not in stale}
        for entry, unit, table in units:
            if entry['id'] not in stale:
                continue
            print(f"normalizing {entry['id']}:{unit}", file=sys.stderr, flush=True)
            metadata, images, fingerprint = _load_stable_unit(
                entry, unit, table, before=current[entry['id']][unit])
            refreshed.add_unit(metadata, images)
            refreshed_units += 1
            new_provenance.setdefault(entry['id'], {})[unit] = fingerprint
        if refreshed_units:
            combined.merge(refreshed)
        elif not keep:
            combined.build()
        return finish_index(combined, output, new_provenance,
                            save_features=False, families_built=True,
                            validate_before_publish=validator(requested, units, current))

    # Publication is atomic. A complete generation can still be opened while a
    # writer prepares a replacement; stale or interrupted provenance is never
    # accepted as fresh.
    if output.is_file():
        generation_before = _index_identity(output)
        published = Index.open(output)
        units = selected_units()
        stale, current, saved, _trusted = assess(published, units)
        generation_after = _index_identity(output)
        if not stale and generation_before == generation_after:
            return published
        del published
        if sys.platform == 'win32':
            import gc
            gc.collect()
    with open(output.with_suffix('.build.lock'), 'a') as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        requested, registered = inventory()
        if not output.is_file():
            units = selected_units()
            current = snapshot(units)
            return build_index(requested, output,
                               validate_before_publish=validator(requested, units, current))
        published = Index.open(output)
        units = selected_units()
        stale, current, saved, trusted = assess(published, units)
        result = refresh(published, stale, current, saved, trusted, units)
        del published
        if sys.platform == 'win32':
            import gc
            gc.collect()
        return result


def open_index(path=INDEX):
    from fujimod.corpus import Index
    if not Path(path).is_file():
        raise FileNotFoundError(f'{path}: run tools/corpus.py build')
    return Index.open(path)


def pair_rows(firmware, reference='x70-110', *, index=None):
    """Project families for legacy mod-map fields; no pair-table input or output."""
    index = index or open_index()
    source = {(v['key']['firmware'],v['key']['unit'],v['key']['address']):v for v in index.find(firmware=reference)}
    out = []
    for p in index.pairs(reference, firmware):
        a,b = p['reference'],p['other']
        view = source[(a['firmware'],a['unit'],a['address'])]
        out.append(dict(x70_entry=f"{a['address']:08x}", x70_name=next(iter(view['names']),f"FUN_{a['address']:08x}"),
                        other_entry=f"{b['address']:08x}", grade=p['grade'], similarity=p['similarity'],
                        reference_unit=a['unit'], other_unit=b['unit']))
    return out


def seed_names(firmware, unit, *, index=None):
    index = index or open_index()
    result = {}
    for f in index.find(firmware=firmware, unit=unit):
        names = index.names(f['id'], normalized_only=True)
        if names:
            # Prefer a curated local name, otherwise stable lexical choice; retain all aliases in the index.
            result[f['key']['address']] = next(iter(f['names']), sorted(names)[0])
    return result


def wilson_interval(passed, total):
    if not total:
        return None
    z = 1.959963984540054
    p = passed / total
    scale = 1 + z*z/total
    center = (p + z*z/(2*total)) / scale
    radius = z * math.sqrt(p*(1-p)/total + z*z/(4*total*total)) / scale
    return [max(0,center-radius), min(1,center+radius)]


def audit_links(index, count=50, seed=20261018, samples=None):
    """Corroboration proxy, not labeled precision and never a naming gate."""
    samples = samples or index.sample_links(count, seed)
    features = {}
    for group in samples.values():
        for link in group['links']:
            for f in (link['left'], link['right']):
                features[f['id']] = index.features(f['id'])
    wanted_strings = {s for f in features.values() for s in f['strings']}
    frequencies = index.string_frequencies(wanted_strings)
    signature_counts = {}
    for fw in {f['key']['firmware'] for f in features.values()}:
        signature_counts[fw] = Counter(f['signature'] for f in index.find(firmware=fw))

    def anchors(function):
        fw = function['key']['firmware']
        return {f['signature']: f['key'] for _,f in index.calls(function['id'])
                if f is not None and f['instructions'] >= 4
                and signature_counts[fw][f['signature']] == 1}

    result = {'seed': seed, 'sample_size': count, 'groups': {}}
    for grade, group in samples.items():
        checks = []
        for link in group['links']:
            a,b = link['left'],link['right']
            af,bf = features[a['id']],features[b['id']]
            shared = sorted(s for s in set(af['strings']) & set(bf['strings'])
                            if len(s) >= 8 and sum(c.isalpha() for c in s) >= 4
                            and frequencies[s].get(a['key']['firmware']) == 1
                            and frequencies[s].get(b['key']['firmware']) == 1)
            aa,ba = anchors(a),anchors(b)
            common = set(aa) & set(ba) if af['architecture'] == bf['architecture'] else set()
            anchor_pairs = [dict(left=aa[s],right=ba[s],signature=s) for s in sorted(common)]
            aw = {w['sha256']:w for w in index.data_witnesses(a['id'])}
            bw = {w['sha256']:w for w in index.data_witnesses(b['id'])}
            tables = [dict(left=aw[s],right=bw[s]) for s in sorted(set(aw)&set(bw))]
            raw_a,raw_b = index.body_sha256(a['id']),index.body_sha256(b['id'])
            exact = raw_a is not None and raw_a == raw_b
            # A cross-ISA/string feature seed must be checked with a held-out table.
            # Changed-code call-site candidates need outgoing uniquely seeded callees
            # or a table; an incoming caller's own vote is never its confirmation.
            if grade == 'cross-isa':
                supported = bool(tables)
            elif grade in ('call-site', 'weak'):
                supported = len(anchor_pairs) >= 2 or bool(tables)
            else:
                supported = (exact and a['instructions']>=4 and signature_counts[a['key']['firmware']][a['signature']]==1
                             and signature_counts[b['key']['firmware']][b['signature']]==1) or bool(shared) or bool(anchor_pairs) or bool(tables)
            checks.append(dict(left=a, right=b, grade=link['pair']['grade'],
                               supported=supported, exact_body_bytes=exact,
                               shared_rare_strings=shared, independent_callee_pairs=anchor_pairs,
                               constant_tables=tables, similarity=link['pair']['similarity']))
        passed = sum(c['supported'] for c in checks)
        total = len(checks)
        result['groups'][grade] = dict(population=group['population'], sampled=total,
            corroborated=passed, unresolved=total-passed,
            conservative_precision_estimate=passed/total if total else None,
            wilson_95=wilson_interval(passed,total), checks=checks)
    return result


def audit_summary(result):
    return {grade: {k:v for k,v in group.items() if k != 'checks'}
            for grade,group in result['groups'].items()}


def donor_report(index, donor, targets=None):
    """Count named functions once, retaining the best grade within each origin."""
    entries = registry.entries()
    if targets is None:
        processor = entries[donor]['generation']['processor']
        targets = sorted(fw for fw in index.stats()['firmwares'] if fw != donor
                         and entries[fw]['generation']['processor'] == processor)
    source_views = [f for f in index.find(firmware=donor) if f['names']]
    source_origins = defaultdict(set)
    for view in source_views:
        for donors in index.names(view['id'], [donor]).values():
            for origin in donors:
                if origin['unit'] == view['key']['unit'] and origin['address'] == view['key']['address']:
                    for source in origin['sources']:
                        source_origins[source.split(':',1)[0]].add(view['id'])
    result = dict(donor=donor, source_named_functions=len(source_views),
                  source_functions_by_origin={k:len(v) for k,v in sorted(source_origins.items())},
                  source_fffw_tables=sum(s['source'].startswith('fffw:') for s in index.symbols(firmware=donor)),
                  targets={})
    grades = ('identical', 'same-code', 'call-site', 'weak')
    for target in targets:
        counts = {origin:Counter() for origin in ('from_donor','from_fffw_headers_only')}
        views = index.find(firmware=target)
        for view in views:
            found = {origin:set() for origin in counts}
            for name_donors in index.names(view['id']).values():
                for origin in name_donors:
                    if origin['firmware'] == donor:
                        found['from_donor'].add(origin['grade'])
                    if any(s.startswith('fffw:') for s in origin['sources']):
                        found['from_fffw_headers_only'].add(origin['grade'])
            for origin, matches in found.items():
                if matches:
                    counts[origin][min(matches, key=grades.index)] += 1
        result['targets'][target] = dict(functions=len(views), **{
            origin:dict(named_functions=sum(values.values()), by_grade=dict(values))
            for origin, values in counts.items()})
    return result


def report(index, targets=None, *, audit=False, sample_count=50, seed=20261018):
    result = {'indexed': index.stats(), 'xe2s-111_vs_x70-110': dict(Counter(p['grade'] for p in index.pairs('x70-110','xe2s-111')))}
    result['fffw_donors'] = {fw: dict(
        functions=sum(any(n.startswith('fffw_') for n in f['names']) for f in index.find(firmware=fw)),
        tables=sum(s['source'].startswith('fffw:') for s in index.symbols(firmware=fw)))
        for fw in ('xh1-215', 'xt3-511', 'x100vi-131') if fw in result['indexed']['firmwares']}
    for target in targets or ('xt1-552','xm1-150','xa1-150','xa2-130','xt10-131',
                              'x100s-121','x100t-111','x20-103','x30-103','xq1-121','xq2-101',
                              'xh1-215','xt3-511','x100vi-131'):
        if target not in result['indexed']['firmwares']:
            result[target] = dict(status='no complete corpus indexed')
            continue
        baseline = index.subset(['x70-110', target])
        all_donors = sorted(set(index.stats()['firmwares'])-{target})
        all_count = sum(bool(index.names(f['id'], all_donors)) for f in index.find(firmware=target))
        x70_count = sum(bool(baseline.names(f['id'], ['x70-110'])) for f in baseline.find(firmware=target))
        result[target] = dict(named_from_all_other_firmwares=all_count, named_from_x70_alone=x70_count,
                              gain=all_count-x70_count, functions=len(index.find(firmware=target)))
    if audit:
        result['link_audit'] = audit_links(index, sample_count, seed)
        result['link_audit']['interpretation'] = ('Conservative corroboration estimate; unresolved links are not labeled errors. '
                                                'Audit results never block names in analysis or locators.')
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--index', type=Path, default=INDEX)
    commands = parser.add_subparsers(dest='command', required=True)
    builder = commands.add_parser('build')
    builder.add_argument('--firmware', action='append')
    reporter = commands.add_parser('report')
    reporter.add_argument('--firmware', action='append')
    reporter.add_argument('--donor', help='report names from this firmware and independently from fffw headers')
    reporter.add_argument('--audit', action='store_true', help='include deterministic per-grade corroboration samples')
    reporter.add_argument('--sample-count', type=int, default=50)
    reporter.add_argument('--seed', type=int, default=20261018)
    finder = commands.add_parser('find')
    finder.add_argument('name')
    finder.add_argument('--firmware')
    crossarch = commands.add_parser('crossarch', help='graded name-blind cross-ISA proposals and held-out evaluation')
    crossarch.add_argument('--source', default='x70-110')
    crossarch.add_argument('--target', default='x100vi-131')
    crossarch.add_argument('--output', type=Path, default=ROOT/'.tools/corpus/crossarch')
    crossarch.add_argument('--write-ledger', action='store_true', help='append high-confidence donor aliases')
    crossarch.add_argument('--sibling-index', type=Path, help='project transfers through graded sibling families')
    propagation = commands.add_parser('crossarch-propagate', help='extend accepted cross-ISA pairs through call order')
    propagation.add_argument('--source', default='x70-110')
    propagation.add_argument('--target', default='x100vi-131')
    propagation.add_argument('--threshold', type=float, default=0.75, help='least shape similarity of an aligned pair')
    propagation.add_argument('--accept', type=float, default=0.75, help='least summed votes of an accepted pair')
    propagation.add_argument('--margin', type=float, default=0.3, help='least lead over every rival')
    propagation.add_argument('--evaluate-only', action='store_true')
    anchoring = commands.add_parser('crossarch-anchors',
                                    help='pair X70 routines by the string and constant literals of their decomp C')
    anchoring.add_argument('--target', required=True)
    anchoring.add_argument('--output', type=Path, default=ROOT/'.tools/corpus/crossarch')
    anchoring.add_argument('--heldout-revision', help='git revision of the target ledger scored as held-out names')
    args = parser.parse_args()
    if args.command == 'build':
        result = build(args.firmware, args.index).stats()
    elif args.command == 'report':
        index = open_index(args.index)
        if args.donor:
            result = donor_report(index, args.donor, args.firmware)
            if args.audit:
                result['link_audit'] = audit_links(index, args.sample_count, args.seed)
        else:
            result = report(index, args.firmware, audit=args.audit,
                            sample_count=args.sample_count, seed=args.seed)
        from tools import corpus_crossarch
        result['crossarch'] = corpus_crossarch.summaries(args.index)
    elif args.command == 'crossarch-propagate':
        from tools import corpus_crossarch
        result = corpus_crossarch.propagate_run(args.index, args.source, args.target, threshold=args.threshold,
                                                accept=args.accept, margin=args.margin,
                                                evaluate_only=args.evaluate_only)
    elif args.command == 'crossarch-anchors':
        from tools import corpus_crossarch_anchors
        result = corpus_crossarch_anchors.run(args.index, args.target, args.output,
                                              heldout_revision=args.heldout_revision)
    elif args.command == 'crossarch':
        from tools import corpus_crossarch
        result = corpus_crossarch.run(args.index, args.source, args.target, args.output,
                                     write_ledger=args.write_ledger, sibling_index=args.sibling_index)
    else:
        result = open_index(args.index).find(args.name, firmware=args.firmware)
        from tools import corpus_crossarch
        result += corpus_crossarch.find(args.index, args.name, args.firmware)
    print(json.dumps(result, indent=2))


if __name__ == '__main__':
    main()
