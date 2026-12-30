#!/usr/bin/env python3
"""Read cached function C/ARM and reference indexes without decoding firmware.

For matching-build targets, `function` prints the decomp's C first (file, line, and whether
it matches stock bytes), and every command accepts decomp names and shows them
next to addresses. The decomp index is refreshed through the decomp build's
Ninja graph (decomp/tools/build_graph.py function_index) on each run."""
import re
import argparse
import csv
import json
from pathlib import Path
import sqlite3
import sys

if __package__:
    from . import firmware_registry
    from .index_arm_corpus import SCHEMA_VERSION, sql_address
else:
    from tools import firmware_registry
    from tools.index_arm_corpus import SCHEMA_VERSION, sql_address

ROOT = Path(__file__).resolve().parents[1]
DECOMP = ROOT / 'decomp'


def function_text(entry: int | str, kind: str, corpus=None) -> str | None:
    """Read a generated function file, returning None when it was not exported."""
    if kind not in ('c', 'asm', 'error.txt'):
        raise ValueError(f'Unknown function kind: {kind}')
    address = int(entry, 16) if isinstance(entry, str) else entry
    corpus = Path(corpus) if corpus is not None else firmware_registry.path(firmware_registry.load('x70-110'), 'corpus')
    try:
        return (corpus / 'functions' / f'{address:08x}.{kind}').read_text()
    except FileNotFoundError:
        return None


def grep(corpus, pattern, kind=None):
    """Print filename:line:text for matching lines in sorted filename order."""
    expression = re.compile(pattern)
    directory = Path(corpus).resolve() / 'functions'
    found = False
    for path in sorted(directory.iterdir()):
        member = path.name
        if kind and not member.endswith('.' + kind):
            continue
        entry, suffix = member.split('.', 1)
        for line, text in enumerate(function_text(entry, suffix, corpus).splitlines(), 1):
            if expression.search(text):
                print(f'{member}:{line}:{text}')
                found = True
    return found


def rows(path):
    with path.open() as f:
        yield from csv.DictReader(f,delimiter='\t',quoting=csv.QUOTE_NONE)


def number(value):
    # Addresses in the generated TSV indexes are hexadecimal without 0x.
    try:
        return int(value,16)
    except ValueError:
        return None


def open_index(corpus):
    path = corpus / 'index.sqlite'
    if not path.exists():
        return None
    db = sqlite3.connect(path.resolve().as_uri() + '?mode=ro', uri=True)
    db.row_factory = sqlite3.Row
    metadata = dict(db.execute('SELECT key,value FROM metadata'))
    report = json.loads((corpus / 'export.json').read_text())
    if (metadata.get('schema_version') != str(SCHEMA_VERSION)
            or metadata.get('analysis_snapshot_sha256') != report['analysis_snapshot_sha256']
            or metadata.get('firmware_sha256') != report['firmware_sha256']):
        db.close()
        raise ValueError('Lookup cache belongs to a different analysis; rebuild with tools/index_arm_corpus.py')
    return db


def resolve(corpus, query, db=None):
    wanted = number(query)
    if db is not None:
        if wanted is not None:
            exact = db.execute('SELECT * FROM functions WHERE address=?', (sql_address(wanted),)).fetchone()
            if exact:
                return exact
            match = db.execute('''SELECT f.* FROM functions f JOIN body_ranges b
                ON f.address=b.entry WHERE b.lo<=? AND b.hi>=? ORDER BY b.lo DESC LIMIT 1''',
                               (sql_address(wanted),sql_address(wanted))).fetchone()
            if match:
                return match
            raise ValueError('No indexed function contains ' + query)
        exact = db.execute('SELECT * FROM functions WHERE name=?', (query,)).fetchall()
        if len(exact) == 1:
            return exact[0]
        matches = db.execute('SELECT entry,name FROM functions WHERE instr(lower(name),lower(?))>0 LIMIT 30',
                             (query,)).fetchall()
        raise ValueError('Specify a unique name or address. Matches:\n' + '\n'.join(
            f['entry'] + '\t' + f['name'] for f in matches))
    functions = list(rows(corpus / 'functions.tsv'))
    if wanted is None:
        exact = [f for f in functions if f['name'] == query]
        if len(exact) == 1:
            return exact[0]
        matches = [f for f in functions if query.casefold() in f['name'].casefold()]
        raise ValueError('Specify a unique name or address. Matches:\n' + '\n'.join(
            f['entry'] + '\t' + f['name'] for f in matches[:30]))
    for f in functions:
        if number(f['entry']) == wanted:
            return f
    for f in functions:
        for bounds in f['body_ranges'].split(','):
            lo, hi = bounds.split('-')
            if number(lo) <= wanted <= number(hi):
                return f
    raise ValueError('No indexed function contains ' + query)


