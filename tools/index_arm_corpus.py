#!/usr/bin/env python3
"""Build a replaceable SQLite lookup cache from the plain-text ARM corpus."""
import argparse
import csv
import hashlib
import json
from pathlib import Path
import sqlite3

ROOT = Path(__file__).resolve().parents[1]
SCHEMA_VERSION = 1


def rows(path):
    with path.open() as f:
        yield from csv.DictReader(f, delimiter='\t', quoting=csv.QUOTE_NONE)


def sql_address(value):
    """Store unsigned ARM64 addresses losslessly in SQLite signed integers.

    Valid high canonical addresses become negative two's-complement values;
    each canonical half retains its range order. Existing ARM32/low-address
    schema-1 caches stay compatible. Original hexadecimal text is preserved.
    """
    if value is None:
        return None
    if not 0 <= value < 1 << 64:
        raise ValueError(f'address outside 64-bit range: {value:#x}')
    return value if value < 1 << 63 else value - (1 << 64)


def number(value):
    try:
        result = int(value, 16)
    except ValueError:
        return None
    return sql_address(result)


def digest(path):
    with path.open('rb') as f:
        return hashlib.file_digest(f, 'sha256').hexdigest()


def build_index(corpus):
    report = json.loads((corpus / 'export.json').read_text())
    destination = corpus / 'index.sqlite'
    temporary = corpus / 'index.sqlite.tmp'
    temporary.unlink(missing_ok=True)
    db = sqlite3.connect(temporary)
    try:
        db.executescript('''
            PRAGMA journal_mode=OFF;
            PRAGMA synchronous=OFF;
            CREATE TABLE metadata (key TEXT PRIMARY KEY, value TEXT);
            CREATE TABLE functions (
                address INTEGER PRIMARY KEY, entry TEXT, end TEXT, name TEXT,
                body_bytes TEXT, body_ranges TEXT, segment TEXT, thunk TEXT,
                asm TEXT, c TEXT);
            CREATE TABLE body_ranges (entry INTEGER, lo INTEGER, hi INTEGER);
            CREATE TABLE refs (
                from_address INTEGER, to_address INTEGER, "from" TEXT,
                "to" TEXT, type TEXT, operand TEXT, from_function TEXT,
                to_function TEXT, to_symbol TEXT);
            CREATE TABLE calls (
                caller_address INTEGER, target_address INTEGER, caller TEXT,
                callsite TEXT, target TEXT, target_symbol TEXT, type TEXT);
        ''')
        metadata = {'schema_version': str(SCHEMA_VERSION),
                    'analysis_snapshot_sha256': report['analysis_snapshot_sha256'],
                    'firmware_sha256': report['firmware_sha256'],
                    'address_encoding': 'signed-u64'}
        inputs = ['functions.tsv', 'xrefs.tsv', 'calls.tsv']
        hashes = {name: digest(corpus / name) for name in inputs}
        metadata.update({'sha256:' + name: value for name, value in hashes.items()})
        db.executemany('INSERT INTO metadata VALUES (?,?)', metadata.items())
        fields = ['entry', 'end', 'name', 'body_bytes', 'body_ranges', 'segment',
                  'thunk', 'asm', 'c']
        db.executemany('INSERT INTO functions VALUES (?,?,?,?,?,?,?,?,?,?)',
                       ((number(f['entry']), *(f[k] for k in fields))
                        for f in rows(corpus / 'functions.tsv')))
        db.executemany('INSERT INTO body_ranges VALUES (?,?,?)',
                       ((number(f['entry']), number(lo), number(hi))
                        for f in rows(corpus / 'functions.tsv')
                        for lo, hi in (r.split('-') for r in f['body_ranges'].split(','))))
        db.executemany('INSERT INTO refs VALUES (?,?,?,?,?,?,?,?,?)',
                       ((number(r['from']), number(r['to']),
                         *(r[k] for k in ['from','to','type','operand',
                                         'from_function','to_function','to_symbol']))
                        for r in rows(corpus / 'xrefs.tsv')))
        db.executemany('INSERT INTO calls VALUES (?,?,?,?,?,?,?)',
                       ((number(r['caller']), number(r['target']),
                         *(r[k] for k in ['caller','callsite','target',
                                         'target_symbol','type']))
                        for r in rows(corpus / 'calls.tsv')))
        db.executescript('''
            CREATE INDEX function_names ON functions(name);
            CREATE INDEX range_start ON body_ranges(lo);
            CREATE INDEX range_entry ON body_ranges(entry);
            CREATE INDEX ref_targets ON refs(to_address);
            CREATE INDEX call_callers ON calls(caller_address);
            CREATE INDEX call_targets ON calls(target_address);
            ANALYZE;
        ''')
        result = {table: db.execute('SELECT count(*) FROM ' + table).fetchone()[0]
                  for table in ['functions', 'body_ranges', 'refs', 'calls']}
        integrity = db.execute('PRAGMA integrity_check').fetchone()[0]
        if integrity != 'ok':
            raise RuntimeError('SQLite integrity check: ' + integrity)
        db.commit()
    except BaseException:
        db.close()
        temporary.unlink(missing_ok=True)
        raise
    db.close()
    temporary.replace(destination)
    return {'schema_version': SCHEMA_VERSION, 'path': 'index.sqlite',
            'source_sha256': hashes, 'rows': result,
            'bytes': destination.stat().st_size, 'integrity_check': integrity}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--firmware', default='x70-110', help='registered firmware id')
    parser.add_argument('--corpus', type=Path, help='default: the registry corpus path')
    args = parser.parse_args()
    if args.corpus is None:
        from tools import firmware_registry
        args.corpus = firmware_registry.path(firmware_registry.load(args.firmware), 'corpus')
    print(json.dumps(build_index(args.corpus.resolve()), indent=2))


if __name__ == '__main__':
    main()