class Decomp:
    """Decomp definitions and names from the build's function index."""

    def __init__(self, path):
        self.db = sqlite3.connect(Path(path).resolve().as_uri() + '?mode=ro', uri=True)

    @classmethod
    def open(cls, firmware_id="x70-110", unit="app"):
        try:
            from decomp.tools import build
            from decomp.tools import build_graph
            build.configure_target(firmware_id)
            if unit not in build.UNITS:
                return None
            return cls(build_graph.function_index(unit))
        except (SystemExit, Exception) as error:  # lookups still work without the decomp
            print(f'// decomp index unavailable: {error}', file=sys.stderr)
            return None

    def address(self, name):
        row = (self.db.execute('SELECT address FROM definition WHERE name=? AND address IS NOT NULL', (name,)).fetchone()
               or self.db.execute('SELECT address FROM symbol WHERE name=?', (name,)).fetchone())
        return row[0] if row else None

    def definitions(self, address):
        return self.db.execute('SELECT name,file,line,nonmatching FROM definition WHERE address=? '
                               'ORDER BY file,line', (address,)).fetchall()

    def name(self, address):
        if address is None:
            return ''
        row = self.db.execute('SELECT name FROM definition WHERE address=? LIMIT 1', (address,)).fetchone()
        if row:
            return row[0]
        names = [n for (n,) in self.db.execute('SELECT name FROM symbol WHERE address=?', (address,))]
        names.sort(key=lambda n: (n.startswith(('FUN_', 'LAB_', 'DAT_', '@')), ':' in n, n))
        return names[0] if names else ''

    def search(self, text):
        return self.db.execute('SELECT DISTINCT printf("%08x",address),name FROM definition '
                               'WHERE instr(lower(name),lower(?))>0 AND address IS NOT NULL LIMIT 30',
                               (text,)).fetchall()


def decomp_source(file, line, name):
    """The definition at FILE:LINE with the comment block right above it."""
    import re
    from decomp.tools import cdefs
    try:
        text = (DECOMP / file).read_text(errors='replace')
    except FileNotFoundError:
        return None
    offset = 0
    for _ in range(line - 1):
        offset = text.find('\n', offset) + 1
    # The index can trail edits by other sessions; then search the whole file.
    for base in (offset, 0):
        for found, start, _, end in cdefs.spans(text[base:]):
            if found == name:
                m = re.search(r'(/\*(?:(?!\*/).)*\*/\s*)$', text[:base + start], re.S)
                return text[base + start - (len(m.group(1)) if m else 0):base + end] + '\n'
            if base:
                break
    return None


def describe(definition):
    name, file, line, marker = definition
    status = 'matching: no NONMATCHING marker' if marker is None else 'NONMATCHING: ' + marker
    return f'// decomp: {name}  decomp/{file}:{line}  ({status})'


def counterpart(firmware_id, entry, unit='main'):
    """X70 family member, retaining the selected target bank."""
    from tools import corpus as family_corpus
    if not family_corpus.INDEX.is_file():
        return None
    index = family_corpus.open_index()
    if not index.find(firmware=firmware_id, unit=unit, address=number(entry)):
        return None
    hits = [p for p in family_corpus.pair_rows(firmware_id, index=index)
            if int(p['other_entry'], 16) == number(entry) and p['other_unit'] == unit]
    return hits[0] if len(hits) == 1 else None


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--firmware',default='x70-110',help='registered firmware id (default x70-110)')
    parser.add_argument('--unit', default='app', help='registered mapped unit, or app for the main matching-build unit')
    parser.add_argument('--corpus',type=Path,help='corpus directory; default from the registry')
    sub = parser.add_subparsers(dest='command',required=True)
    function = sub.add_parser('function',help='Print C or ARM for an address/name')
    function.add_argument('query')
    function.add_argument('--asm',action='store_true',help='ARM instead of C')
    function.add_argument('--ghidra',action='store_true',help="Ghidra's pseudocode instead of the decomp's C")
    for name in ['callers','callees','refs']:
        cmd = sub.add_parser(name)
        cmd.add_argument('query')
    search = sub.add_parser('grep', help='Search frozen function text with a Python regular expression')
    search.add_argument('pattern')
    search.add_argument('--kind', choices=['c', 'asm'])
    args = parser.parse_args()
    entry = firmware_registry.load(args.firmware)
    mapped_unit = 'main' if args.unit == 'app' else args.unit
    if mapped_unit not in firmware_registry.unit_names(entry):
        parser.error(f'{args.firmware}: unknown mapped unit {args.unit!r}')
    if args.corpus is None:
        args.corpus = firmware_registry.unit_path(entry, 'corpus', mapped_unit)
    else:
        matches = [u for u in firmware_registry.unit_names(entry)
                   if firmware_registry.unit_path(entry, 'corpus', u).resolve() == args.corpus.resolve()]
        if len(matches) == 1:
            mapped_unit = matches[0]
    if args.command == 'grep':
        try:
            matched = grep(args.corpus, args.pattern, args.kind)
        except (OSError, ValueError, re.error) as error:
            parser.exit(2, str(error) + '\n')
        parser.exit(0 if matched else 1)
    db = None
    build_unit = 'app' if mapped_unit == 'main' else mapped_unit
    decomp = Decomp.open(args.firmware, build_unit) if entry['decomp'].get('matching') or entry['decomp'].get('build') else None
    try:
        db = open_index(args.corpus)
        if decomp and number(args.query) is None and (address := decomp.address(args.query)) is not None:
            args.query = '%08x' % address
        if args.command == 'refs':
            wanted = number(args.query)
            if wanted is None:
                raise ValueError('refs requires a hexadecimal address')
            print('from\tto\ttype\tfrom_function\tto_symbol' + ('\tfrom_decomp' if decomp else ''))
            references = (db.execute('SELECT * FROM refs WHERE to_address=? ORDER BY rowid', (sql_address(wanted),))
                          if db is not None else rows(args.corpus / 'xrefs.tsv'))
            for r in references:
                if number(r['to']) == wanted:
                    extra = [decomp.name(number(r['from_function'].split('_')[-1]) if r['from_function'] else None)] if decomp else []
                    print('\t'.join([r[k] for k in ['from','to','type','from_function','to_symbol']] + extra))
            return
        try:
            f = resolve(args.corpus,args.query,db)
        except ValueError as error:
            matches = decomp.search(args.query) if decomp and number(args.query) is None else []
            if not matches:
                raise
            raise ValueError(str(error) + '\nDecomp names:\n' + '\n'.join('\t'.join(m) for m in matches)) from None
        if args.command == 'function':
            canonical_corpus = firmware_registry.unit_path(entry, 'corpus', mapped_unit).resolve()
            if (args.firmware != 'x70-110' and args.corpus.resolve() == canonical_corpus
                    and (pair := counterpart(args.firmware, f['entry'], mapped_unit))):
                print(f"// X70 counterpart {pair['x70_entry']} {pair['x70_name']} "
                      f"({pair['grade']}, corpus family)")
            found = decomp.definitions(number(f['entry'])) if decomp else []
            for definition in found:
                print(describe(definition))
            if decomp and not found:
                print(f"// decomp: no C at {f['entry']}")
            if found and not (args.asm or args.ghidra):
                source = decomp_source(*found[0][1:3], found[0][0])
                if source:
                    print(f"// Ghidra: {f['name']} (--ghidra for its pseudocode, --asm for ARM)")
                    sys.stdout.write(source)
                    return
            text = function_text(f['entry'], 'asm' if args.asm else 'c', args.corpus)
            if text is None:
                error = function_text(f['entry'], 'error.txt', args.corpus)
                report = json.loads((args.corpus / 'export.json').read_text())
                if report.get('pseudocode_mode') == 'omitted':
                    message = 'Pseudocode intentionally omitted by --assembly-only; showing assembly.'
                else:
                    message = 'No successful C export. ' + (error if error is not None else 'Export may still be running.')
                print(message, file=sys.stderr)
                text = function_text(f['entry'], 'asm', args.corpus)
            if text is None:
                raise FileNotFoundError(f"Missing assembly for {f['entry']}")
            sys.stdout.write(text)
            return
        print('caller\tcallsite\ttarget\ttarget_symbol\ttype' + ('\tcaller_decomp\ttarget_decomp' if decomp else ''))
        wanted = number(f['entry'])
        if db is None:
            calls = rows(args.corpus / 'calls.tsv')
        elif args.command == 'callees':
            calls = db.execute('SELECT * FROM calls WHERE caller_address=? ORDER BY rowid', (sql_address(wanted),))
        else:
            calls = db.execute('''SELECT c.* FROM body_ranges b JOIN calls c
                ON c.target_address BETWEEN b.lo AND b.hi
                WHERE b.entry=? ORDER BY c.rowid''', (sql_address(wanted),))
        for r in calls:
            if args.command == 'callees':
                match = number(r['caller']) == wanted
            else:
                target = number(r['target'])
                match = target is not None and any(number(a) <= target <= number(b)
                    for a,b in (x.split('-') for x in f['body_ranges'].split(',')))
            if match:
                extra = [decomp.name(number(r['caller'])), decomp.name(number(r['target']))] if decomp else []
                print('\t'.join([r[k] for k in ['caller','callsite','target','target_symbol','type']] + extra))
    except (ValueError,FileNotFoundError,sqlite3.Error) as e:
        parser.exit(1,str(e) + '\n')
    finally:
        if db is not None:
            db.close()
        if decomp is not None:
            decomp.db.close()


if __name__ == '__main__':
    main()
